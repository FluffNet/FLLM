/*
 * Main authentication application class
 * SPDX-FileCopyrightText: 2013 Martin Bříza <mbriza@redhat.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 */

#ifndef Auth_H
#define Auth_H

#include <QtCore/QCoreApplication>
#include <QtCore/QProcessEnvironment>

#include "AuthMessages.h"
#include <memory>

class QLocalSocket;

namespace PLASMALOGIN
{
class PamBackend;
class UserSession;
class HelperApp : public QCoreApplication
{
    Q_OBJECT
public:
    HelperApp(int &argc, char **argv);
    virtual ~HelperApp();

    UserSession *session();
    const QString &user() const;

public slots:
    Request request(const Request &request);
    void info(const QString &message, Auth::Info type);
    void error(const QString &message, Auth::Error type);
    bool authenticated(const QString &user, QProcessEnvironment &environment);
    void displayServerStarted(const QString &displayName);
    bool sessionOpened(bool success);

private slots:
    void setUp();
    void doAuth();
    bool performStep(uint32_t step);

    void sessionFinished(int status);

private:
    std::unique_ptr<FllmHelper, decltype(&fllm_helper_free)> m_setup{nullptr, fllm_helper_free};
    qint64 m_id{-1};
    PamBackend *m_backend{nullptr};
    UserSession *m_session{nullptr};
    QLocalSocket *m_socket{nullptr};
    QString m_user{};

};
}

#endif // Auth_H
