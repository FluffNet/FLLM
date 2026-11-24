// Modified by FluffNet LLC, 2026-10-29.
/*
    SPDX-FileCopyrightText: 2026 Kristen McWilliam <kristen@kde.org>

    SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
*/

#include "prefixquerytrigger.h"


#include <KLocalizedString>

PrefixQueryTrigger::PrefixQueryTrigger(QObject *parent)
    : OverlayTrigger(parent)
{
}

QString PrefixQueryTrigger::triggerId() const
{
    return QStringLiteral("emoji");
}

QString PrefixQueryTrigger::displayName() const
{
    return i18nc("@label Name of the emoji overlay trigger", "Emoji (Prefix Search)");
}

// clang-format off
OverlayTriggerResult PrefixQueryTrigger::processEvent(OverlayInputEvent eventType,
                                                            const QKeyEvent *keyEvent,
                                                            const QString &text,
                                                            OverlayController *controller)
// clang-format on
{
    Q_UNUSED(keyEvent)
    Q_UNUSED(controller)

    const auto decision=fllm_text_trigger_event(m_state.get(),uint32_t(eventType),rustText(text),keyEvent!=nullptr,keyEvent?keyEvent->key():0,
        [](uint16_t character){return QChar(character).isSpace();});
    OverlayTriggerResult result;
    result.action=OverlayAction(decision.action);
    result.consumeEvent=decision.consume;
    result.deleteBeforeCursor=decision.deletion;
    result.query=qtText(decision.text);
    return result;
}

void PrefixQueryTrigger::reset()
{
    fllm_text_trigger_reset(m_state.get());
}

bool PrefixQueryTrigger::isEnabled() const
{
    // TODO: Add setting for emoji popup
    // return PlasmaKeyboardSettings::self()->emojiPopupEnabled();
    return false; // Disabled until emoji data is implemented
}

QStringList PrefixQueryTrigger::candidates(const QString &baseText) const
{
    Q_UNUSED(baseText)
    // TODO: Implement emoji search
    // This will query an emoji database filtered by m_currentQuery
    return {};
}

void PrefixQueryTrigger::setPrefix(QChar prefix) { fllm_text_trigger_set(m_state.get(),0,prefix.unicode()); }
QChar PrefixQueryTrigger::prefix() const { return QChar(ushort(fllm_text_trigger_get(m_state.get(),0))); }
void PrefixQueryTrigger::setMinQueryLength(int length) { fllm_text_trigger_set(m_state.get(),1,length); }
int PrefixQueryTrigger::minQueryLength() const { return fllm_text_trigger_get(m_state.get(),1); }
#include "moc_prefixquerytrigger.cpp"
