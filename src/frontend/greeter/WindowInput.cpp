// Modified by FluffNet LLC, 2026-10-30.
/*
 *  SPDX-FileCopyrightText: 2026 Oliver Beard <olib141@outlook.com>
 *
 *  SPDX-License-Identifier: LGPL-2.0-or-later
 */

#include "WindowInput.h"
#include <QKeyEvent>
#include <QGuiApplication>
#include <QtWaylandClient/private/qwaylandwindow_p.h>
#include <QtWaylandClient/private/qwaylanddisplay_p.h>
#include <QtWaylandClient/private/qwaylandinputdevice_p.h>
#include <QtWaylandClient/private/qwayland-pointer-warp-v1.h>

QQuickWindow *WindowInput::window() const
{
    return m_window;
}

void WindowInput::setWindow(QQuickWindow *window)
{
    if (m_window == window) {
        return;
    }

    if (m_window) {
        m_window->removeEventFilter(this);
    }

    m_window = window;

    if (m_window) {
        m_window->installEventFilter(this);
    }

    Q_EMIT windowChanged();
}

void WindowInput::centerPointer()
{
    if (!m_window || !m_window->isVisible() || !QGuiApplication::platformName().startsWith(QLatin1String("wayland"))) return;
    auto *window = static_cast<QtWaylandClient::QWaylandWindow *>(m_window->handle());
    if (!window || !window->wlSurface()) return;
    auto *warp = window->display()->pointerWarp();
    if (!warp) return;
    // The enter serial is valid across surfaces belonging to this client.
    // Qt's QCursor::setPos only warps within the pointer-focused surface.
    for (auto *seat : window->display()->inputDevices()) {
        auto *pointer = seat->pointer();
        if (!pointer || !pointer->focusSurface()) continue;
        warp->warp_pointer(window->wlSurface(), pointer->object(),
                           wl_fixed_from_int(m_window->width() / 2),
                           wl_fixed_from_int(m_window->height() / 2), pointer->mEnterSerial);
    }
}

bool WindowInput::eventFilter(QObject *obj, QEvent *event)
{
    switch (event->type()) {
    case QEvent::MouseMove:
    case QEvent::MouseButtonPress:
    case QEvent::MouseButtonRelease:
    case QEvent::TouchBegin:
    case QEvent::TouchEnd:
    case QEvent::Wheel:
        Q_EMIT interaction();
        break;
    case QEvent::KeyPress:
        if (static_cast<QKeyEvent *>(event)->key() != Qt::Key_Escape)
            Q_EMIT keyPressed();
        break;
    default:
        break;
    }
    return QObject::eventFilter(obj, event);
}
