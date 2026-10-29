// Modified by FluffNet LLC, 2026-10-27 through 2026-10-29; see MODIFICATIONS.txt in the FLLM source root.
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QByteArray>
#include <QJsonObject>
#include <QString>

namespace FllmKeyboard {
QJsonObject parse(const QByteArray &contents);
QJsonObject readUser(const QString &username);
}
