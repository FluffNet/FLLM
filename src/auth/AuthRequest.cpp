/*
 * Qt Authentication Library
 * SPDX-FileCopyrightText: 2013 Martin Bříza <mbriza@redhat.com>
 *
 * SPDX-License-Identifier: LGPL-2.1-or-later
 *
 */

#include "AuthRequest.h"
#include "Auth.h"
#include "AuthMessages.h"
#include "core.h"
#include <memory>
#include <QPointer>

namespace PLASMALOGIN
{
class AuthRequest::Private : public QObject
{
public:
    explicit Private(QObject *parent) : QObject(parent) {}
    QList<AuthPrompt *> prompts{};
    std::unique_ptr<FllmAuthRequest, decltype(&fllm_auth_request_free)> state{fllm_auth_request_new(), fllm_auth_request_free};
};

AuthRequest::AuthRequest(Auth *parent)
    : QObject(parent)
    , d(new Private(this))
{
}

void AuthRequest::setRequest(const Request *request)
{
    QList<QPointer<AuthPrompt>> promptsCopy;
    for (auto *prompt : d->prompts) promptsCopy.append(prompt);
    d->prompts.clear();
    const auto generation = fllm_auth_request_begin(d->state.get(), request ? size_t(request->prompts.size()) : 0, request != nullptr);
    if (request != nullptr && generation) {
        for (const Prompt &p : std::as_const(request->prompts)) {
            AuthPrompt *qap = new AuthPrompt(&p, this);
            const auto index = size_t(d->prompts.size());
            d->prompts << qap;
            connect(qap, &AuthPrompt::responseChanged, d, [this, prompt = QPointer<AuthPrompt>(qap), generation, index] {
                if (prompt && fllm_auth_request_response(d->state.get(), generation, index, !prompt->response().isEmpty())) Q_EMIT finished();
            });
            fllm_auth_request_seed(d->state.get(), generation, index, !qap->response().isEmpty());
        }
    }
    QPointer<AuthRequest> self(this);
    for (const auto &prompt : promptsCopy) if (prompt) disconnect(prompt, nullptr, d, nullptr);
    Q_EMIT promptsChanged();
    if (!self) return;
    // Replaced prompts are no longer in the QML model. Retire them on every
    // replacement, including another non-empty request, after notifying QML.
    for (const auto &prompt : promptsCopy) {
        if (!prompt) continue;
        prompt->setResponse({});
        if (!self) return;
        if (prompt) prompt->deleteLater();
    }
}

QList<AuthPrompt *> AuthRequest::prompts()
{
    return d->prompts;
}

QQmlListProperty<AuthPrompt> AuthRequest::promptsDecl()
{
    return QQmlListProperty<AuthPrompt>(this, &d->prompts);
}

void AuthRequest::done()
{
    if (fllm_auth_request_done(d->state.get())) Q_EMIT finished();
}

void AuthRequest::fillOriginal(const QByteArray &user, const QByteArray &password)
{
    QPointer<AuthRequest> original(this);
    const auto generation = fllm_auth_request_generation(d->state.get());
    QList<QPointer<AuthPrompt>> rows;
    for (auto *prompt : d->prompts) rows.append(prompt);
    for (qsizetype index=0; index<rows.size(); ++index) {
        if (!original || !rows[index]) return;
        const auto field = fllm_auth_request_fill_field(d->state.get(),generation,size_t(index));
        if (!field) return;
        rows[index]->setResponse(field==1 ? user : password);
    }
    if (original && generation==fllm_auth_request_generation(d->state.get()) && !rows.isEmpty()) done();
}

bool AuthRequest::finishAutomatically()
{
    return fllm_auth_request_automatic(d->state.get());
}

void AuthRequest::setFinishAutomatically(bool value)
{
    if (fllm_auth_request_set_automatic(d->state.get(), value)) {
        Q_EMIT finishAutomaticallyChanged();
    }
}

Request AuthRequest::request() const
{
    Request r;
    for (const AuthPrompt *qap : std::as_const(d->prompts)) {
        Prompt p;
        p.hidden = qap->hidden();
        p.message = qap->message();
        p.response = qap->response();
        p.type = qap->type();
        r.prompts << p;
    }
    return r;
}
}

#include "moc_AuthRequest.cpp"
