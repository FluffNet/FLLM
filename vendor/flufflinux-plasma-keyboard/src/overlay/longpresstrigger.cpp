// Modified by FluffNet LLC, 2026-11-15.
/*
    SPDX-FileCopyrightText: 2026 Kristen McWilliam <kristen@kde.org>

    SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
*/

#include "longpresstrigger.h"

#include "diacriticsdataloader.h"
#include "logging.h"
#include "plasmakeyboardsettings.h"

#include <KLocalizedString>

extern "C" bool fllm_accent_hold_allowed(bool alt, bool otherModifiers, bool repeat);

using namespace Qt::StringLiterals;

LongPressTrigger::LongPressTrigger(QObject *parent)
    : OverlayTrigger(parent)
{
    m_diacriticsMap = DiacriticsDataLoader::loadMap(PlasmaKeyboardSettings::self()->enabledLocales());

    // Reload the diacritics map whenever the user changes the enabled locales
    // in the KCM, so the keyboard reflects the new locale ordering without
    // requiring a restart.
    connect(PlasmaKeyboardSettings::self(), &PlasmaKeyboardSettings::enabledLocalesChanged, this, &LongPressTrigger::reloadMap);

    fllm_hold_threshold(m_hold.get(),PlasmaKeyboardSettings::self()->diacriticsHoldThresholdMs());
    connect(PlasmaKeyboardSettings::self(), &PlasmaKeyboardSettings::diacriticsHoldThresholdMsChanged, this, [this]() {
        fllm_hold_threshold(m_hold.get(),PlasmaKeyboardSettings::self()->diacriticsHoldThresholdMs());
    });
}

QString LongPressTrigger::triggerId() const
{
    return QStringLiteral("diacritics");
}

QString LongPressTrigger::displayName() const
{
    return i18nc("@label Name of the diacritics overlay trigger", "Diacritics (Long Press)");
}

void LongPressTrigger::reloadMap()
{
    m_diacriticsMap = DiacriticsDataLoader::loadMap(PlasmaKeyboardSettings::self()->enabledLocales());
    qCDebug(PlasmaKeyboard) << "LongPressTrigger: Diacritics map reloaded for locales" << PlasmaKeyboardSettings::self()->enabledLocales();
}

// clang-format off
OverlayTriggerResult LongPressTrigger::processEvent(OverlayInputEvent eventType,
                                                          const QKeyEvent *keyEvent,
                                                          const QString &text,
                                                          OverlayController *controller)
// clang-format on
{
    Q_UNUSED(controller)

    static_assert(Qt::Key_Backspace==0x01000003 && Qt::Key_Delete==0x01000007);
    static_assert(uint32_t(OverlayInputEvent::KeyPress)==0 && uint32_t(OverlayInputEvent::TimerExpired)==4);
    static_assert(uint32_t(OverlayAction::OpenOverlay)==1 && uint32_t(OverlayAction::StartTimer)==5);
    const auto keyText=keyEvent?keyEvent->text():QString();
    const auto lookup=eventType==OverlayInputEvent::KeyPress?keyText:text;
    const auto mods=keyEvent?keyEvent->modifiers():Qt::KeyboardModifiers();
    const FllmHoldInput input{uint32_t(eventType),keyEvent?keyEvent->key():0,keyEvent!=nullptr,!keyText.isEmpty(),
        fllm_accent_hold_allowed(mods.testFlag(Qt::AltModifier),bool(mods&~(Qt::AltModifier|Qt::ShiftModifier)),keyEvent&&keyEvent->isAutoRepeat()),
        !lookup.isEmpty()&&fllm_diacritics_count(m_diacriticsMap.get(),lookup.at(0).toLower().unicode())!=0};
    const auto decision=fllm_hold_event(m_hold.get(),&input);
    OverlayTriggerResult result;
    result.action=OverlayAction(decision.action);
    result.consumeEvent=decision.consume;
    result.timerDurationMs=decision.duration;
    if(result.action==OverlayAction::StartTimer) {
        result.pendingText=keyText;
        result.pendingNativeScanCode=keyEvent->nativeScanCode();
    }
    return result;
}

void LongPressTrigger::reset()
{
    fllm_hold_transition(m_hold.get(), 2, false, false);
}

bool LongPressTrigger::isEnabled() const
{
    return PlasmaKeyboardSettings::self()->diacriticsPopupEnabled();
}

QStringList LongPressTrigger::candidates(const QString &baseText) const
{
    if (baseText.isEmpty()) {
        return {};
    }

    const QChar baseChar = baseText.at(0).toLower();
    QStringList result;
    for (size_t i=0;i<fllm_diacritics_count(m_diacriticsMap.get(),baseChar.unicode());++i)
        result.append(qtText(fllm_diacritics_at(m_diacriticsMap.get(),baseChar.unicode(),i)));

    // Preserve case
    if (baseText.at(0).isUpper()) {
        for (auto &s : result) {
            s = s.toUpper();
        }
    }

    return result;
}

#include "moc_longpresstrigger.cpp"
