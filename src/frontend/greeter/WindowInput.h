// Modified by FluffNet LLC, 2026-10-30.
/*
 *  SPDX-FileCopyrightText: 2026 Oliver Beard <olib141@outlook.com>
 *
 *  SPDX-License-Identifier: LGPL-2.0-or-later
 */

#pragma once

#include <QPointer>
#include <QQuickWindow>
#include <QtQml/qqmlregistration.h>

// Qt/Wayland bridge shared by the login greeter and the in-session locker.
// Only report activity. Never forward typed characters or consume events.
class WindowInput : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QQuickWindow *window READ window WRITE setWindow NOTIFY windowChanged)

public:
    using QObject::QObject;
    QQuickWindow *window() const;
    void setWindow(QQuickWindow *window);
    Q_INVOKABLE void centerPointer();

Q_SIGNALS:
    void windowChanged();
    void interaction();
    void keyPressed();

protected:
    bool eventFilter(QObject *obj, QEvent *event) override;

private:
    QPointer<QQuickWindow> m_window;
};
