// SPDX-FileCopyrightText: 2026 FluffNet LLC
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "core.h"
#include <memory>
namespace PLASMALOGIN {
// Qt string adapter only. The original NSS result and all of its fields are
// owned by Rust, independent of subsequent account lookups.
class Identity {
    std::unique_ptr<FllmIdentity,decltype(&fllm_identity_free)> m_value;
public:
    explicit Identity(const QString &name) : m_value(fllm_identity_lookup(rustText(name)),fllm_identity_free) {}
    explicit Identity(uint32_t uid) : m_value(fllm_identity_by_uid(uid),fllm_identity_free) {}
    explicit operator bool() const { return bool(m_value); }
    uint32_t uid() const { return fllm_identity_id(m_value.get(),false); }
    uint32_t gid() const { return fllm_identity_id(m_value.get(),true); }
    QString text(uint32_t field) const {
        const auto value=fllm_identity_field(m_value.get(),field);
        return QString::fromUtf8(reinterpret_cast<const char *>(value.data),qsizetype(value.len));
    }
};
}
