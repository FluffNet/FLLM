// SPDX-FileCopyrightText: 2026 FluffNet LLC
// SPDX-License-Identifier: GPL-2.0-or-later
#include <QtTest>
#include <QPointer>
#include <security/pam_appl.h>
#include "core.h"
#include <cstdlib>
#include <memory>
#include <QQmlListProperty>
#define private public
#include "../../src/auth/AuthRequest.h"
#undef private
#include "../../src/auth/AuthMessages.h"

class HelperMemoryTest : public QObject {
    Q_OBJECT
private slots:
    void replacementReleasesRetiredPrompts() {
        PLASMALOGIN::AuthRequest request(nullptr);
        const PLASMALOGIN::Request input{{{PLASMALOGIN::AuthPrompt::LOGIN_PASSWORD, QStringLiteral("fixture only"), true}}};
        request.setRequest(&input);
        for (int i = 0; i < 1000; ++i) {
            QPointer<PLASMALOGIN::AuthPrompt> old = request.prompts().first();
            old->setResponse("dummy-only");
            request.setRequest(&input);
            QCOMPARE(request.request().prompts.first().response, QByteArray());
            QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
            QVERIFY(old.isNull());
            QCOMPARE(request.findChildren<PLASMALOGIN::AuthPrompt *>().size(), 1);
        }
        request.setRequest(nullptr);
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        QVERIFY(request.findChildren<PLASMALOGIN::AuthPrompt *>().isEmpty());
    }
    void promptSignalsAndWireValuesStayCompatible() {
        PLASMALOGIN::AuthRequest request(nullptr);
        const PLASMALOGIN::Request input{{{PLASMALOGIN::AuthPrompt::LOGIN_USER, QStringLiteral("שם משתמש"), false},
                                           {PLASMALOGIN::AuthPrompt::LOGIN_PASSWORD, QStringLiteral("password"), true}}};
        request.setRequest(&input);
        request.setFinishAutomatically(true);
        QSignalSpy finished(&request, &PLASMALOGIN::AuthRequest::finished);
        auto prompts = request.prompts();
        QCOMPARE(prompts[0]->message(), input.prompts[0].message);
        QCOMPARE(prompts[1]->type(), PLASMALOGIN::AuthPrompt::LOGIN_PASSWORD);
        QVERIFY(prompts[1]->hidden());
        QSignalSpy changed(prompts[1], &PLASMALOGIN::AuthPrompt::responseChanged);
        prompts[0]->setResponse("fixture-user");
        prompts[1]->setResponse("dummy-only");
        prompts[1]->setResponse("dummy-only");
        QCOMPARE(changed.count(), 1);
        QCOMPARE(request.request().prompts[1].response, QByteArray("dummy-only"));
        QVERIFY(prompts[1]->responseFake().isEmpty());
        QCOMPARE(finished.count(), 1);
        request.done();
        QCOMPARE(finished.count(), 1);
        request.setRequest(nullptr);
        request.done();
        QCOMPARE(finished.count(), 1);
    }
    void prefilledPromptStillAllowsOneExplicitCompletion() {
        PLASMALOGIN::AuthRequest request(nullptr);
        request.setFinishAutomatically(true);
        PLASMALOGIN::Request input{{{PLASMALOGIN::AuthPrompt::LOGIN_USER, QStringLiteral("fixture"), false}}};
        input.prompts[0].response = "fixture-user";
        QSignalSpy finished(&request, &PLASMALOGIN::AuthRequest::finished);
        request.setRequest(&input);
        QCOMPARE(finished.count(), 0);
        request.done();
        QCOMPARE(finished.count(), 1);
        request.done();
        QCOMPARE(finished.count(), 1);
    }
    void responseArrayMatchesActualLinuxPamAbi() {
        static_assert(PAM_MAX_NUM_MSG == 32 && PAM_SUCCESS == 0 && PAM_BUF_ERR == 5 && PAM_CONV_ERR == 19);
        const QByteArray user("fixture-user"), password("dummy-only");
        const FllmPamReply inputs[] = {
            {reinterpret_cast<const unsigned char *>(user.constData()), size_t(user.size()), PAM_PROMPT_ECHO_ON},
            {reinterpret_cast<const unsigned char *>(password.constData()), size_t(password.size()), PAM_PROMPT_ECHO_OFF},
            {nullptr, 0, PAM_TEXT_INFO},
        };
        pam_response *response = nullptr;
        QCOMPARE(fllm_pam_responses(inputs, 3, &response), PAM_SUCCESS);
        QVERIFY(response);
        QCOMPARE(QByteArray(response[0].resp), user);
        QCOMPARE(QByteArray(response[1].resp), password);
        QVERIFY(!response[2].resp);
        for (int i = 0; i < 3; ++i) {
            QCOMPARE(response[i].resp_retcode, 0);
            std::free(response[i].resp);
        }
        std::free(response);
    }
};
QTEST_GUILESS_MAIN(HelperMemoryTest)
#include "probe.moc"
