// Modified by FluffNet LLC, 2026-11-16.
#include <cstring>
/*
 * Qt Authentication Library
 * SPDX-FileCopyrightText: 2013 Martin Bříza <mbriza@redhat.com>
 *
 * SPDX-License-Identifier: LGPL-2.1-or-later
 *
 */

#include "Auth.h"
#include "AuthMessages.h"
#include "Constants.h"
#include "SafeDataStream.h"

#include <QtCore/QProcess>
#include <QtCore/QUuid>
#include <QtNetwork/QLocalServer>
#include <QtNetwork/QLocalSocket>

#include <QtQml/QtQml>

#include <memory>

#include <unistd.h>
#include <sys/socket.h>

namespace PLASMALOGIN
{
class Auth::SocketServer : public QLocalServer
{
    Q_OBJECT
public slots:
    void handleNewConnection();

public:
    static SocketServer *instance();

    QMap<qint64, Auth::Private *> helpers;

private:
    SocketServer();
};

class Auth::Private : public QObject
{
    Q_OBJECT
public:
    Private(Auth *parent);
    ~Private();
    void setSocket(QLocalSocket *socket);
public slots:
    void dataPending();
    void childExited(int exitCode, QProcess::ExitStatus exitStatus);
    void childError(QProcess::ProcessError error);
    void requestFinished();

public:
    AuthRequest *request{nullptr};
    QProcess *child{nullptr};
    QLocalSocket *socket{nullptr};
    QString sessionPath{};
    QString user{};
    bool autologin{false};
    bool greeter{false};
    bool fingerprint{false};
    bool cancelled{false};
    QProcessEnvironment environment{};
    qint64 id{0};
    static qint64 lastId;
};

qint64 Auth::Private::lastId = 1;

Auth::SocketServer::SocketServer()
    : QLocalServer()
{
    connect(this, &QLocalServer::newConnection, this, &Auth::SocketServer::handleNewConnection);
}

void Auth::SocketServer::handleNewConnection()
{
    while (hasPendingConnections()) {
        Msg m = Msg::MSG_UNKNOWN;
        qint64 id = 0;
        QLocalSocket *socket = nextPendingConnection();
        struct ucred peer{};
        socklen_t size = sizeof(peer);
        if (getsockopt(socket->socketDescriptor(), SOL_SOCKET, SO_PEERCRED, &peer, &size) != 0
            || peer.uid != geteuid()) {
            socket->deleteLater();
            continue;
        }
        SafeDataStream str(socket);
        str.receive();
        str >> m >> id;
        if (m == Msg::HELLO && id && helpers.contains(id) && !helpers[id]->cancelled && helpers[id]->child->processId() == peer.pid) {
            helpers[id]->setSocket(socket);
            if (socket->bytesAvailable() > 0) {
                helpers[id]->dataPending();
            }
        } else {
            socket->deleteLater();
        }
    }
}

Auth::SocketServer *Auth::SocketServer::instance()
{
    static std::unique_ptr<Auth::SocketServer> self;
    if (!self) {
        self.reset(new SocketServer());
        self->setSocketOptions(QLocalServer::UserAccessOption);
        self->listen(QStringLiteral("plasmalogin-auth-%1").arg(QUuid::createUuid().toString(QUuid::WithoutBraces)));
    }
    return self.get();
}

Auth::Private::Private(Auth *parent)
    : QObject(parent)
    , request(new AuthRequest(parent))
    , child(new QProcess(this))
    , id(lastId++)
{
    SocketServer::instance()->helpers[id] = this;
    QProcessEnvironment env = child->processEnvironment();
    bool langEmpty = true;
    QFile localeFile(QStringLiteral("/etc/locale.conf"));
    if (localeFile.open(QIODevice::ReadOnly | QIODevice::Text)) {
        QTextStream in(&localeFile);
        while (!in.atEnd()) {
            QStringList parts = in.readLine().split(QLatin1Char('='));
            if (parts.size() >= 2) {
                env.insert(parts[0], parts[1]);
                if (parts[0] == QLatin1String("LANG")) {
                    langEmpty = false;
                }
            }
        }
        localeFile.close();
    }
    if (langEmpty) {
        env.insert(QStringLiteral("LANG"), QStringLiteral("C"));
    }
    child->setProcessEnvironment(env);
    connect(child, &QProcess::finished, this, &Auth::Private::childExited);
    connect(child, &QProcess::errorOccurred, this, &Auth::Private::childError);
    connect(request, &AuthRequest::finished, this, &Auth::Private::requestFinished);
    connect(request, &AuthRequest::promptsChanged, parent, &Auth::requestChanged);
}

Auth::Private::~Private()
{
    SocketServer::instance()->helpers.remove(id);
}

void Auth::Private::setSocket(QLocalSocket *socket)
{
    if (this->socket) this->socket->deleteLater();
    this->socket = socket;
    connect(socket, &QLocalSocket::disconnected, this, [this, socket] {
        if (this->socket == socket) this->socket = nullptr;
        socket->deleteLater();
    });
    connect(socket, &QLocalSocket::readyRead, this, &Auth::Private::dataPending);
}

void Auth::Private::dataPending()
{
    Auth *auth = qobject_cast<Auth *>(parent());
    Msg m = MSG_UNKNOWN;
    SafeDataStream str(socket);
    while (socket && socket->bytesAvailable() > 0) {
        str.receive();
        str >> m;
        switch (m) {
        case ERROR: {
            QString message;
            Error type = ERROR_NONE;
            str >> message >> type;
            Q_EMIT auth->error(message, type);
            break;
        }
        case INFO: {
            QString message;
            Info type = INFO_NONE;
            str >> message >> type;
            Q_EMIT auth->info(message, type);
            break;
        }
        case REQUEST: {
            Request r;
            str >> r;
            request->setRequest(&r);
            break;
        }
        case FINGERPRINT_MATCH: {
            QString user;
            str >> user;
            if (fingerprint && str.status() == QDataStream::Ok) Q_EMIT auth->fingerprintMatched(user);
            return;
        }
        case AUTHENTICATED: {
            QString user;
            str >> user;
            if (!user.isEmpty()) {
                auth->setUser(user);
                Q_EMIT auth->authentication(user, true);
                if (fingerprint) return; // The daemon must explicitly authorize a session.
                str.reset();
                str << AUTHENTICATED << environment;
                str.send();
            } else {
                Q_EMIT auth->authentication(user, false);
            }
            break;
        }
        case SESSION_STATUS: {
            bool status;
            str >> status;
            Q_EMIT auth->sessionStarted(status);
            str.reset();
            str << SESSION_STATUS;
            str.send();
            break;
        }
        case DISPLAY_SERVER_STARTED: {
            QString displayName;
            str >> displayName;
            Q_EMIT auth->displayServerReady(displayName);
            str.reset();
            str << DISPLAY_SERVER_STARTED;
            str.send();
            break;
        }
        default: {
            Q_EMIT auth->error(QStringLiteral("Auth: Unexpected value received: %1").arg(m), ERROR_INTERNAL);
        }
        }
    }
}

void Auth::Private::childExited(int exitCode, QProcess::ExitStatus exitStatus)
{
    if (cancelled) {
        Q_EMIT qobject_cast<Auth *>(parent())->finished(HELPER_AUTH_ERROR);
        return;
    }
    if (exitStatus != QProcess::NormalExit) {
        qWarning("Auth: plasmalogin-helper (%s) crashed (signal %d)", qPrintable(child->arguments().join(QLatin1Char(' '))), exitCode);
        Q_EMIT qobject_cast<Auth *>(parent())->error(QStringLiteral("Helper crashed (signal %1, %2): %3").arg(exitCode).arg(QString::fromLocal8Bit(strsignal(exitCode))).arg(child->errorString()), ERROR_INTERNAL);
        // A crashed helper's exit code is the terminating signal number, which
        // can collide with HELPER_AUTH_ERROR; report a generic error instead.
        Q_EMIT qobject_cast<Auth *>(parent())->finished(HELPER_OTHER_ERROR);
        return;
    }

    if (exitCode == HELPER_SUCCESS) {
        qDebug() << "Auth: plasmalogin-helper exited successfully";
    } else {
        qWarning("Auth: plasmalogin-helper exited with %d", exitCode);
    }

    Q_EMIT qobject_cast<Auth *>(parent())->finished((Auth::HelperExitStatus)exitCode);
}

void Auth::Private::childError(QProcess::ProcessError error)
{
    Q_EMIT qobject_cast<Auth *>(parent())->error(QStringLiteral("Helper process error %1: %2").arg(int(error)).arg(child->errorString()), ERROR_INTERNAL);
    if (error == QProcess::FailedToStart)
        Q_EMIT qobject_cast<Auth *>(parent())->finished(HELPER_OTHER_ERROR);
}

void Auth::Private::requestFinished()
{
    SafeDataStream str(socket);
    Request r = request->request();
    str << REQUEST << r;
    str.send();
    request->setRequest();
}

Auth::Auth(const QString &user, const QString &session, bool autologin, QObject *parent, bool verbose)
    : QObject(parent)
    , d(new Private(this))
{
    setUser(user);
    setAutologin(autologin);
    setSession(session);
    setVerbose(verbose);
}

Auth::Auth(QObject *parent)
    : QObject(parent)
    , d(new Private(this))
{
}

Auth::~Auth()
{
    stop();
    delete d;
}

void Auth::registerTypes()
{
    qmlRegisterAnonymousType<AuthPrompt>("Auth", 1);
    qmlRegisterAnonymousType<AuthRequest>("Auth", 1);
    qmlRegisterType<Auth>("Auth", 1, 0, "Auth");
}

bool Auth::autologin() const
{
    return d->autologin;
}

bool Auth::isGreeter() const
{
    return d->greeter;
}

const QString &Auth::session() const
{
    return d->sessionPath;
}

const QString &Auth::user() const
{
    return d->user;
}

bool Auth::verbose() const
{
    return d->child->processChannelMode() == QProcess::ForwardedChannels;
}

AuthRequest *Auth::request()
{
    return d->request;
}

bool Auth::isActive() const
{
    return d->child->state() != QProcess::NotRunning;
}

void Auth::insertEnvironment(const QProcessEnvironment &env)
{
    d->environment.insert(env);
}

void Auth::insertEnvironment(const QString &key, const QString &value)
{
    d->environment.insert(key, value);
}

void Auth::setUser(const QString &user)
{
    if (user != d->user) {
        d->user = user;
        Q_EMIT userChanged();
    }
}

void Auth::setAutologin(bool on)
{
    if (on != d->autologin) {
        d->autologin = on;
        Q_EMIT autologinChanged();
    }
}

void Auth::setGreeter(bool on)
{
    if (on != d->greeter) {
        d->greeter = on;
        Q_EMIT greeterChanged();
    }
}

void Auth::setSession(const QString &path)
{
    if (path != d->sessionPath) {
        d->sessionPath = path;
        Q_EMIT sessionChanged();
    }
}

void Auth::setVerbose(bool on)
{
    if (on != verbose()) {
        if (on) {
            d->child->setProcessChannelMode(QProcess::ForwardedChannels);
        } else {
            d->child->setProcessChannelMode(QProcess::SeparateChannels);
        }
        Q_EMIT verboseChanged();
    }
}

void Auth::start()
{
    d->cancelled = false;
    QStringList args;
    args << QStringLiteral("--socket") << SocketServer::instance()->fullServerName();
    args << QStringLiteral("--id") << QString::number(d->id);
    if (!d->sessionPath.isEmpty()) {
        args << QStringLiteral("--start") << d->sessionPath;
    }
    if (!d->user.isEmpty()) {
        args << QStringLiteral("--user") << d->user;
    }
    if (d->autologin) {
        args << QStringLiteral("--autologin");
    }
    if (d->greeter) {
        args << QStringLiteral("--greeter");
    }
    if (d->fingerprint) args << QStringLiteral("--fingerprint");
    d->child->start(QStringLiteral("%1/plasmalogin-helper").arg(QStringLiteral(LIBEXEC_INSTALL_DIR)), args);
}

void Auth::setFingerprint()
{
    d->fingerprint = true;
    auto env = d->child->processEnvironment();
    env.insert(QStringLiteral("LC_ALL"), QStringLiteral("C"));
    d->child->setProcessEnvironment(env);
}

void Auth::confirmFingerprintMatch()
{
    if (!d->fingerprint || !d->socket) return;
    SafeDataStream reply(d->socket);
    reply << FINGERPRINT_MATCH;
    reply.send();
}

void Auth::authorizeFingerprint()
{
    if (!d->fingerprint || !d->socket) return;
    SafeDataStream reply(d->socket);
    reply << AUTHENTICATED << d->environment << d->sessionPath;
    reply.send();
}

void Auth::cancel()
{
    d->cancelled = true;
    if (d->socket) {
        QObject::disconnect(d->socket, &QLocalSocket::readyRead, d, &Private::dataPending);
        d->socket->abort();
    }
    d->child->kill();
}

void Auth::stop()
{
    if (d->child->state() == QProcess::NotRunning) {
        return;
    }

    d->child->terminate();

    // wait for finished
    if (!d->child->waitForFinished(5000)) {
        d->child->kill();
    }
}
}

#include "Auth.moc"

#include "moc_Auth.cpp"
