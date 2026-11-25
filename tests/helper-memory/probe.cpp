// SPDX-FileCopyrightText: 2026 FluffNet LLC
// SPDX-License-Identifier: GPL-2.0-or-later
#include <QtTest>
#include <QPointer>
#include <security/pam_appl.h>
#include "core.h"
#include <cstdlib>
#include <cstring>
#include <memory>
#include <QQmlListProperty>
#define private public
#include "../../src/auth/AuthRequest.h"
#undef private
#include "../../src/auth/AuthMessages.h"

struct BatchFixture {
    std::unique_ptr<FllmPamData,decltype(&fllm_pam_data_free)> data{fllm_pam_data_new(),fllm_pam_data_free};
    int requests=0,errors=0,infos=0;bool cancel=false,pretend=false;
    static bool respond(void *ctx) {
        auto *self=static_cast<BatchFixture *>(ctx);++self->requests;
        if(self->cancel)return false;
        if(self->pretend)return true;
        QList<FllmPamPrompt> rows;
        const auto count=fllm_pam_data_count(self->data.get());
        for(size_t i=0;i<count;++i){const auto *row=fllm_pam_data_prompt(self->data.get(),i);
            static const QByteArray user("fixture-user"),password("dummy-only");
            const auto &bytes=fllm_auth_prompt_hidden(row)?password:user;
            rows.append({fllm_auth_prompt_kind(row),fllm_auth_prompt_message(row),fllm_auth_prompt_hidden(row),reinterpret_cast<const unsigned char *>(bytes.constData()),size_t(bytes.size())});
        }
        return fllm_pam_data_complete(self->data.get(),rows.constData(),size_t(rows.size()));
    }
    static void notice(void *ctx,FllmText,bool error,int32_t) {auto *self=static_cast<BatchFixture *>(ctx);if(error)++self->errors;else ++self->infos;}
    int call(const QList<FllmPamMessage> &rows,pam_response **out) {
        return fllm_pam_batch(data.get(),rows.constData(),size_t(rows.size()),this,respond,notice,out);
    }
    static void release(pam_response *out,int count){for(int i=0;i<count;++i){if(out[i].resp)std::memset(out[i].resp,0,std::strlen(out[i].resp));std::free(out[i].resp);}std::free(out);}
};

class HelperMemoryTest : public QObject {
    Q_OBJECT
private slots:
    void originalPamConversationOwnsExactlyMatchingReplies() {
        using PLASMALOGIN::AuthPrompt;
        std::unique_ptr<FllmPamData, decltype(&fllm_pam_data_free)> data(fllm_pam_data_new(), fllm_pam_data_free);
        const QString login = QStringLiteral("login:"), password = QStringLiteral("Password: ");
        QVERIFY(fllm_pam_data_insert(data.get(), PAM_PROMPT_ECHO_ON, rustText(login), true));
        QCOMPARE(fllm_pam_data_count(data.get()), size_t(2));
        QCOMPARE(fllm_auth_prompt_kind(fllm_pam_data_prompt(data.get(), 0)), int(AuthPrompt::LOGIN_USER));
        QCOMPARE(qtText(fllm_auth_prompt_message(fllm_pam_data_prompt(data.get(), 1))), password);
        const QByteArray user("fixture-user"), value("dummy-only");
        FllmPamPrompt rows[] = {
            {AuthPrompt::LOGIN_USER,rustText(login),false,reinterpret_cast<const unsigned char *>(user.constData()),size_t(user.size())},
            {AuthPrompt::LOGIN_PASSWORD,rustText(password),true,reinterpret_cast<const unsigned char *>(value.constData()),size_t(value.size())},
        };
        rows[1].hidden = false;
        QVERIFY(!fllm_pam_data_complete(data.get(),rows,2));
        rows[1].hidden = true;
        QVERIFY(fllm_pam_data_complete(data.get(),rows,2));
        QVERIFY(!fllm_pam_data_complete(data.get(),rows,2));
        auto bytes = fllm_pam_data_take(data.get(),PAM_PROMPT_ECHO_ON,rustText(login));
        QCOMPARE(QByteArray(reinterpret_cast<const char *>(bytes.data),qsizetype(bytes.len)),user);
        QVERIFY(!fllm_pam_data_insert(data.get(),PAM_PROMPT_ECHO_OFF,rustText(password),true));
        bytes = fllm_pam_data_take(data.get(),PAM_PROMPT_ECHO_OFF,rustText(password));
        QCOMPARE(QByteArray(reinterpret_cast<const char *>(bytes.data),qsizetype(bytes.len)),value);
        fllm_pam_data_clear_taken(data.get());
        QCOMPARE(fllm_pam_data_count(data.get()),size_t(0));
    }
    void migratedPromptClassificationMatchesOriginalQtExpressions() {
        using PLASMALOGIN::AuthPrompt;
        const auto original = [](const QString &message) {
            auto matches = [&message](const QString &pattern) {
                return QRegularExpression(pattern,QRegularExpression::CaseInsensitiveOption).match(message).hasMatch();
            };
            if (!matches(QStringLiteral("\\bpassword\\b"))) return AuthPrompt::UNKNOWN;
            if (matches(QStringLiteral("\\b(re-?(enter|type)|again|confirm|repeat)\\b"))) return AuthPrompt::CHANGE_REPEAT;
            if (matches(QStringLiteral("\\bnew\\b"))) return AuthPrompt::CHANGE_NEW;
            if (matches(QStringLiteral("\\b(old|current)\\b"))) return AuthPrompt::CHANGE_CURRENT;
            return AuthPrompt::LOGIN_PASSWORD;
        };
        const QStringList prefixes{QString(),QStringLiteral("new "),QStringLiteral("Old "),QStringLiteral("CURRENT "),QStringLiteral("re-enter "),QStringLiteral("RETYPE "),QStringLiteral("again "),QStringLiteral("repeat_new "),QStringLiteral("חדש "),QStringLiteral("ſ"),QStringLiteral("K"),QStringLiteral("\n")};
        const QStringList words{QStringLiteral("password"),QStringLiteral("PASSWORD"),QStringLiteral("paſſword"),QStringLiteral("passWord"),QStringLiteral("passwordless"),QStringLiteral("_password"),QStringLiteral("password_"),QStringLiteral("סיסמה"),QStringLiteral("token")};
        const QStringList suffixes{QString(),QStringLiteral(": "),QStringLiteral(" confirm"),QStringLiteral("é"),QStringLiteral("ſ"),QStringLiteral("K"),QStringLiteral("\n"),QStringLiteral("_new")};
        for (const auto &prefix : prefixes) for (const auto &word : words) for (const auto &suffix : suffixes) {
            const QString message = prefix + word + suffix;
            std::unique_ptr<FllmPamData, decltype(&fllm_pam_data_free)> data(fllm_pam_data_new(),fllm_pam_data_free);
            QVERIFY(fllm_pam_data_insert(data.get(),PAM_PROMPT_ECHO_OFF,rustText(message),false));
            QCOMPARE(fllm_auth_prompt_kind(fllm_pam_data_prompt(data.get(),0)),int(original(message)));
        }
    }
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
    void originalCredentialFillCannotPopulateReplacement() {
        using namespace PLASMALOGIN;
        AuthRequest request(nullptr);
        const Request two{{{AuthPrompt::LOGIN_USER,"user",false},{AuthPrompt::LOGIN_PASSWORD,"password",true}}};
        const Request replacement{{{AuthPrompt::LOGIN_PASSWORD,"replacement",true}}};
        request.setRequest(&two);
        QSignalSpy finished(&request,&AuthRequest::finished);
        connect(request.prompts().first(),&AuthPrompt::responseChanged,&request,[&]{request.setRequest(&replacement);});
        request.fillOriginal("fixture-user","dummy-only");
        QCOMPARE(request.prompts().size(),1);
        QCOMPARE(request.request().prompts.first().response,QByteArray());
        QCOMPARE(finished.size(),0);
        request.fillOriginal("fixture-user","next-dummy");
        QCOMPARE(request.request().prompts.first().response,QByteArray("next-dummy"));
        QCOMPARE(finished.size(),1);
        request.fillOriginal("fixture-user","late-dummy");
        QCOMPARE(request.request().prompts.first().response,QByteArray("next-dummy"));
        QCOMPARE(finished.size(),1);
    }
    void originalCredentialFillToleratesImmediateDestruction() {
        using namespace PLASMALOGIN;
        QPointer<AuthRequest> request=new AuthRequest(nullptr);
        const Request two{{{AuthPrompt::LOGIN_USER,"user",false},{AuthPrompt::LOGIN_PASSWORD,"password",true}}};
        request->setRequest(&two);
        connect(request->prompts().first(),&AuthPrompt::responseChanged,this,[&]{delete request.data();});
        request->fillOriginal("fixture-user","dummy-only");
        QVERIFY(!request);
    }
    void originalCredentialFillKeepsSingleAndDoubleLayouts() {
        using namespace PLASMALOGIN;
        AuthRequest request(nullptr);
        for(int count=1;count<=3;++count) {
            Request input;
            for(int i=0;i<count;++i) input.prompts.append({AuthPrompt::UNKNOWN,"fixture",true});
            request.setRequest(&input);
            QSignalSpy finished(&request,&AuthRequest::finished);
            request.fillOriginal("fixture-user","dummy-only");
            const auto result=request.request();
            for(int i=0;i<count;++i) {
                const QByteArray expected=count==3 ? QByteArray() : QByteArray(count==2&&i==0 ? "fixture-user" : "dummy-only");
                QCOMPARE(result.prompts[i].response,expected);
            }
            QCOMPARE(finished.size(),count==3?0:1);
        }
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
    void rustBatchPreservesPredictionOriginalRepliesAndNativeArray() {
        BatchFixture fixture;const QString login=QStringLiteral("login:"),password=QStringLiteral("Password: "),info=QStringLiteral("fixture info"),error=QStringLiteral("fixture error");
        pam_response *out=nullptr;
        QCOMPARE(fixture.call({{PAM_PROMPT_ECHO_ON,rustText(login)}},&out),PAM_SUCCESS);QVERIFY(out);
        QCOMPARE(QByteArray(out[0].resp),QByteArray("fixture-user"));BatchFixture::release(out,1);QCOMPARE(fixture.requests,1);
        QCOMPARE(fixture.call({{PAM_PROMPT_ECHO_OFF,rustText(password)}},&out),PAM_SUCCESS);
        QCOMPARE(QByteArray(out[0].resp),QByteArray("dummy-only"));BatchFixture::release(out,1);QCOMPARE(fixture.requests,1);
        QCOMPARE(fixture.call({{PAM_TEXT_INFO,rustText(info)},{PAM_PROMPT_ECHO_ON,rustText(login)},{PAM_ERROR_MSG,rustText(error)},{PAM_PROMPT_ECHO_OFF,rustText(password)}},&out),PAM_SUCCESS);
        QVERIFY(!out[0].resp);QCOMPARE(QByteArray(out[1].resp),QByteArray("fixture-user"));QVERIFY(!out[2].resp);QCOMPARE(QByteArray(out[3].resp),QByteArray("dummy-only"));
        BatchFixture::release(out,4);QCOMPARE(fixture.requests,2);QCOMPARE(fixture.errors,1);QCOMPARE(fixture.infos,1);
    }
    void rustBatchRejectsWholeMalformedBatchAndUncompletedRequest() {
        BatchFixture fixture;const QString password=QStringLiteral("Password: ");pam_response *out=nullptr;
        QCOMPARE(fixture.call({{PAM_TEXT_INFO,rustText(password)},{99,rustText(password)}},&out),PAM_CONV_ERR);
        QVERIFY(!out);QCOMPARE(fixture.infos,0);QCOMPARE(fixture.requests,0);
        fixture.cancel=true;QCOMPARE(fixture.call({{PAM_PROMPT_ECHO_OFF,rustText(password)}},&out),PAM_CONV_ERR);QVERIFY(!out);
        fixture.cancel=false;fixture.pretend=true;QCOMPARE(fixture.call({{PAM_PROMPT_ECHO_OFF,rustText(password)}},&out),PAM_CONV_ERR);QVERIFY(!out);
        fixture.pretend=false;QCOMPARE(fixture.call({{PAM_PROMPT_ECHO_OFF,rustText(password)}},&out),PAM_SUCCESS);BatchFixture::release(out,1);
    }
    void malformedRequestCountAndKindsNeverCreatePrompts() {
        for (qint32 length : {qint32(-1), qint32(65), qint32(2147483647), qint32(2)}) {
            QByteArray bytes;QDataStream write(&bytes,QIODevice::WriteOnly);write<<length;
            PLASMALOGIN::Request value;QDataStream read(bytes);read>>value;
            QVERIFY(read.status()!=QDataStream::Ok);QVERIFY(value.prompts.isEmpty());
        }
        QByteArray bytes;QDataStream write(&bytes,QIODevice::WriteOnly);
        write<<qint32(1)<<qint32(999)<<QStringLiteral("dummy")<<true<<QByteArray("dummy-only");
        PLASMALOGIN::Request value;QDataStream read(bytes);read>>value;
        QVERIFY(read.status()!=QDataStream::Ok);QVERIFY(value.prompts.isEmpty());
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
