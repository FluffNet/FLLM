// SPDX-License-Identifier: GPL-2.0-or-later
#include "Fingerprint.h"

#include "Auth.h"
#include "Session.h"
#include "SocketWriter.h"
#include "UserLockout.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QLocalSocket>
#include <QSocketNotifier>
#include <pwd.h>

extern "C" bool fllm_fingerprint_policy_supported();
extern "C" int fllm_fingerprint_reprobe_ms(quint8 *attempts, bool unavailable, bool prompted);
extern "C" bool fllm_fingerprint_active_vt(const char *seat, uint vt);
extern "C" int fllm_fingerprint_monitor_start(void **monitor);
extern "C" bool fllm_fingerprint_monitor_has_arrivals(void *monitor);
extern "C" void fllm_fingerprint_monitor_stop(void *monitor);

namespace PLASMALOGIN
{
namespace
{
constexpr auto fprintService = "net.reactivated.Fprint";
constexpr auto manager = "net.reactivated.Fprint.Manager";
constexpr auto device = "net.reactivated.Fprint.Device";
constexpr auto managerPath = "/net/reactivated/Fprint/Manager";
constexpr int discoveryDelayMs = 500;
}

Fingerprint::Fingerprint(const QString &seat, uint vt, QObject *parent)
    : QObject(parent)
    , m_seat(seat.toUtf8())
    , m_vt(vt)
{
    m_seatTimer.setInterval(1000);
    connect(&m_seatTimer, &QTimer::timeout, this, &Fingerprint::checkSeat);
    m_commitTimer.setSingleShot(true);
    m_commitTimer.setInterval(3000);
    connect(&m_commitTimer, &QTimer::timeout, this, &Fingerprint::cancelWorker);

    m_discoveryTimer.setSingleShot(true);
    connect(&m_discoveryTimer, &QTimer::timeout, this, [this] {
        if (!m_seatAvailable || m_worker) return;
        m_discoveryPending = false;
        probe();
    });
    QDBusConnection::systemBus().connect(fprintService, QStringLiteral("/net/reactivated/Fprint"),
                                         QStringLiteral("org.freedesktop.DBus.ObjectManager"),
                                         QStringLiteral("InterfacesAdded"), this, SLOT(scheduleDiscovery()));
    // fprintd can exit while idle. A hardware arrival can start discovery even
    // when there is no daemon to announce its D-Bus object.
    const int fd = fllm_fingerprint_monitor_start(&m_deviceMonitor);
    if (fd >= 0) {
        m_deviceNotifier = new QSocketNotifier(fd, QSocketNotifier::Read, this);
        connect(m_deviceNotifier, &QSocketNotifier::activated, this, [this] {
            if (fllm_fingerprint_monitor_has_arrivals(m_deviceMonitor)) scheduleDiscovery();
        });
    }
}

Fingerprint::~Fingerprint()
{
    delete m_deviceNotifier;
    if (m_deviceMonitor) fllm_fingerprint_monitor_stop(m_deviceMonitor);
}

void Fingerprint::select(QLocalSocket *socket, quint32 serial, const QString &user)
{
    stop();
    if (!socket || user.isEmpty() || user.contains(QChar::Null)) return;
    const auto *account = getpwnam(user.toLocal8Bit().constData());
    if (!account || !account->pw_uid || user == QLatin1String("flufflinuxlogin")) return;

    m_socket = socket;
    m_serial = serial;
    m_user = user;
    m_disconnected = connect(socket, &QLocalSocket::disconnected, this, &Fingerprint::stop);
    m_seatTimer.start();
    checkSeat();
}

void Fingerprint::stop()
{
    m_seatTimer.stop();
    m_discoveryTimer.stop();
    m_discoveryPending = false;
    disconnect(m_disconnected);
    m_seatAvailable = false;
    ++m_probe;
    m_enrolled = false;
    cancelWorker();
    m_socket.clear();
    m_user.clear();
}

bool Fingerprint::availableOnSeat() const
{
    if (!m_socket || !fllm_fingerprint_active_vt(m_seat.constData(), m_vt)
        || !fllm_fingerprint_policy_supported()) return false;
    const auto lockout = FllmLockout::readUser(m_user);
    return lockout == 0 || lockout == -2;
}

void Fingerprint::checkSeat()
{
    const bool available = availableOnSeat();
    if (m_seatAvailable == available) return;
    m_seatAvailable = available;
    m_recoveryAttempts = 0;
    if (available) {
        probe();
    } else {
        ++m_probe;
        m_discoveryTimer.stop();
        m_discoveryPending = false;
        m_enrolled = false;
        cancelWorker();
    }
}

void Fingerprint::scheduleDiscovery()
{
    if (!m_seatAvailable) return;
    m_recoveryAttempts = 0;
    m_discoveryPending = true;
    if (!m_worker) m_discoveryTimer.start(discoveryDelayMs);
}

void Fingerprint::probe()
{
    m_enrolled = false;
    const auto generation = ++m_probe;
    const auto request = QDBusMessage::createMethodCall(fprintService, managerPath, manager, QStringLiteral("GetDevices"));
    auto *lookup = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(request, 3000), this);
    connect(lookup, &QDBusPendingCallWatcher::finished, this, [this, lookup, generation] {
        const QDBusPendingReply<QList<QDBusObjectPath>> devices = *lookup;
        lookup->deleteLater();
        if (generation != m_probe || devices.isError()) return;

        for (const auto &path : devices.value()) {
            auto request = QDBusMessage::createMethodCall(fprintService, path.path(), device, QStringLiteral("ListEnrolledFingers"));
            request << m_user;
            auto *prints = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(request, 3000), this);
            connect(prints, &QDBusPendingCallWatcher::finished, this, [this, prints, generation] {
                const QDBusPendingReply<QStringList> reply = *prints;
                prints->deleteLater();
                if (generation != m_probe || reply.isError() || reply.value().isEmpty() || m_enrolled) return;
                m_enrolled = true;
                startWorker();
            });
        }
    });
}

void Fingerprint::startWorker()
{
    if (m_worker || !m_enrolled || !m_seatAvailable || !availableOnSeat()) return;
    m_cancelled = false;
    const auto generation = m_probe;
    auto *worker = m_worker = new Auth(this);
    worker->setFingerprint();
    worker->setUser(m_user);
    connect(worker, &Auth::info, this, [this, generation](const QString &, Auth::Info) {
        if (generation == m_probe && m_status != FingerprintStatus::Match) setStatus(FingerprintStatus::Ready);
    });
    connect(worker, &Auth::error, this, [this, generation](const QString &, Auth::Error error) {
        if (generation == m_probe && error == Auth::ERROR_AUTHENTICATION && (m_status == FingerprintStatus::Ready || m_status == FingerprintStatus::Retry))
            setStatus(FingerprintStatus::Retry);
    });
    connect(worker, &Auth::fingerprintMatched, this, [this, generation](const QString &user) {
        if (generation != m_probe || m_cancelled || user != m_user || !availableOnSeat()) {
            cancelWorker();
            return;
        }
        setStatus(FingerprintStatus::Match);
        m_commitTimer.start();
    });
    connect(worker, &Auth::authentication, this, [this, worker, generation](const QString &user, bool success) {
        if (!success) return;
        if (generation != m_probe || m_cancelled || user != m_user
            || !availableOnSeat() || !m_confirmedSession.isValid()) {
            cancelWorker();
            return;
        }
        const auto session = m_confirmedSession;
        auto *socket = m_socket.data();
        m_worker = nullptr;
        disconnect(worker, nullptr, this, nullptr);
        stop();
        Q_EMIT authenticated(worker, socket, user, session);
    });
    connect(worker, &Auth::finished, this, [this, worker, generation](Auth::HelperExitStatus status) {
        m_worker = nullptr;
        m_commitTimer.stop();
        m_confirmedSession = {};
        worker->deleteLater();
        if (generation != m_probe) {
            QTimer::singleShot(0, this, &Fingerprint::startWorker);
            return;
        }
        const int recoveryMs = fllm_fingerprint_reprobe_ms(&m_recoveryAttempts,
            !m_cancelled && status == Auth::HELPER_FINGERPRINT_UNAVAILABLE, m_status != FingerprintStatus::Hidden);
        if (!m_cancelled && status == Auth::HELPER_FINGERPRINT_RETRY && !m_discoveryPending) {
            // A normal retry starts a new PAM transaction immediately.
            QTimer::singleShot(0, this, &Fingerprint::startWorker);
            return;
        }
        setStatus(FingerprintStatus::Hidden);
        m_enrolled = false;
        if (m_discoveryPending || recoveryMs > 0)
            m_discoveryTimer.start(m_discoveryPending ? discoveryDelayMs : recoveryMs);
    });
    worker->start();
}

void Fingerprint::cancelWorker()
{
    m_commitTimer.stop();
    m_confirmedSession = {};
    setStatus(FingerprintStatus::Hidden);
    if (!m_worker || m_cancelled) return;
    m_cancelled = true;
    m_worker->cancel();
}

void Fingerprint::commit(QLocalSocket *socket, quint32 serial, const Session &session)
{
    if (!m_worker || m_cancelled || m_status != FingerprintStatus::Match || m_confirmedSession.isValid()
        || socket != m_socket || serial != m_serial) return;
    if (!availableOnSeat() || !session.isValid()) {
        cancelWorker();
        return;
    }
    m_commitTimer.stop();
    m_confirmedSession = session;
    m_worker->confirmFingerprintMatch();
}

void Fingerprint::setStatus(FingerprintStatus status)
{
    if (m_status == status && status != FingerprintStatus::Retry) return;
    m_status = status;
    if (m_socket) SocketWriter(m_socket) << quint32(DaemonMessages::FingerprintStatus) << m_serial << quint32(status);
}

}

#include "moc_Fingerprint.cpp"
