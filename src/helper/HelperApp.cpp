/*
 * Main authentication application class
 * SPDX-FileCopyrightText: 2013 Martin Bříza <mbriza@redhat.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 */

#include "HelperApp.h"
#include "SafeDataStream.h"
#include "UserSession.h"
#include "backend/PamBackend.h"

#include "MessageHandler.h"
#include "VirtualTerminal.h"
#include <KSignalHandler>

#include <QtCore/QDebug>
#include <QtCore/QFile>
#include <QtCore/QTimer>
#include <QtNetwork/QLocalSocket>

#include <iostream>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

#include <QByteArray>
#include <signal.h>

#include "Constants.h"
#include <KConfig>
#include <KSharedConfig>
#include <QDir>
#include <QFileInfo>

namespace PLASMALOGIN
{
HelperApp::HelperApp(int &argc, char **argv)
    : QCoreApplication(argc, argv)
    , m_backend(new PamBackend(this))
    , m_session(new UserSession(this))
    , m_socket(new QLocalSocket(this))
{
    qInstallMessageHandler(HelperMessageHandler);
    auto sig = KSignalHandler::self();
    sig->watchSignal(SIGTERM);
    // systemd follows SIGTERM with SIGHUP when it stops the session scope
    sig->watchSignal(SIGHUP);
    QObject::connect(sig, &KSignalHandler::signalReceived, m_session, [](int s) {
        if (s == SIGTERM || s == SIGHUP) {
            QCoreApplication::instance()->exit(Auth::HELPER_SUCCESS);
        }
    });

    QTimer::singleShot(0, this, SLOT(setUp()));
}

void HelperApp::setUp()
{
    const QStringList args = QCoreApplication::arguments();
    QList<FllmText> values;
    for (const auto &arg : args) values.append(rustText(arg));
    m_setup.reset(fllm_helper_new(values.constData(), size_t(values.size())));
    if (!m_setup) {
        qCritical() << "This application is not supposed to be executed manually";
        exit(Auth::HELPER_OTHER_ERROR);
        return;
    }
    const auto server = qtText(fllm_helper_text(m_setup.get(), 0));
    m_user = qtText(fllm_helper_text(m_setup.get(), 1));
    m_session->setPath(qtText(fllm_helper_text(m_setup.get(), 2)));
    m_id = fllm_helper_value(m_setup.get(), 0);
    m_backend->setGreeter(fllm_helper_value(m_setup.get(), 1));
    m_backend->setAutologin(fllm_helper_value(m_setup.get(), 2));

    connect(m_socket, &QLocalSocket::connected, this, &HelperApp::doAuth);
    connect(m_session, &UserSession::finished, this, &HelperApp::sessionFinished);
    m_socket->connectToServer(server, QIODevice::ReadWrite | QIODevice::Unbuffered);
}

void HelperApp::doAuth()
{
    const auto result = fllm_helper_execute(m_setup.get(), this, getuid() == 0,
        [](void *context, uint32_t step) { return static_cast<HelperApp *>(context)->performStep(step); });
    if (result >= 0) exit(result);
}

bool HelperApp::performStep(uint32_t step)
{
    switch (step) {
    case 1: {
        SafeDataStream str(m_socket);
        str << Msg::HELLO << m_id;
        str.send();
        if (str.status() == QDataStream::Ok) return true;
        qCritical() << "Couldn't write initial message:" << str.status();
        return false;
    }
    case 2: return m_backend->start(m_user);
    case 3: return m_backend->authenticate();
    case 4:
        m_user = m_backend->userName();
        return !m_user.isEmpty();
    case 5: {
        QProcessEnvironment environment;
        if (!authenticated(m_user, environment)) return false;
        environment.insert(m_session->processEnvironment());
        m_session->setProcessEnvironment(environment);
        return true;
    }
    case 6: return m_backend->openSession();
    case 7: return sessionOpened(true);
    case 8: {
        QProcessEnvironment unused;
        return authenticated(QString(), unused);
    }
    case 9: return sessionOpened(false);
    default: return false;
    }
}

void HelperApp::sessionFinished(int status)
{
    exit(status);
}

void HelperApp::info(const QString &message, Auth::Info type)
{
    SafeDataStream str(m_socket);
    str << Msg::INFO << message << type;
    str.send();
    m_socket->waitForBytesWritten();
}

void HelperApp::error(const QString &message, Auth::Error type)
{
    SafeDataStream str(m_socket);
    str << Msg::ERROR << message << type;
    str.send();
    m_socket->waitForBytesWritten();
}

Request HelperApp::request(const Request &request)
{
    Msg m = Msg::MSG_UNKNOWN;
    Request response;
    SafeDataStream str(m_socket);
    str << Msg::REQUEST << request;
    str.send();
    if (str.status() != QDataStream::Ok) return response;
    str.receive();
    str >> m >> response;
    if (!fllm_helper_reply(REQUEST, m, str.status() == QDataStream::Ok, str.atEnd())) {
        response = Request();
        qCritical() << "Received a wrong opcode instead of REQUEST:" << m;
    }
    return response;
}

bool HelperApp::authenticated(const QString &user, QProcessEnvironment &environment)
{
    Msg opcode = Msg::MSG_UNKNOWN;
    SafeDataStream str(m_socket);
    str << Msg::AUTHENTICATED << user;
    str.send();
    if (str.status() != QDataStream::Ok) return false;
    if (user.isEmpty()) return true;
    str.receive();
    QProcessEnvironment received;
    str >> opcode >> received;
    if (!fllm_helper_reply(AUTHENTICATED, opcode, str.status() == QDataStream::Ok, str.atEnd())) {
        qCritical() << "Invalid AUTHENTICATED reply:" << opcode << str.status();
        return false;
    }
    environment = received;
    return true;
}

bool HelperApp::sessionOpened(bool success)
{
    Msg opcode = Msg::MSG_UNKNOWN;
    SafeDataStream str(m_socket);
    str << Msg::SESSION_STATUS << success;
    str.send();
    if (str.status() != QDataStream::Ok) return false;
    str.receive();
    str >> opcode;
    if (!fllm_helper_reply(SESSION_STATUS, opcode, str.status() == QDataStream::Ok, str.atEnd())) {
        qCritical() << "Invalid SESSION_STATUS reply:" << opcode << str.status();
        return false;
    }
    return true;
}

void HelperApp::displayServerStarted(const QString &displayName)
{
    Msg m = Msg::MSG_UNKNOWN;
    SafeDataStream str(m_socket);
    str << Msg::DISPLAY_SERVER_STARTED << displayName;
    str.send();
    if (str.status() != QDataStream::Ok) return;
    str.receive();
    str >> m;
    if (!fllm_helper_reply(DISPLAY_SERVER_STARTED, m, str.status() == QDataStream::Ok, str.atEnd())) {
        qCritical() << "Received a wrong opcode instead of DISPLAY_SERVER_STARTED:" << m;
    }
}

UserSession *HelperApp::session()
{
    return m_session;
}

const QString &HelperApp::user() const
{
    return m_user;
}

HelperApp::~HelperApp()
{
    Q_ASSERT(getuid() == 0);

    m_session->stop();
    m_backend->closeSession();
}
}

int main(int argc, char **argv)
{
    PLASMALOGIN::HelperApp app(argc, argv);
    return app.exec();
}

#include "moc_HelperApp.cpp"
