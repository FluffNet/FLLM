// SPDX-FileCopyrightText: 2026 FluffNet LLC
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "core.h"
#include <QProcessEnvironment>
#include <memory>
namespace PLASMALOGIN {
// Framework string/container conversion only. Rust owns the environment and
// chooses PAM items and canonical post-PAM identity overrides.
class SessionEnvironment {
    std::unique_ptr<FllmSessionEnvironment, decltype(&fllm_session_env_free)> m_value{fllm_session_env_new(), fllm_session_env_free};
public:
    FllmSessionEnvironment *state() const { return m_value.get(); }
    explicit SessionEnvironment(const QProcessEnvironment &value) { merge(value); }
    void merge(const QProcessEnvironment &value) {
        const auto keys = value.keys();
        QList<QString> values;
        for (const auto &key : keys) values.append(value.value(key));
        QList<FllmEnvironmentEntry> rows;
        for (qsizetype i = 0; i < keys.size(); ++i) rows.append({rustText(keys[i]), rustText(values[i])});
        fllm_session_env_merge(m_value.get(), rows.constData(), size_t(rows.size()));
    }
    QProcessEnvironment toQt() const {
        QProcessEnvironment result;
        for (size_t i = 0; i < fllm_session_env_count(m_value.get()); ++i)
            result.insert(qtText(fllm_session_env_at(m_value.get(), i, false)), qtText(fllm_session_env_at(m_value.get(), i, true)));
        return result;
    }
    QString item(uint32_t field) {
        const auto text = fllm_session_env_item(m_value.get(), field);
        return text.len ? qtText(text) : QString();
    }
    void finish(const QString &user) { fllm_session_env_finish(m_value.get(), rustText(user)); }
};
}
