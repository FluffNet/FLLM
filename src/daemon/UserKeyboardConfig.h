// Modified by FluffNet LLC, 2026-10-30.
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QByteArray>
#include <QJsonObject>
#include <QJsonArray>
#include <QString>

namespace FllmKeyboard {
QJsonArray parseDisplaySetups(const QByteArray &contents);
QJsonObject parse(const QByteArray &contents);
QJsonObject readUser(const QString &username);
}
