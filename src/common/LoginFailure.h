// SPDX-FileCopyrightText: 2026 FluffNet LLC
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QString>
#include <array>
extern "C" size_t fllm_failure(unsigned, const char *, const char *, int, unsigned char *, size_t);
extern "C" bool fllm_expected_missing_autologin(const char *, const char *);
namespace LoginFailure {
inline bool expectedMissingAutologin(const QString &user, const QString &session)
{
    const auto account = user.toUtf8();
    const auto entry = session.toUtf8();
    return fllm_expected_missing_autologin(account.constData(), entry.constData());
}
inline QString call(unsigned op, const QString &seat, const QString &value = {}, int code = 0)
{
    const auto key = seat.toUtf8();
    const auto text = value.toUtf8();
    std::array<unsigned char, 8193> result{};
    const auto size = fllm_failure(op, key.constData(), text.constData(), code, result.data(), result.size());
    return QString::fromUtf8(reinterpret_cast<const char *>(result.data()), size);
}
}
