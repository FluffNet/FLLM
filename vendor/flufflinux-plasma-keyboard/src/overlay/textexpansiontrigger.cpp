// Modified by FluffNet LLC, 2026-10-29.
/*
    SPDX-FileCopyrightText: 2026 Kristen McWilliam <kristen@kde.org>

    SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
*/

#include "textexpansiontrigger.h"


#include <KLocalizedString>

TextExpansionTrigger::TextExpansionTrigger(QObject *parent)
    : OverlayTrigger(parent)
{
    // TODO: Load expansions from settings
}

QString TextExpansionTrigger::triggerId() const
{
    return QStringLiteral("textexpansion");
}

QString TextExpansionTrigger::displayName() const
{
    return i18nc("@label Name of the text expansion overlay trigger", "Text Expansion");
}

// clang-format off
OverlayTriggerResult TextExpansionTrigger::processEvent(OverlayInputEvent eventType,
                                                              const QKeyEvent *keyEvent,
                                                              const QString &text,
                                                              OverlayController *controller)
// clang-format on
{
    Q_UNUSED(controller)

    const auto decision=fllm_text_trigger_event(m_state.get(),uint32_t(eventType),rustText(text),keyEvent!=nullptr,keyEvent?keyEvent->key():0,
        [](uint16_t character){return QChar(character).isSpace();});
    OverlayTriggerResult result;
    result.action=OverlayAction(decision.action);
    result.consumeEvent=decision.consume;
    result.deleteBeforeCursor=decision.deletion;
    result.commitText=qtText(decision.text);
    return result;
}

void TextExpansionTrigger::reset()
{
    fllm_text_trigger_reset(m_state.get());
}

bool TextExpansionTrigger::isEnabled() const
{
    // TODO: Add setting for text expansion
    // return PlasmaKeyboardSettings::self()->textExpansionEnabled();
    return false; // Disabled until expansion data is implemented
}

QStringList TextExpansionTrigger::candidates(const QString &baseText) const
{
    // Text expansion doesn't show candidates in a popup (it replaces directly)
    // But we could show matching expansions if we wanted preview
    Q_UNUSED(baseText)
    return {};
}

void TextExpansionTrigger::addExpansion(const QString &abbreviation,const QString &expansion) { fllm_text_trigger_expansion(m_state.get(),rustText(abbreviation),rustText(expansion),false); }
void TextExpansionTrigger::removeExpansion(const QString &abbreviation) { fllm_text_trigger_expansion(m_state.get(),rustText(abbreviation),{},true); }
void TextExpansionTrigger::setRequiresTriggerKey(bool value) { fllm_text_trigger_set(m_state.get(),2,value); }
bool TextExpansionTrigger::requiresTriggerKey() const { return fllm_text_trigger_get(m_state.get(),2); }
void TextExpansionTrigger::setTriggerKey(Qt::Key key) { fllm_text_trigger_set(m_state.get(),3,key); }
Qt::Key TextExpansionTrigger::triggerKey() const { return Qt::Key(fllm_text_trigger_get(m_state.get(),3)); }
#include "moc_textexpansiontrigger.cpp"
