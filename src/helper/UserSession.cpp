// Modified by FluffNet LLC, 2026-11-16.
#include "LoginFailure.h"
// Modified by FluffNet LLC, 2026-10-29.
/*
 * Session process wrapper
 * SPDX-FileCopyrightText: 2015 Pier Luigi Fiorini <pierluigi.fiorini@gmail.com>
 * SPDX-FileCopyrightText: 2014 Martin Bříza <mbriza@redhat.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 */


#include "Constants.h"
#include "HelperApp.h"
#include "MainConfigLoader.h"
#include "UserSession.h"

#include <unistd.h>
#include <cstring>
#include <vector>
#include <sys/ioctl.h>
#include <fcntl.h>
static_assert(TIOCSCTTY == 0x540e && O_NOCTTY == 0x100 && O_CLOEXEC == 0x80000);
static_assert(PLASMALOGIN::Auth::HELPER_OTHER_ERROR == 3 && PLASMALOGIN::Auth::HELPER_TTY_ERROR == 4);

namespace PLASMALOGIN
{
UserSession::UserSession(HelperApp *parent)
    : QProcess(parent)
{
    setProcessChannelMode(QProcess::MergedChannels);
    connect(this, &QProcess::readyReadStandardOutput, this, [this] {
        while (bytesAvailable() > 0)
            LoginFailure::call(1, QStringLiteral("session-output"), QString::fromUtf8(read(4096)));
    });
    connect(this, &QProcess::finished, this, [this, parent](int code, QProcess::ExitStatus status) {
        while (bytesAvailable() > 0)
            LoginFailure::call(1, QStringLiteral("session-output"), QString::fromUtf8(read(4096)));
        if (status == QProcess::CrashExit)
            LoginFailure::call(1, QStringLiteral("session-output"), QStringLiteral("Session process terminated by signal %1: %2").arg(code).arg(QString::fromLocal8Bit(strsignal(code))));
        LoginFailure::call(3, QStringLiteral("session-output"), QStringLiteral("session"), status == QProcess::CrashExit ? -1 : code);
        const auto details = LoginFailure::call(4, QStringLiteral("session-output"));
        if (!details.isEmpty()) parent->error(details, Auth::ERROR_INTERNAL);
        Q_EMIT finished(status == QProcess::CrashExit || code != 0 ? Auth::HELPER_SESSION_ERROR : Auth::HELPER_SUCCESS);
    });
    connect(this, &QProcess::errorOccurred, this, [this, parent](QProcess::ProcessError) {
        parent->error(errorString(), Auth::ERROR_INTERNAL);
    });
    setChildProcessModifier([launch = m_launch.get()] {
        const int result = fllm_session_launch_child(launch);
        if (result) _exit(result);
    });
}

bool UserSession::start()
{
    LoginFailure::call(0, QStringLiteral("session-output"));
    const QProcessEnvironment env = processEnvironment();
    const QString kind = env.value(QStringLiteral("XDG_SESSION_TYPE"));
    const QString sessionClass = env.value(QStringLiteral("XDG_SESSION_CLASS"));
    const QByteArray username = qobject_cast<HelperApp *>(parent())->user().toLocal8Bit();
    const QString sessionCommand = QString::fromUtf8(SESSION_COMMAND);
    const QString x11Helper = QStringLiteral(LIBEXEC_INSTALL_DIR "/plasmalogin-helper-start-x11user");
    const QString waylandCommand = QString::fromUtf8(WAYLAND_SESSION_COMMAND);
    std::vector<QByteArray> namespaceStorage;
    for (const auto &name : PlasmaLogin::config()->namespaces()) namespaceStorage.push_back(name.toLocal8Bit());
    std::vector<FllmBytes> namespaces;
    for (const auto &name : namespaceStorage) namespaces.push_back({reinterpret_cast<const unsigned char *>(name.constData()), size_t(name.size())});
    const FllmSessionLaunchConfiguration configuration{rustText(kind), rustText(sessionClass),
        {reinterpret_cast<const unsigned char *>(username.constData()), size_t(username.size())}, namespaces.data(), namespaces.size(),
        rustText(sessionCommand), rustText(x11Helper), rustText(waylandCommand), env.value(QStringLiteral("XDG_VTNR")).toInt()};
    if (!fllm_session_launch_configure(m_launch.get(), &configuration)) {
        qobject_cast<HelperApp *>(parent())->error(qtText(fllm_session_launch_text(m_launch.get(), 3)), Auth::ERROR_INTERNAL);
        return false;
    }
    const bool isWaylandGreeter = fllm_session_launch_value(m_launch.get(), 1);
    if (isWaylandGreeter) setProcessChannelMode(QProcess::ForwardedChannels);
    setProgram(qtText(fllm_session_launch_text(m_launch.get(), 1)));
    setArguments({qtText(fllm_session_launch_text(m_launch.get(), 2))});
    QProcess::start();
    if (fllm_session_launch_value(m_launch.get(), 0) == 2) closeWriteChannel();

    const bool started = waitForStarted();
    if (started) {
        return true;
    } else if (isWaylandGreeter) {
        // This is probably fine, we need the compositor to start first
        return true;
    }

    return false;
}

void UserSession::stop()
{
    if (state() != QProcess::NotRunning) {
        terminate();

        // Wait longer for a session than a greeter
        if (!waitForFinished(fllm_session_launch_value(m_launch.get(), 2))) {
            kill();
            if (!waitForFinished(5000)) {
                qWarning() << "Could not fully finish the process" << program();
            }
        }
    } else {
        Q_EMIT finished(Auth::HELPER_OTHER_ERROR);
    }
}

void UserSession::setPath(const QString &path)
{
    fllm_session_launch_path(m_launch.get(), rustText(path));
}

QString UserSession::path() const
{
    return qtText(fllm_session_launch_text(m_launch.get(), 0));
}

}

#include "moc_UserSession.cpp"
