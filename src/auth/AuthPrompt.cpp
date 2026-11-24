/*
 * Qt Authentication Library
 * SPDX-FileCopyrightText: 2013 Martin Bříza <mbriza@redhat.com>
 *
 * SPDX-License-Identifier: LGPL-2.1-or-later
 *
 */

#include "AuthPrompt.h"
#include "Auth.h"
#include "AuthMessages.h"

namespace PLASMALOGIN
{
AuthPrompt::AuthPrompt(const Prompt *prompt, AuthRequest *parent)
    : QObject(parent)
    , m_state(fllm_auth_prompt_new(prompt->type, rustText(prompt->message), prompt->hidden,
                                  {reinterpret_cast<const unsigned char *>(prompt->response.constData()), size_t(prompt->response.size())}),
              fllm_auth_prompt_free)
{
}

AuthPrompt::~AuthPrompt() = default;

AuthPrompt::Type AuthPrompt::type() const
{
    return Type(fllm_auth_prompt_kind(m_state.get()));
}

QString AuthPrompt::message() const
{
    return qtText(fllm_auth_prompt_message(m_state.get()));
}

QByteArray AuthPrompt::response() const
{
    const auto response = fllm_auth_prompt_response(m_state.get());
    return QByteArray(reinterpret_cast<const char *>(response.data), qsizetype(response.len));
}

QByteArray AuthPrompt::responseFake()
{
    return QByteArray();
}

void AuthPrompt::setResponse(const QByteArray &r)
{
    if (fllm_auth_prompt_set_response(m_state.get(), {reinterpret_cast<const unsigned char *>(r.constData()), size_t(r.size())})) {
        Q_EMIT responseChanged();
    }
}

bool AuthPrompt::hidden() const
{
    return fllm_auth_prompt_hidden(m_state.get());
}
}

#include "moc_AuthPrompt.cpp"
