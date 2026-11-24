/*
 * Message IDs to pass between the library and the helper
 * SPDX-FileCopyrightText: 2013 Martin Bříza <mbriza@redhat.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 */

#ifndef MESSAGES_H
#define MESSAGES_H

#include <QtCore/QDataStream>
#include <QtCore/QProcessEnvironment>

#include "Auth.h"

namespace PLASMALOGIN
{
class Prompt
{
public:
    Prompt()
    {
    }
    Prompt(AuthPrompt::Type type, QString message, bool hidden)
        : type(type)
        , message(message)
        , hidden(hidden)
    {
    }
    Prompt(const Prompt &o)
        : type(o.type)
        , response(o.response)
        , message(o.message)
        , hidden(o.hidden)
    {
    }
    ~Prompt()
    {
        clear();
    }
    Prompt &operator=(const Prompt &o)
    {
        type = o.type;
        response = o.response;
        message = o.message;
        hidden = o.hidden;
        return *this;
    }
    bool operator==(const Prompt &o) const
    {
        return type == o.type && response == o.response && message == o.message && hidden == o.hidden;
    }
    bool valid() const
    {
        return !(type == AuthPrompt::NONE && response.isEmpty() && message.isEmpty());
    }
    void clear()
    {
        type = AuthPrompt::NONE;
        // overwrite the whole thing with zeroes before clearing
        memset(response.data(), 0, response.length());
        response.clear();
        message.clear();
        hidden = false;
    }

    AuthPrompt::Type type{AuthPrompt::NONE};
    QByteArray response{};
    QString message{};
    bool hidden{false};
};

class Request
{
public:
    Request()
    {
    }
    Request(QList<Prompt> prompts)
        : prompts(prompts)
    {
    }
    Request(const Request &o)
        : prompts(o.prompts)
    {
    }
    Request &operator=(const Request &o)
    {
        prompts = QList<Prompt>(o.prompts);
        return *this;
    }
    bool operator==(const Request &o) const
    {
        return prompts == o.prompts;
    }
    bool valid() const
    {
        return !(prompts.isEmpty());
    }
    void clear()
    {
        prompts.clear();
    }

    QList<Prompt> prompts{};
};

enum Msg {
    MSG_UNKNOWN = 0,
    HELLO = 1,
    ERROR,
    INFO,
    REQUEST,
    AUTHENTICATED,
    SESSION_STATUS,
    DISPLAY_SERVER_STARTED,
    MSG_LAST,
};

inline QDataStream &operator<<(QDataStream &s, const Msg &m)
{
    s << qint32(m);
    return s;
}

inline QDataStream &operator>>(QDataStream &s, Msg &m)
{
    // TODO seriously?
    qint32 i = 0;
    s >> i;
    if (i >= MSG_LAST || i <= MSG_UNKNOWN) {
        s.setStatus(QDataStream::ReadCorruptData);
        return s;
    }
    m = Msg(i);
    return s;
}

inline QDataStream &operator<<(QDataStream &s, const Auth::Error &m)
{
    s << qint32(m);
    return s;
}

inline QDataStream &operator>>(QDataStream &s, Auth::Error &m)
{
    // TODO seriously?
    qint32 i = 0;
    s >> i;
    if (i >= Auth::_ERROR_LAST || i < Auth::ERROR_NONE) {
        s.setStatus(QDataStream::ReadCorruptData);
        return s;
    }
    m = Auth::Error(i);
    return s;
}

inline QDataStream &operator<<(QDataStream &s, const Auth::Info &m)
{
    s << qint32(m);
    return s;
}

inline QDataStream &operator>>(QDataStream &s, Auth::Info &m)
{
    // TODO seriously?
    qint32 i = 0;
    s >> i;
    if (i >= Auth::_INFO_LAST || i < Auth::INFO_NONE) {
        s.setStatus(QDataStream::ReadCorruptData);
        return s;
    }
    m = Auth::Info(i);
    return s;
}

inline QDataStream &operator<<(QDataStream &s, const QProcessEnvironment &m)
{
    s << m.toStringList();
    return s;
}

inline QDataStream &operator>>(QDataStream &s, QProcessEnvironment &m)
{
    QStringList l;
    s >> l;
    if (s.status() != QDataStream::Ok) return s;
    QProcessEnvironment decoded;
    for (const auto &entry : l) {
        const auto pos = fllm_helper_environment_key(rustText(entry));
        if (pos < 0) {
            s.setStatus(QDataStream::ReadCorruptData);
            return s;
        }
        decoded.insert(entry.left(pos), entry.mid(pos + 1));
    }
    m = decoded;
    return s;
}

inline QDataStream &operator<<(QDataStream &s, const Prompt &m)
{
    s << qint32(m.type) << m.message << m.hidden << m.response;
    return s;
}

inline QDataStream &operator>>(QDataStream &s, Prompt &m)
{
    qint32 type = 0;
    QString message;
    bool hidden = false;
    QByteArray response;
    s >> type >> message >> hidden >> response;
    if (s.status() != QDataStream::Ok || !fllm_auth_prompt_kind_valid(type)) {
        s.setStatus(QDataStream::ReadCorruptData);
        response.fill('\0');
        return s;
    }
    m.type = AuthPrompt::Type(type);
    m.message = message;
    m.hidden = hidden;
    m.response = response;
    return s;
}

inline QDataStream &operator<<(QDataStream &s, const Request &m)
{
    qint32 length = m.prompts.length();
    s << length;
    for (const Prompt &p : std::as_const(m.prompts)) {
        s << p;
    }
    return s;
}

inline QDataStream &operator>>(QDataStream &s, Request &m)
{
    QList<Prompt> prompts;
    qint32 length = 0;
    s >> length;
    if (s.status() != QDataStream::Ok || !fllm_auth_prompt_count_valid(length)) {
        s.setStatus(QDataStream::ReadCorruptData);
        return s;
    }
    for (int i = 0; i < length; i++) {
        Prompt p;
        s >> p;
        if (s.status() != QDataStream::Ok) return s;
        prompts << p;
    }
    if (prompts.length() != length) {
        s.setStatus(QDataStream::ReadCorruptData);
        return s;
    }
    m.prompts = prompts;
    return s;
}
}

#endif // MESSAGES_H
