// Modified by FluffNet LLC, 2026-10-29.
/*
 * PAM authentication backend
 * SPDX-FileCopyrightText: 2013 Martin Bříza <mbriza@redhat.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 */

#include "PamBackend.h"
#include "Auth.h"
#include "HelperApp.h"
#include "PamHandle.h"
#include "Identity.h"
#include "core.h"
#include "UserSession.h"
#include "VirtualTerminal.h"

#include <QtCore/QDebug>
#include <QtCore/QProcessEnvironment>
#include <QtCore/QString>


namespace PLASMALOGIN
{
PamData::PamData()
    : m_state(fllm_pam_data_new(), fllm_pam_data_free)
{
}

Request PamData::getRequest() const
{
    Request result;
    for (size_t i = 0; i < fllm_pam_data_count(m_state.get()); ++i) {
        const auto *row = fllm_pam_data_prompt(m_state.get(), i);
        result.prompts.append(Prompt(AuthPrompt::Type(fllm_auth_prompt_kind(row)),
                                    qtText(fllm_auth_prompt_message(row)), fllm_auth_prompt_hidden(row)));
    }
    return result;
}

bool PamData::completeRequest(const Request &request)
{
    QList<FllmPamPrompt> rows;
    for (const auto &prompt : request.prompts) {
        rows.append({int(prompt.type), rustText(prompt.message), prompt.hidden,
                     reinterpret_cast<const unsigned char *>(prompt.response.constData()), size_t(prompt.response.size())});
    }
    if (!fllm_pam_data_complete(m_state.get(), rows.constData(), size_t(rows.size()))) {
        qWarning() << "[PAM] Original request/response identity does not match";
        return false;
    }
    return true;
}

PamBackend::PamBackend(HelperApp *parent)
    : QObject(parent)
    , m_app(parent)
    , m_data(new PamData())
    , m_pam(new PamHandle(this))
{
}

PamBackend::~PamBackend()
{
    // The original conversation must outlive pam_end and module cleanup.
    delete m_pam;
    delete m_data;
}

bool PamBackend::start(const QString &user)
{
    if (m_pam->loginStart(user, m_greeter, m_autologin)) return true;
    m_app->error(m_pam->errorString(), Auth::Error(m_pam->loginErrorKind()));
    return false;
}

bool PamBackend::authenticate()
{
    if (m_pam->loginAuthenticate()) return true;
    m_app->error(m_pam->errorString(), Auth::Error(m_pam->loginErrorKind()));
    return false;
}

bool PamBackend::openSession()
{
    QProcessEnvironment sessionEnv = m_app->session()->processEnvironment();
    QString tty, display;
    if (sessionEnv.contains(QStringLiteral("XDG_VTNR"))) {
        tty = VirtualTerminal::path(sessionEnv.value(QStringLiteral("XDG_VTNR")).toInt());
    }
    if (sessionEnv.value(QStringLiteral("XDG_SESSION_TYPE")) == QLatin1String("x11")
        && sessionEnv.value(QStringLiteral("XDG_SESSION_CLASS")) == QLatin1String("user")
        && !sessionEnv.value(QStringLiteral("DISPLAY")).isEmpty()) {
        display = sessionEnv.value(QStringLiteral("DISPLAY"));
    }
    if (!m_pam->loginOpen(tty, display, sessionEnv)) {
        m_app->error(m_pam->errorString(), Auth::Error(m_pam->loginErrorKind()));
        return false;
    }
    sessionEnv.insert(m_pam->getEnv());
    m_app->session()->setProcessEnvironment(sessionEnv);

    QProcessEnvironment env = m_app->session()->processEnvironment();
    const Identity pw(m_app->user());
    if (pw) {
        env.insert(QStringLiteral("HOME"), pw.text(1));
        env.insert(QStringLiteral("PWD"), pw.text(1));
        env.insert(QStringLiteral("SHELL"), pw.text(2));
        env.insert(QStringLiteral("USER"), pw.text(0));
        env.insert(QStringLiteral("LOGNAME"), pw.text(0));
    }
    if (env.value(QStringLiteral("XDG_SESSION_CLASS")) == QLatin1String("greeter")) {
        env.insert(QStringLiteral("QT_NO_XDG_DESKTOP_PORTAL"), QStringLiteral("1"));
    }
    m_app->session()->setProcessEnvironment(env);
    return m_app->session()->start();
}

bool PamBackend::closeSession()
{
    if (m_pam->loginCleanup()) return true;
    qWarning() << "[PAM] Original session/credential cleanup failed:" << m_pam->errorString();
    m_app->error(m_pam->errorString(), Auth::ERROR_INTERNAL);
    return false;
}

QString PamBackend::userName()
{
    return QString::fromLocal8Bit((const char *)m_pam->getItem(PAM_USER));
}

int PamBackend::converse(int n, const struct pam_message **msg, struct pam_response **resp)
{
    static_assert(PAM_MAX_NUM_MSG == 32 && PAM_BUF_ERR == 5 && PAM_CONV_ERR == 19);
    if (!resp) return PAM_CONV_ERR;
    *resp = nullptr;
    if (!msg || n <= 0 || n > PAM_MAX_NUM_MSG) return PAM_CONV_ERR;
    // The Qt bridge only converts the module's local encoding. Rust owns the
    // batch policy, prediction, request decision and response-array lifetime.
    QList<QString> text;
    for (int i = 0; i < n; ++i) {
        if (!msg[i] || !msg[i]->msg) return PAM_CONV_ERR;
        text.append(QString::fromLocal8Bit(msg[i]->msg));
    }
    QList<FllmPamMessage> messages;
    for (int i = 0; i < n; ++i) messages.append({msg[i]->msg_style, rustText(text[i])});
    return fllm_pam_batch(m_data->state(), messages.constData(), size_t(n), this,
        [](void *context) {
            auto *self = static_cast<PamBackend *>(context);
            const auto sent = self->m_data->getRequest();
            const auto received = self->m_app->request(sent);
            return received.valid() && self->m_data->completeRequest(received);
        },
        [](void *context, FllmText text, bool error, int32_t kind) {
            auto *self = static_cast<PamBackend *>(context);
            if (error) self->m_app->error(qtText(text), Auth::Error(kind));
            else self->m_app->info(qtText(text), Auth::Info(kind));
        }, resp);
}

void PamBackend::setAutologin(bool on)
{
    m_autologin = on;
}

void PamBackend::setGreeter(bool on)
{
    m_greeter = on;
}
}

#include "moc_PamBackend.cpp"
