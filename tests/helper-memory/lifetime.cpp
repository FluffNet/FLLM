// SPDX-FileCopyrightText: 2026 FluffNet LLC
// SPDX-License-Identifier: GPL-2.0-or-later
// Real Qt Auth/QProcess/QLocalSocket ownership with a credential-free Rust child.
#include <QtTest>
#include <QDir>
#include <QPointer>
#include <QProcess>
#include <QTemporaryDir>
#include <QFileInfo>
#include <QLocalSocket>
#include "../../src/auth/AuthMessages.h"
#include "../../src/common/SafeDataStream.h"
using namespace PLASMALOGIN;
class HelperLifetimeTest : public QObject {
    Q_OBJECT
    QString name;
    qint64 generation=0;
    bool start(Auth &auth) {
        auth.start(); auto *child=auth.findChild<QProcess *>();
        if(!child || !child->waitForStarted(2000)) return false;
        const auto args=child->arguments();
        name=args.value(args.indexOf(QStringLiteral("--socket"))+1);
        generation=args.value(args.indexOf(QStringLiteral("--id"))+1).toLongLong();
        return !name.isEmpty() && generation>0;
    }
    bool connectPeer(QLocalSocket &peer,qint64 id) {
        peer.connectToServer(name); if(!peer.waitForConnected(2000))return false;
        SafeDataStream hello(&peer);hello<<HELLO<<id;hello.send();
        return hello.status()==QDataStream::Ok;
    }
    static int descriptors(){return QDir(QStringLiteral("/proc/self/fd")).entryList(QDir::NoDotAndDotDot|QDir::AllEntries|QDir::System).size();}
private slots:
    void unconsumedOutputDoesNotAccumulateForTheOriginalLifetime() {
        QTemporaryDir directory;QVERIFY(directory.isValid());
        const auto marker=directory.filePath(QStringLiteral("complete"));
        Auth auth;auth.setUser(QStringLiteral("__fllm_output_flood__"));auth.setSession(marker);
        QVERIFY(start(auth));auto child=auth.findChild<QProcess *>();QVERIFY(child);
        QTRY_VERIFY_WITH_TIMEOUT(QFileInfo::exists(marker),10000);
        QCoreApplication::processEvents();
        QCOMPARE(child->readAllStandardOutput().size(),0);
        QCOMPARE(child->readAllStandardError().size(),0);
        QVERIFY(auth.isActive());auth.stop();QVERIFY(!auth.isActive());
    }
    void acceptedSocketIsOwnedAndRetiredWithOriginalAuth() {
        QLocalSocket peer;QPointer<QLocalSocket> accepted;
        {
            Auth auth;QVERIFY(start(auth));QVERIFY(connectPeer(peer,generation));
            QTRY_COMPARE(auth.findChildren<QLocalSocket *>().size(),1);
            accepted=auth.findChild<QLocalSocket *>();QVERIFY(accepted);
            QSignalSpy info(&auth,&Auth::info);SafeDataStream writer(&peer);
            writer<<INFO<<QStringLiteral("original helper diagnostic")<<Auth::INFO_UNKNOWN;writer.send();
            QTRY_COMPARE(info.count(),1);QCOMPARE(info[0][0].toString(),QStringLiteral("original helper diagnostic"));
        }
        QCoreApplication::sendPostedEvents(nullptr,QEvent::DeferredDelete);
        QVERIFY(accepted.isNull());QTRY_COMPARE(peer.state(),QLocalSocket::UnconnectedState);
    }
    void repeatedRejectedPeersDoNotAccumulateServerSockets() {
        Auth auth;QVERIFY(start(auth));QTest::qWait(10);const int before=descriptors();
        for(int i=0;i<200;++i) {
            QLocalSocket peer;QVERIFY(connectPeer(peer,generation+100000));
            QTRY_COMPARE(peer.state(),QLocalSocket::UnconnectedState);
            QCoreApplication::sendPostedEvents(nullptr,QEvent::DeferredDelete);
        }
        QVERIFY(auth.isActive());QVERIFY(auth.findChildren<QLocalSocket *>().isEmpty());
        QCOMPARE(descriptors(),before);
    }
    void duplicateAndOldGenerationCannotReplaceOriginalPeer() {
        Auth auth;QVERIFY(start(auth));const auto first=generation;
        QLocalSocket peer;QVERIFY(connectPeer(peer,first));QTRY_COMPARE(auth.findChildren<QLocalSocket *>().size(),1);
        QPointer<QLocalSocket> original=auth.findChild<QLocalSocket *>();
        QLocalSocket duplicate;QVERIFY(connectPeer(duplicate,first));QTRY_COMPARE(duplicate.state(),QLocalSocket::UnconnectedState);
        QCOMPARE(auth.findChild<QLocalSocket *>(),original.data());
        auth.start();QCOMPARE(auth.findChild<QProcess *>()->arguments().value(3).toLongLong(),first);
        auth.stop();QTRY_VERIFY(!auth.isActive());QCoreApplication::sendPostedEvents(nullptr,QEvent::DeferredDelete);QVERIFY(original.isNull());
        QVERIFY(start(auth));QVERIFY(generation>first);
        QLocalSocket stale;QVERIFY(connectPeer(stale,first));QTRY_COMPARE(stale.state(),QLocalSocket::UnconnectedState);
        QLocalSocket current;QVERIFY(connectPeer(current,generation));QTRY_COMPARE(auth.findChildren<QLocalSocket *>().size(),1);
    }
    void queuedDiagnosticSurvivesStopButQueuedAuthenticationDoesNot() {
        Auth auth;QVERIFY(start(auth));QLocalSocket peer;QVERIFY(connectPeer(peer,generation));
        QTRY_COMPARE(auth.findChildren<QLocalSocket *>().size(),1);
        QSignalSpy authentication(&auth,&Auth::authentication),error(&auth,&Auth::error),finished(&auth,&Auth::finished);
        SafeDataStream writer(&peer);writer<<AUTHENTICATED<<QStringLiteral("fixture-user");writer.send();
        writer<<ERROR<<QStringLiteral("original final startup details")<<Auth::ERROR_INTERNAL;writer.send();
        auth.stop();QTRY_COMPARE(finished.count(),1);QCOMPARE(authentication.count(),0);
        bool found=false;for(const auto &row:error)found|=row[0].toString()==QStringLiteral("original final startup details");QVERIFY(found);
        auth.request()->done();QCOMPARE(authentication.count(),0);
    }
    void partialHelloDoesNotBlockOriginalConnectionOrEventLoop() {
        Auth auth;QVERIFY(start(auth));QLocalSocket partial;partial.connectToServer(name);QVERIFY(partial.waitForConnected(2000));
        partial.write(QByteArray(3,'\0'));QVERIFY(partial.waitForBytesWritten(2000));
        QLocalSocket peer;QVERIFY(connectPeer(peer,generation));QTRY_COMPARE(auth.findChildren<QLocalSocket *>().size(),1);
        QSignalSpy info(&auth,&Auth::info);SafeDataStream writer(&peer);writer<<INFO<<QStringLiteral("still responsive")<<Auth::INFO_UNKNOWN;writer.send();
        QTRY_COMPARE(info.count(),1);partial.abort();
    }
    void partialBoundFrameCloseRetiresOriginalWithoutHanging() {
        Auth auth;QVERIFY(start(auth));QLocalSocket peer;QVERIFY(connectPeer(peer,generation));QTRY_COMPARE(auth.findChildren<QLocalSocket *>().size(),1);
        QSignalSpy error(&auth,&Auth::error);peer.write(QByteArray(3,'\0'));QVERIFY(peer.waitForBytesWritten(2000));
        peer.disconnectFromServer();QTRY_VERIFY(!error.isEmpty());
        QLocalSocket replacement;QVERIFY(connectPeer(replacement,generation));QTRY_COMPARE(replacement.state(),QLocalSocket::UnconnectedState);
        QVERIFY(auth.isActive());
    }
    void unclaimedPeerExpiresWithoutAffectingOriginalHelper() {
        Auth auth;QVERIFY(start(auth));QLocalSocket peer;peer.connectToServer(name);QVERIFY(peer.waitForConnected(2000));
        peer.write(QByteArray(1,'\0'));QVERIFY(peer.waitForBytesWritten(2000));
        QTRY_COMPARE_WITH_TIMEOUT(peer.state(),QLocalSocket::UnconnectedState,6500);
        QVERIFY(auth.isActive());QLocalSocket original;QVERIFY(connectPeer(original,generation));QTRY_COMPARE(auth.findChildren<QLocalSocket *>().size(),1);
    }
    void immediateObserverDeletionRetiresOriginalObjects() {
        QPointer<Auth> auth=new Auth;QVERIFY(start(*auth));QLocalSocket peer;QVERIFY(connectPeer(peer,generation));
        QTRY_COMPARE(auth->findChildren<QLocalSocket *>().size(),1);QPointer<QLocalSocket> original=auth->findChild<QLocalSocket *>();
        connect(auth,&Auth::error,this,[auth]{delete auth;});
        SafeDataStream writer(&peer);writer<<ERROR<<QStringLiteral("fixture deletion")<<Auth::ERROR_INTERNAL;writer.send();
        QTRY_VERIFY(auth.isNull());QVERIFY(original.isNull());QTRY_COMPARE(peer.state(),QLocalSocket::UnconnectedState);
    }
    void processFailureObserverCanDestroyOriginalAuth() {
        for (bool failedStart : {false, true}) {
            QPointer<Auth> auth = new Auth;
            QVERIFY(start(*auth));
            QPointer<QProcess> child = auth->findChild<QProcess *>();
            if (failedStart) {
                auth->stop();
                QTRY_VERIFY(!auth->isActive());
            }
            connect(auth, &Auth::error, this, [auth] { delete auth; });
            if (failedStart) child->start(QStringLiteral("/nonexistent/fllm-fixture-helper"));
            else child->kill();
            QTRY_VERIFY(auth.isNull());
            QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
            QVERIFY(child.isNull());
        }
    }
    void failedStartNotificationCannotRetireAReplacementRun() {
        Auth auth; QVERIFY(start(auth)); auth.stop();
        QTRY_VERIFY(!auth.isActive());
        auto *child=auth.findChild<QProcess *>(); QVERIFY(child);
        QSignalSpy finished(&auth,&Auth::finished),authentication(&auth,&Auth::authentication);
        bool replaced=false;
        const auto old=generation;
        connect(&auth,&Auth::error,this,[&] {
            if(replaced)return;
            replaced=true;
            auth.start();
        });
        child->start(QStringLiteral("/nonexistent/fllm-fixture-helper"));
        QTRY_VERIFY(replaced);
        QTRY_COMPARE(child->state(),QProcess::Running);
        generation=child->arguments().value(child->arguments().indexOf(QStringLiteral("--id"))+1).toLongLong();
        QVERIFY(generation>old);
        QCOMPARE(finished.count(),0);
        QLocalSocket peer; QVERIFY(connectPeer(peer,generation));
        QTRY_COMPARE(auth.findChildren<QLocalSocket *>().size(),1);
        SafeDataStream writer(&peer); writer<<AUTHENTICATED<<QStringLiteral("fixture-user"); writer.send();
        QTRY_COMPARE(authentication.count(),1);
        auth.stop();
    }
    void requestReplacementObserverCanDestroyOriginalAuth() {
        QPointer<Auth> auth = new Auth;
        QVERIFY(start(*auth));
        QLocalSocket peer; QVERIFY(connectPeer(peer, generation));
        QTRY_COMPARE(auth->findChildren<QLocalSocket *>().size(), 1);
        connect(auth->request(), &AuthRequest::promptsChanged, this, [auth] { delete auth; });
        SafeDataStream writer(&peer);
        writer << REQUEST << Request({Prompt(AuthPrompt::LOGIN_PASSWORD, QStringLiteral("dummy prompt"), true)});
        writer.send();
        QTRY_VERIFY(auth.isNull());
        QTRY_COMPARE(peer.state(), QLocalSocket::UnconnectedState);
    }
    void malformedPayloadCannotSignalAuthentication() {
        Auth auth;QVERIFY(start(auth));QLocalSocket peer;QVERIFY(connectPeer(peer,generation));QTRY_COMPARE(auth.findChildren<QLocalSocket *>().size(),1);
        QSignalSpy authentication(&auth,&Auth::authentication),error(&auth,&Auth::error);
        SafeDataStream writer(&peer);writer<<AUTHENTICATED;writer.send();
        QTRY_COMPARE(peer.state(),QLocalSocket::UnconnectedState);QCOMPARE(authentication.count(),0);QVERIFY(!error.isEmpty());
    }
};
QTEST_GUILESS_MAIN(HelperLifetimeTest)
#include "lifetime.moc"
