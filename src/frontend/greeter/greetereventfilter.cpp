// Modified by FluffNet LLC, 2026-10-30.
/*
 *  SPDX-FileCopyrightText: 2026 Oliver Beard <olib141@outlook.com>
 *
 *  SPDX-License-Identifier: LGPL-2.0-or-later
 */

#include <KScreenDpms/Dpms>
#include <kscreendpms/dpms.h>

#include <QKeyEvent>
#include <QQuickItem>
#include <QGuiApplication>
#include <QtWaylandClient/private/qwaylandwindow_p.h>
#include <QtWaylandClient/private/qwaylanddisplay_p.h>
#include <QtWaylandClient/private/qwaylandinputdevice_p.h>
#include <QtWaylandClient/private/qwayland-pointer-warp-v1.h>

#include "greetereventfilter.h"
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

void GreeterEventFilter::ownDialogButtonVisuals(QQuickItem *content)
{
    if (!content) return;

    // Breeze's standard button can create its icon and label after completion.
    // They are children of this layout visually, but need a QObject owner too.
    const auto adopt = [content] {
        for (auto *item : content->childItems()) {
            if (!item->parent()) item->setParent(content);
        }
    };
    connect(content, &QQuickItem::childrenChanged, content, adopt);
    adopt();
}

QString GreeterEventFilter::memoryIncident() const
{
    unsigned char token[64];
    const auto size = fllm_pending_incident(token, sizeof(token));
    return QString::fromLatin1(reinterpret_cast<const char *>(token), size);
}

void GreeterEventFilter::dismissMemoryIncident(const QString &token)
{
    const auto bytes = token.toLatin1();
    fllm_dismiss_incident(reinterpret_cast<const unsigned char *>(bytes.constData()), bytes.size());
}

void GreeterEventFilter::turnOffScreens()
{
    fllm_memory_event(3, 0, -1, -1);
    if (!m_dpms) m_dpms = new KScreen::Dpms(this);
    if (m_dpms->isSupported()) m_dpms->switchMode(KScreen::Dpms::Off);
}

bool GreeterEventFilter::eventFilter(QObject *obj, QEvent *event)
{
    Q_UNUSED(obj)

    switch (event->type()) {
    case QEvent::MouseMove:
    case QEvent::MouseButtonPress:
    case QEvent::MouseButtonRelease:
    case QEvent::TouchBegin:
    case QEvent::TouchEnd:
    case QEvent::Wheel:
        Q_EMIT interaction();
        break;
    default:
        break;
    }

    if (event->type() == QEvent::KeyPress) {
        auto *keyEvent = static_cast<QKeyEvent *>(event);

        if (keyEvent->key() == Qt::Key_Escape) {
            turnOffScreens();
            Q_EMIT escapeKeyPressed();

            return true;
        } else {
            // Any other key -> wake greeter
            Q_EMIT keyPressed();
        }
    }

    return QObject::eventFilter(obj, event);
}
