// Modified by FluffNet LLC, 2026-10-30.
/*
 *  SPDX-FileCopyrightText: 2026 Oliver Beard <olib141@outlook.com>
 *
 *  SPDX-License-Identifier: LGPL-2.0-or-later
 */

#pragma once
#include "WindowInput.h"
#include <QQuickItem>

namespace KScreen { class Dpms; }

class GreeterEventFilter : public WindowInput
{
    Q_OBJECT
    QML_ELEMENT

public:
    using WindowInput::WindowInput;

    Q_INVOKABLE void turnOffScreens();
    Q_INVOKABLE void ownDialogButtonVisuals(QQuickItem *content);
    Q_INVOKABLE QString memoryIncident() const;
    Q_INVOKABLE void dismissMemoryIncident(const QString &token);

Q_SIGNALS:
    void escapeKeyPressed();

protected:
    bool eventFilter(QObject *obj, QEvent *event) override;

private:
    KScreen::Dpms *m_dpms = nullptr;
};
