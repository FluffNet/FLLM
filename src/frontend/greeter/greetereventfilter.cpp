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

#include "greetereventfilter.h"
#include "MemoryDiagnostics.h"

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
    if (event->type() == QEvent::KeyPress && static_cast<QKeyEvent *>(event)->key() == Qt::Key_Escape) {
        turnOffScreens();
        Q_EMIT escapeKeyPressed();
        return true;
    }
    return WindowInput::eventFilter(obj, event);
}
