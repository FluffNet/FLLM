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
#include <QPointer>
#include <QTimer>
#include <functional>
#include "core.h"
#include "SessionEnvironment.h"
#include "FileText.h"
#include <QtCore/QUuid>
#include <QtNetwork/QLocalServer>
#include <QtNetwork/QLocalSocket>

#include <QtQml/QtQml>

#include <memory>

#include <unistd.h>

namespace PLASMALOGIN
{
// Qt socket ownership/notification bridge. Framing and generation policy live
// in Rust. The GUI thread never waits for a partial helper message.
class HelperChannel : public QObject
{
public:
    explicit HelperChannel(QLocalSocket *peer, QObject *parent) : QObject(parent), socket(peer)
    {
        socket->setParent(this);
        connect(socket, &QLocalSocket::readyRead, this, [this] { drain(); });
        connect(socket, &QLocalSocket::disconnected, this, [this] {
            QPointer<HelperChannel> self(this);
            drain();
            if (!self) return;
            const auto invalid = onInvalid;
            if (!closed && incomplete && invalid) invalid();
            if (!self) return;
            const auto closedCallback = onClosed;
            if (closedCallback) closedCallback();
            if (self) deleteLater();
        });
    }
    QLocalSocket *socket;
    std::function<void(HelperChannel *, QByteArray)> onMessage;
    std::function<void()> onClosed;
    std::function<void()> onInvalid;
    bool closed = false;
    void close()
    {
        if (closed) return;
        closed = true;
        QPointer<HelperChannel> self(this);
        socket->abort();
        if (self) deleteLater();
    }
    void drain()
    {
        if (reading || closed) return;
        reading = true;
        QPointer<HelperChannel> self(this);
        while (!closed && socket->bytesAvailable() > 0) {
            auto bytes = socket->read(qint64(fllm_auth_frame_need(frame.get())));
            incomplete = true;
            const bool ok = !bytes.isEmpty() && fllm_auth_frame_feed(frame.get(), {reinterpret_cast<const unsigned char *>(bytes.constData()), size_t(bytes.size())});
            bytes.fill('\0');
            if (!ok) {
                const auto invalid = onInvalid;
                if (invalid) invalid();
                if (self) close();
                break;
            }
            if (fllm_auth_frame_done(frame.get())) {
                const auto view = fllm_auth_frame_data(frame.get());
                QByteArray message(reinterpret_cast<const char *>(view.data), qsizetype(view.len));
                frame.reset(fllm_auth_frame_new());
                incomplete = false;
                // Copy the callback: HELLO replaces this route with the bound
                // original run's route while this invocation is executing.
                const auto callback = onMessage;
                if (callback) callback(this, message);
                message.fill('\0');
                if (!self) return;
            }
        }
        if (self) reading = false;
    }
private:
    bool reading = false;
    bool incomplete = false;
    std::unique_ptr<FllmAuthFrame, decltype(&fllm_auth_frame_free)> frame{fllm_auth_frame_new(), fllm_auth_frame_free};
};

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
    bool setChannel(HelperChannel *channel, qint64 generation);
    void retire();
    void messageReceived(HelperChannel *, QByteArray);
public slots:
    void childExited(int exitCode, QProcess::ExitStatus exitStatus);
    void childError(QProcess::ProcessError error, const QString &details);
    void requestFinished();

public:
    AuthRequest *request{nullptr};
    QProcess *child{nullptr};
    QPointer<HelperChannel> channel;
    std::unique_ptr<FllmAuthRun, decltype(&fllm_auth_run_free)> run{fllm_auth_run_new(), fllm_auth_run_free};
    std::unique_ptr<FllmAuthOptions,decltype(&fllm_auth_options_free)> options{fllm_auth_options_new(),fllm_auth_options_free};
    SessionEnvironment environment{QProcessEnvironment()};
    qint64 id{0};
    bool destroying{false};
};


Auth::SocketServer::SocketServer()
    : QLocalServer()
{
    connect(this, &QLocalServer::newConnection, this, &Auth::SocketServer::handleNewConnection);
}

void Auth::SocketServer::handleNewConnection()
{
    while (hasPendingConnections()) {
        auto *channel = new HelperChannel(nextPendingConnection(), this);
        channel->onMessage = [this](HelperChannel *original, QByteArray bytes) {
            Msg message = MSG_UNKNOWN;
            qint64 id = 0;
            QDataStream stream(bytes);
            stream >> message >> id;
            auto *helper = helpers.value(id, nullptr);
            if (stream.status() != QDataStream::Ok || !stream.atEnd() || message != HELLO
                || !helper || !helper->setChannel(original, id)) original->close();
        };
        // Unclaimed local connections cannot accumulate indefinitely. Accepted
        // helpers have their own original process lifetime, without a prompt timeout.
        QTimer::singleShot(5000, channel, [this, channel] {
            if (channel->parent() == this) channel->close();
        });
        channel->drain();
    }
}

Auth::SocketServer *Auth::SocketServer::instance()
{
    static std::unique_ptr<Auth::SocketServer> self;
    if (!self) {
        self.reset(new SocketServer());
        self->listen(QStringLiteral("plasmalogin-auth-%1").arg(QUuid::createUuid().toString(QUuid::WithoutBraces)));
    }
    return self.get();
}

Auth::Private::Private(Auth *parent)
    : QObject(parent)
    , request(new AuthRequest(parent))
    , child(new QProcess(this))
{
    SessionEnvironment locale{QProcessEnvironment()};
    const auto path=QStringLiteral("/etc/locale.conf");
    std::unique_ptr<FllmSettingsContent,decltype(&fllm_settings_content_free)> content(fllm_settings_content_new(rustText(path)),fllm_settings_content_free);
    const auto text=FllmFileText::text(content.get());
    fllm_auth_locale(locale.state(),rustText(text));
    child->setProcessEnvironment(locale.toQt());
    // QProcess is only the event/transport bridge. Its default output buffers
    // have no consumer in Auth; drain them instead of accumulating a session's
    // output until logout. ForwardedChannels remains unchanged for diagnostics.
    const auto drain=[this] {
        auto out=child->readAllStandardOutput();out.fill('\0');
        auto err=child->readAllStandardError();err.fill('\0');
    };
    connect(child,&QProcess::readyReadStandardOutput,this,drain);
    connect(child,&QProcess::readyReadStandardError,this,drain);
    connect(child, &QProcess::finished, this, &Auth::Private::childExited);
    connect(child, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        const auto generation=id;
        const auto details=child->errorString();
        if(error==QProcess::FailedToStart) {
            // Qt completes failed-start bookkeeping after this signal returns.
            // A retry observer must not restart the QProcess inside that frame.
            QMetaObject::invokeMethod(this,[this,generation,error,details] {
                if(fllm_auth_run_original(run.get(),generation))childError(error,details);
            },Qt::QueuedConnection);
        } else childError(error,details);
    });
    connect(request, &AuthRequest::finished, this, &Auth::Private::requestFinished);
    connect(request, &AuthRequest::promptsChanged, parent, &Auth::requestChanged);
}

Auth::Private::~Private()
{
    retire();
    if (channel) channel->close();
    // Auth::stop has already requested the original child's termination. An error observer
    // may destroy Auth inside QProcess's own notifier; keep that framework
    // object alive until its current notification unwinds.
    disconnect(child, nullptr, this, nullptr);
    child->setParent(nullptr);
    child->deleteLater();
}

void Auth::Private::retire()
{
    SocketServer::instance()->helpers.remove(id);
    fllm_auth_run_retire(run.get(), id);
    if (!destroying) request->setRequest();
}

bool Auth::Private::setChannel(HelperChannel *original, qint64 generation)
{
    if (!fllm_auth_run_bind(run.get(), generation)) return false;
    channel = original;
    original->setParent(this);
    QPointer<Private> self(this);
    original->onMessage = [self, generation](HelperChannel *peer, QByteArray bytes) {
        if (self && generation == self->id && self->channel == peer) self->messageReceived(peer, bytes);
    };
    original->onClosed = [self, generation] {
        if (self && generation == self->id) self->retire();
    };
    original->onInvalid = [self, generation] {
        if (!self || generation != self->id) return;
        QPointer<Auth> auth(qobject_cast<Auth *>(self->parent()));
        self->retire();
        if (self && auth && fllm_auth_run_original(self->run.get(),generation)) Q_EMIT auth->error(QStringLiteral("Auth: Incomplete or invalid helper message"), ERROR_INTERNAL);
    };
    return true;
}

void Auth::Private::messageReceived(HelperChannel *original, QByteArray bytes)
{
    QPointer<Private> self(this);
    const auto generation=id;
    QPointer<HelperChannel> peer(original);
    QPointer<Auth> auth(qobject_cast<Auth *>(parent()));
    QDataStream stream(bytes);
    Msg message = MSG_UNKNOWN;
    stream >> message;
    auto complete = [&stream] { return stream.status() == QDataStream::Ok && stream.atEnd(); };
    const auto invalid = [self, auth, peer, generation] {
        if (!self || !fllm_auth_run_original(self->run.get(),generation)) return;
        self->retire();
        if (!self || !fllm_auth_run_original(self->run.get(),generation)) return;
        if (peer) peer->close();
        if (self && auth && fllm_auth_run_original(self->run.get(),generation)) Q_EMIT auth->error(QStringLiteral("Auth: Incomplete or invalid helper message"), ERROR_INTERNAL);
    };
    if (stream.status() != QDataStream::Ok) { invalid(); return; }
    if (!fllm_auth_run_accepts(run.get(), id, message == ERROR || message == INFO)) return;
    switch (message) {
    case ERROR: {
        QString text; Error type = ERROR_NONE; stream >> text >> type;
        if (!complete()) { invalid(); return; }
        Q_EMIT auth->error(text, type);
        break;
    }
    case INFO: {
        QString text; Info type = INFO_NONE; stream >> text >> type;
        if (!complete()) { invalid(); return; }
        Q_EMIT auth->info(text, type);
        break;
    }
    case REQUEST: {
        Request requestValue; stream >> requestValue;
        if (!complete()) { invalid(); return; }
        request->setRequest(&requestValue);
        break;
    }
    case AUTHENTICATED: {
        QString userValue; stream >> userValue;
        if (!complete()) { invalid(); return; }
        if (!userValue.isEmpty()) auth->setUser(userValue);
        if (!self || !fllm_auth_run_original(run.get(),generation)) return;
        Q_EMIT auth->authentication(userValue, !userValue.isEmpty());
        if (self && peer && channel==peer && !userValue.isEmpty() && fllm_auth_run_accepts(run.get(), generation, false)) {
            SafeDataStream reply(peer->socket); reply << AUTHENTICATED << environment.toQt(); reply.send();
            if (reply.status() != QDataStream::Ok) invalid();
        }
        break;
    }
    case SESSION_STATUS: {
        bool status = false; stream >> status;
        if (!complete()) { invalid(); return; }
        Q_EMIT auth->sessionStarted(status);
        if (self && peer && channel==peer && fllm_auth_run_accepts(run.get(), generation, false)) {
            SafeDataStream reply(peer->socket); reply << SESSION_STATUS; reply.send();
            if (reply.status() != QDataStream::Ok) invalid();
        }
        break;
    }
    case DISPLAY_SERVER_STARTED: {
        QString name; stream >> name;
        if (!complete()) { invalid(); return; }
        Q_EMIT auth->displayServerReady(name);
        if (self && peer && channel==peer && fllm_auth_run_accepts(run.get(), generation, false)) {
            SafeDataStream reply(peer->socket); reply << DISPLAY_SERVER_STARTED; reply.send();
            if (reply.status() != QDataStream::Ok) invalid();
        }
        break;
    }
    default: invalid();
    }
}

void Auth::Private::childExited(int exitCode, QProcess::ExitStatus exitStatus)
{
    QPointer<Private> self(this);
    const auto generation=id;
    retire();
    if (!self || !fllm_auth_run_original(run.get(),generation)) return;
    // Preserve original queued diagnostics before finished reaches the login
    // dialog, but never accept queued authentication after the process exited.
    if (channel) {
        // QProcess may report exit before the local socket notifier has moved
        // already-written kernel bytes into Qt's read buffer. Poll without
        // waiting before retiring the original socket, retaining diagnostics.
        channel->socket->waitForReadyRead(0);
        if (!self || !fllm_auth_run_original(run.get(),generation)) return;
        if (channel) channel->drain();
        if (!self || !fllm_auth_run_original(run.get(),generation)) return;
        if (channel) channel->close();
    }
    if (!self || !fllm_auth_run_original(run.get(),generation)) return;
    if (exitStatus != QProcess::NormalExit) {
        qWarning("Auth: plasmalogin-helper (%s) crashed (signal %d)", qPrintable(child->arguments().join(QLatin1Char(' '))), exitCode);
        Q_EMIT qobject_cast<Auth *>(parent())->error(QStringLiteral("Helper crashed (signal %1, %2): %3").arg(exitCode).arg(QString::fromLocal8Bit(strsignal(exitCode))).arg(child->errorString()), ERROR_INTERNAL);
        if (!self || !fllm_auth_run_original(run.get(),generation)) return;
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

void Auth::Private::childError(QProcess::ProcessError error, const QString &details)
{
    QPointer<Private> self(this);
    const auto generation=id;
    Q_EMIT qobject_cast<Auth *>(parent())->error(QStringLiteral("Helper process error %1: %2").arg(int(error)).arg(details), ERROR_INTERNAL);
    if (!self || !fllm_auth_run_original(run.get(),generation)) return;
    if (error == QProcess::FailedToStart) {
        retire();
        if (!self || !fllm_auth_run_original(run.get(),generation)) return;
        Q_EMIT qobject_cast<Auth *>(parent())->finished(HELPER_OTHER_ERROR);
    }
}

void Auth::Private::requestFinished()
{
    QPointer<Private> self(this);
    const auto generation=id;
    if (!channel || channel->closed || !fllm_auth_run_accepts(run.get(), id, false)) {
        request->setRequest();
        return;
    }
    SafeDataStream str(channel->socket);
    Request r = request->request();
    str << REQUEST << r;
    str.send();
    request->setRequest();
    if (!self || !fllm_auth_run_original(run.get(),generation)) return;
    if (str.status() != QDataStream::Ok) {
        retire();
        if (!self || !fllm_auth_run_original(run.get(),generation)) return;
        if (channel) channel->close();
        if (!self || !fllm_auth_run_original(run.get(),generation)) return;
        Q_EMIT qobject_cast<Auth *>(parent())->error(QStringLiteral("Auth: Could not send the helper response"), ERROR_INTERNAL);
    }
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
    // The owner is disposing this object, not starting another public lifecycle
    // notification while its destructor is already running.
    disconnect(this, nullptr, nullptr, nullptr);
    d->destroying = true;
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
    return fllm_auth_options_flag(d->options.get(),0);
}

bool Auth::isGreeter() const
{
    return fllm_auth_options_flag(d->options.get(),1);
}

QString Auth::session() const
{
    return qtText(fllm_auth_options_text(d->options.get(),0));
}

QString Auth::user() const
{
    return qtText(fllm_auth_options_text(d->options.get(),1));
}

bool Auth::verbose() const
{
    return fllm_auth_options_flag(d->options.get(),2);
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
    d->environment.merge(env);
}

void Auth::insertEnvironment(const QString &key, const QString &value)
{
    QProcessEnvironment valueSet;valueSet.insert(key,value);d->environment.merge(valueSet);
}

void Auth::setUser(const QString &user)
{
    if (fllm_auth_options_set_text(d->options.get(),1,rustText(user))) {
        Q_EMIT userChanged();
    }
}

void Auth::setAutologin(bool on)
{
    if (fllm_auth_options_set_flag(d->options.get(),0,on)) {
        Q_EMIT autologinChanged();
    }
}

void Auth::setGreeter(bool on)
{
    if (fllm_auth_options_set_flag(d->options.get(),1,on)) {
        Q_EMIT greeterChanged();
    }
}

void Auth::setSession(const QString &path)
{
    if (fllm_auth_options_set_text(d->options.get(),0,rustText(path))) {
        Q_EMIT sessionChanged();
    }
}

void Auth::setVerbose(bool on)
{
    if (fllm_auth_options_set_flag(d->options.get(),2,on)) {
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
    if (isActive()) return;
    QPointer<Auth> self(this);
    const auto generation=d->id;
    d->retire();
    if (!self || !fllm_auth_run_original(d->run.get(),generation)) return;
    if (d->channel) d->channel->close();
    if (!self || !fllm_auth_run_original(d->run.get(),generation)) return;
    d->id = fllm_auth_run_start(d->run.get());
    if (!d->id) {
        Q_EMIT error(QStringLiteral("Auth: Could not allocate a new helper generation"), ERROR_INTERNAL);
        if (!self) return;
        Q_EMIT finished(HELPER_OTHER_ERROR);
        return;
    }
    SocketServer::instance()->helpers.insert(d->id, d);
    fllm_auth_options_prepare(d->options.get(),rustText(SocketServer::instance()->fullServerName()),d->id);
    QStringList args;
    for(size_t i=0;i<fllm_auth_options_arg_count(d->options.get());++i)args.append(qtText(fllm_auth_options_arg(d->options.get(),i)));
    d->child->start(QStringLiteral("%1/plasmalogin-helper").arg(QStringLiteral(LIBEXEC_INSTALL_DIR)), args);
}

void Auth::stop()
{
    QPointer<Auth> self(this);
    const auto generation=d->id;
    d->retire();
    if (!self || !fllm_auth_run_original(d->run.get(),generation)) return;
    if (d->child->state() == QProcess::NotRunning) {
        return;
    }

    d->child->terminate();

    // wait for finished
    const auto finished = d->child->waitForFinished(5000);
    if (self && fllm_auth_run_original(d->run.get(),generation) && !finished) d->child->kill();
}
}

#include "Auth.moc"

#include "moc_Auth.cpp"
