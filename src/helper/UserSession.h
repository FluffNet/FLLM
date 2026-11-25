/*
 * Session process wrapper
 * SPDX-FileCopyrightText: 2015 Pier Luigi Fiorini <pierluigi.fiorini@gmail.com>
 * SPDX-FileCopyrightText: 2014 Martin Bříza <mbriza@redhat.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 */

#ifndef PLASMALOGIN_AUTH_SESSION_H
#define PLASMALOGIN_AUTH_SESSION_H

#include <QtCore/QObject>
#include <QtCore/QProcess>
#include "core.h"
#include <memory>

namespace PLASMALOGIN
{
class HelperApp;
class XOrgUserHelper;
class WaylandHelper;
class UserSession : public QProcess
{
    Q_OBJECT
public:
    explicit UserSession(HelperApp *parent);

    bool start();
    void stop();

    QString displayServerCommand() const;
    void setDisplayServerCommand(const QString &command);

    void setPath(const QString &path);
    QString path() const;

Q_SIGNALS:
    void finished(int exitCode);

private:
    std::unique_ptr<FllmSessionLaunch, decltype(&fllm_session_launch_free)> m_launch{fllm_session_launch_new(), fllm_session_launch_free};
};
}

#endif // PLASMALOGIN_AUTH_SESSION_H
