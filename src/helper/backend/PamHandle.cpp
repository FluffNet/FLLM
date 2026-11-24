/*
 * PAM API Qt wrapper
 * SPDX-FileCopyrightText: 2013 Martin Bříza <mbriza@redhat.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 */
#include "PamHandle.h"
#include "PamBackend.h"
#include <QDebug>

namespace PLASMALOGIN {
static_assert(PAM_SYSTEM_ERR == 4 && PAM_NEW_AUTHTOK_REQD == 12 && PAM_CHANGE_EXPIRED_AUTHTOK == 0x20 && PAM_SILENT == 0x8000);
PamHandle::PamHandle(PamBackend *parent) : m_state(nullptr, &fllm_pam_free) {
    const pam_conv conv{&PamHandle::converse, parent};
    m_state.reset(fllm_pam_new(&conv));
}
PamHandle::~PamHandle() = default;
bool PamHandle::call(uint32_t op, int flags, const char *name) {
    const bool ok = fllm_pam_call(m_state.get(), op, flags);
    if (!ok) qWarning() << "[PAM]" << name << errorString();
    return ok;
}
bool PamHandle::authenticate(int flags) { return call(0, flags, "authenticate"); }
bool PamHandle::acctMgmt(int flags) { return call(1, flags, "acctMgmt"); }
bool PamHandle::chAuthTok(int flags) { return call(2, flags, "chAuthTok"); }
bool PamHandle::setCred(int flags) { return call(3, flags, "setCred"); }
bool PamHandle::openSession() { return call(4, 0, "openSession"); }
bool PamHandle::closeSession() { return call(5, 0, "closeSession"); }
bool PamHandle::end(int flags) { return call(6, flags, "end"); }
bool PamHandle::isOpen() const { return fllm_pam_open(m_state.get()); }
void PamHandle::setSilence(bool silent) { fllm_pam_silent(m_state.get(), silent); }
QString PamHandle::errorString() { return QString::fromLocal8Bit(fllm_pam_error(m_state.get())); }
bool PamHandle::start(const QString &service, const QString &user) {
    const auto s = service.toLocal8Bit(), u = user.toLocal8Bit();
    const bool ok = fllm_pam_start(m_state.get(), s.constData(), user.isEmpty() ? nullptr : u.constData());
    if (!ok) qWarning() << "[PAM] start:" << errorString();
    return ok;
}
bool PamHandle::setItem(int kind, const void *item) {
    const bool ok = fllm_pam_set_item(m_state.get(), kind, item);
    if (!ok) qWarning() << "[PAM] setItem:" << errorString();
    return ok;
}
const void *PamHandle::getItem(int kind) {
    const auto *item = fllm_pam_item(m_state.get(), kind);
    if (fllm_pam_result(m_state.get()) != PAM_SUCCESS) qWarning() << "[PAM] getItem:" << errorString();
    return item;
}
bool PamHandle::putEnv(const QProcessEnvironment &env) {
    for (const auto &s : env.toStringList()) {
        const auto value = s.toLocal8Bit();
        if (!fllm_pam_putenv(m_state.get(), value.constData())) {
            qWarning() << "[PAM] putEnv:" << errorString();
            return false;
        }
    }
    return true;
}
QProcessEnvironment PamHandle::getEnv() {
    QProcessEnvironment env;
    const auto count = fllm_pam_readenv(m_state.get());
    for (size_t i = 0; i < count; ++i) {
        const auto s = QString::fromLocal8Bit(fllm_pam_env(m_state.get(), i));
        const auto equal = s.indexOf(QLatin1Char('='));
        if (equal != -1) env.insert(s.left(equal), s.mid(equal + 1));
    }
    fllm_pam_clearenv(m_state.get());
    return env;
}
int PamHandle::converse(int n, const pam_message **msg, pam_response **resp, void *data) {
    return static_cast<PamBackend *>(data)->converse(n, msg, resp);
}
}
