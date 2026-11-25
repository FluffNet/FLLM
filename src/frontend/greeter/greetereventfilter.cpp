// Modified by FluffNet LLC, 2026-10-30.
/*
 *  SPDX-FileCopyrightText: 2026 Oliver Beard <olib141@outlook.com>
 *
 *  SPDX-License-Identifier: LGPL-2.0-or-later
 */

#include <KScreenDpms/Dpms>
#include <kscreendpms/dpms.h>

#include <QKeyEvent>
#include <QGuiApplication>
#include <QtWaylandClient/private/qwaylandwindow_p.h>
#include <QtWaylandClient/private/qwaylanddisplay_p.h>
#include <QtWaylandClient/private/qwaylandinputdevice_p.h>
#include <QtWaylandClient/private/qwayland-pointer-warp-v1.h>

#include "greetereventfilter.h"
#include "core.h"
#include "MemoryDiagnostics.h"

GreeterEventFilter::GreeterEventFilter(QObject *parent)
    : QObject(parent)
{
}

QQuickWindow *GreeterEventFilter::window() const
{
    return m_window;
}

void GreeterEventFilter::setWindow(QQuickWindow *window)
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

void GreeterEventFilter::centerPointer()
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

void GreeterEventFilter::turnOffScreens()
{
    fllm_memory_event(3, 0, -1, -1);
    auto dpms = new KScreen::Dpms(this);
    if (dpms->isSupported()) {
        connect(dpms, &KScreen::Dpms::hasPendingChangesChanged, this, [dpms](bool hasPendingChanges) {
            if (!hasPendingChanges) {
                dpms->deleteLater();
            }
        });
        dpms->switchMode(KScreen::Dpms::Off);
    } else {
        dpms->deleteLater();
    }
}

bool GreeterEventFilter::eventFilter(QObject *obj, QEvent *event)
{
    Q_UNUSED(obj)
    static_assert(QEvent::MouseButtonPress==2 && QEvent::MouseButtonRelease==3 && QEvent::MouseMove==5);
    static_assert(QEvent::KeyPress==6 && QEvent::Wheel==31 && QEvent::TouchBegin==194 && QEvent::TouchEnd==196);
    static_assert(Qt::Key_Escape==0x01000000);
    const auto action=fllm_greeter_event(event->type(),event->type()==QEvent::KeyPress?static_cast<QKeyEvent *>(event)->key():0);
    const QPointer<GreeterEventFilter> self(this);
    if(action&1)Q_EMIT interaction();
    if(!self)return true;
    if(action&2)Q_EMIT keyPressed();
    if(!self)return true;
    if(action&4) {
        turnOffScreens();
        if(self)Q_EMIT escapeKeyPressed();
    }
    return action&8;
}
