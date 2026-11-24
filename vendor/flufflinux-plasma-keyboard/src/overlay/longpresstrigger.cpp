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

    m_holdThresholdMs = PlasmaKeyboardSettings::self()->diacriticsHoldThresholdMs();
    connect(PlasmaKeyboardSettings::self(), &PlasmaKeyboardSettings::diacriticsHoldThresholdMsChanged, this, [this]() {
        m_holdThresholdMs = PlasmaKeyboardSettings::self()->diacriticsHoldThresholdMs();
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

    OverlayTriggerResult result;

    switch (eventType) {
    case OverlayInputEvent::KeyPress: {
        if (!keyEvent || !shouldHandleKey(keyEvent)) {
            return result;
        }

        // Request timer start for long-press detection.
        // Consume the raw key event to prevent it from being forwarded via
        // wl_keyboard, which would trigger client-side auto-repeat. Instead,
        // the controller commits the base character immediately via
        // commit_string (no repeat) and retracts it if the overlay opens.
        fllm_hold_transition(m_hold.get(), 0, true, false);
        result.action = OverlayAction::StartTimer;
        result.consumeEvent = true;
        result.pendingText = keyEvent->text();
        result.pendingNativeScanCode = keyEvent->nativeScanCode();
        result.timerDurationMs = m_holdThresholdMs;

        // qCDebug(PlasmaKeyboard) << "LongPressTrigger: Requesting timer for" << text << "duration" << m_holdThresholdMs << "ms";
        break;
    }

    case OverlayInputEvent::TimerExpired: {
        if (fllm_hold_transition(m_hold.get(), 1, false, !candidates(text).isEmpty()) == 2) {
            result.action = OverlayAction::OpenOverlay;
        }
        break;
    }

    case OverlayInputEvent::KeyRelease:
    case OverlayInputEvent::PreeditChanged:
    case OverlayInputEvent::TextCommitted:
        // These are handled by the controller
        break;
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

bool LongPressTrigger::shouldHandleKey(const QKeyEvent *event) const
{
    if (!event) {
        return false;
    }

    // Never treat backspace/delete as diacritics candidates
    if (event->key() == Qt::Key_Backspace || event->key() == Qt::Key_Delete) {
        return false;
    }

    if (event->text().isEmpty()) {
        return false;
    }

    // Translate Qt modifiers for the Rust shortcut policy. AltGr is excluded.
    const Qt::KeyboardModifiers mods = event->modifiers();
    if (!fllm_accent_hold_allowed(mods.testFlag(Qt::AltModifier),
                                  bool(mods & ~(Qt::AltModifier | Qt::ShiftModifier)),
                                  event->isAutoRepeat())) {
        return false;
    }

    // Check if we have diacritics for this character
    const QChar baseChar = event->text().at(0).toLower();
    return fllm_diacritics_count(m_diacriticsMap.get(),baseChar.unicode()) != 0;
}

#include "moc_longpresstrigger.cpp"
