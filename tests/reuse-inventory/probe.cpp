// SPDX-License-Identifier: GPL-2.0-or-later
// Isolated D-Bus transport fixture. No login, PAM, activation or unlock.
#include "ReuseInventory.h"
#include "LogindDBusTypes.h"
#include <QCoreApplication>
#include <QDBusVirtualObject>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusConnectionInterface>
#include <QElapsedTimer>
#include <QProcess>
#include <QThread>
#include <QDebug>
using namespace PLASMALOGIN;
const QString service = QStringLiteral("org.example.FllmInventory");
const QString root = QStringLiteral("/org/freedesktop/login1");
class Fixture : public QDBusVirtualObject {
public:
    QString mode = "normal";
    int lists = 0;
    QString introspect(const QString &) const override { return {}; }
    bool handleMessage(const QDBusMessage &m, const QDBusConnection &bus) override {
        if (m.member() == "SetMode") { mode = m.arguments()[0].toString(); lists = 0; bus.send(m.createReply()); return true; }
        if (m.member() == "ListSessions") {
            ++lists;
            SessionInfoList rows;
            auto row = [](const QString &id) { return SessionInfo{id, 1000, "fixture", "seat0", QDBusObjectPath(root + "/session/_" + id)}; };
            if (!(mode == "removed" && lists > 1)) rows.append(row("5"));
            if (mode == "ambiguous") rows.append(row("6"));
            if (mode == "always" || ((mode == "vanish" || mode == "removed" || mode == "changed") && lists == 1)) rows.append(row("30"));
            bus.send(m.createReply({QVariant::fromValue(rows)})); return true;
        }
        if (m.member() == "GetAll") {
            if (m.path().endsWith("_30")) {
                bus.send(m.createErrorReply("org.freedesktop.DBus.Error.UnknownObject", "fixture session ended after listing")); return true;
            }
            if (mode == "denied") { bus.send(m.createErrorReply(QDBusError::AccessDenied, "fixture denied")); return true; }
            const auto id = m.path().endsWith("_6") ? QString("6") : QString("5");
            QVariantMap p{{"Name", "fixture"}, {"Id", id}, {"User", QVariant::fromValue(NamedUserPath{1000,QDBusObjectPath("/org/freedesktop/login1/user/_1000")})},
                {"Seat", QVariant::fromValue(NamedSeatPath{"seat0",QDBusObjectPath(root + "/seat/seat0")})},
                {"Class","user"}, {"Type","wayland"}, {"Remote",false}, {"State","online"}, {"Service","fnrdp-host-session"},
                {"VTNr",uint(8)}, {"Leader",uint(mode == "changed" && lists > 1 ? 999 : 123)}, {"TimestampMonotonic",qulonglong(100)},};
            if (mode == "malformed") p.remove("Leader");
            if (mode == "owner-loss") { auto connection = bus; connection.unregisterService(service); }
            bus.send(m.createReply(QVariantList{p})); return true;
        }
        return false;
    }
};
int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    qDBusRegisterMetaType<SessionInfo>();
    qDBusRegisterMetaType<SessionInfoList>();
    qDBusRegisterMetaType<NamedUserPath>();
    qDBusRegisterMetaType<NamedSeatPath>();
    if (app.arguments().contains("--serve")) {
        auto bus = QDBusConnection::sessionBus(); Fixture fixture;
        if (!bus.registerVirtualObject(root, &fixture, QDBusConnection::SubPath) || !bus.registerService(service)) return 2;
        return app.exec();
    }
    if (app.arguments().size() == 4 && app.arguments()[1] == "--live") {
        const auto r = readReuseInventory(QDBusConnection::systemBus(), "org.freedesktop.login1", app.arguments()[2], app.arguments()[3].toUInt(), "seat0", "wayland");
        qInfo() << "Live read-only inventory:" << r.id << r.error;
        return r.error.isEmpty() ? 0 : 3;
    }
    QProcess child; child.start(app.applicationFilePath(), {"--serve"});
    auto bus = QDBusConnection::sessionBus();
    QElapsedTimer timer; timer.start();
    while (!bus.interface()->isServiceRegistered(service) && timer.elapsed() < 3000) QThread::msleep(10);
    const auto read = [&](const QString &pin = {}) { return readReuseInventory(bus, service, "fixture", 1000, "seat0", "wayland", pin); };
    const auto original = read();
    if (!original.error.isEmpty() || original.id != "5") { qCritical() << "baseline" << original.error; child.kill(); child.waitForFinished(); return 4; }
    int failed = 0;
    for (const QString mode : {"vanish", "removed", "changed", "always", "denied", "malformed", "ambiguous", "owner-loss"}) {
        auto set = QDBusMessage::createMethodCall(service, root, "org.example.Test", "SetMode"); set << mode;
        bus.call(set);
        const auto r = read(original.pin);
        const bool ok = mode == "vanish" ? r.error.isEmpty() && r.id == original.id && r.pin == original.pin
            : !r.error.isEmpty() && r.id.isEmpty() && r.pin.isEmpty();
        qInfo() << mode << (ok ? "PASS" : "FAIL") << r.error;
        if (!ok) ++failed;
    }
    child.kill(); child.waitForFinished();
    return failed ? 1 : 0;
}
