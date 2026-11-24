// SPDX-FileCopyrightText: 2026 FluffNet LLC
// SPDX-License-Identifier: GPL-2.0-or-later
// Qt transport adapter. Rust owns policy parsing, NSS lookups and tally reads.
#include "UserLockout.h"
#include "core.h"
namespace FllmLockout {
qint64 remaining(const QByteArray &records, quint64 now, quint32 deny, quint32 interval, quint32 unlock)
{
    return fllm_faillock_remaining(reinterpret_cast<const unsigned char *>(records.constData()), size_t(records.size()), now, deny, interval, unlock);
}
qint64 readUser(const QString &username, const QString &pamDirectory, const QString &vendorPamDirectory)
{
    return fllm_lockout_read(rustText(username), rustText(pamDirectory), rustText(vendorPamDirectory));
}
}
