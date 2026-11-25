// Modified by FluffNet LLC, 2026-10-29.
/*
    SPDX-FileCopyrightText: 2025 Devin Lin <devin@kde.org>
    SPDX-FileCopyrightText: 2026 Kristen McWilliam <kristen@kde.org>

    SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
*/

#pragma once

#include "core.h"
#include <memory>
#include <QStandardPaths>

/**
 * Initializes the QT_VIRTUALKEYBOARD_LAYOUT_PATH environment variable to point to our own keyboard layouts
 * provided in this repository, unless the PLASMA_KEYBOARD_USE_QT_LAYOUTS environment variable is set to "1" or "true".
 *
 * This allows us to provide our own custom layouts and override Qt's built-in ones, while still giving users
 * the option to use the default Qt layouts if they prefer.
 *
 * Helper function used by both the main application and the KCM, to ensure they both use the same layouts path.
 */
inline void initLayoutsPath()
{
    const auto locations=QStandardPaths::standardLocations(QStandardPaths::GenericDataLocation);
    QList<FllmText> paths;for(const auto &path:locations)paths.append(rustText(path));
    std::unique_ptr<FllmKeyboardLayoutPath,decltype(&fllm_keyboard_layout_free)> selected(
        fllm_keyboard_layout_path(paths.constData(),size_t(paths.size()),qEnvironmentVariableIntValue("PLASMA_KEYBOARD_USE_QT_LAYOUTS")!=0,qEnvironmentVariableIntValue("FLLM_GREETER_KEYBOARD")==1),fllm_keyboard_layout_free);
    const auto path=qtText(fllm_keyboard_layout_text(selected.get()));
    if(!path.isEmpty())qputenv("QT_VIRTUALKEYBOARD_LAYOUT_PATH",path.toUtf8());
}
