// Modified by FluffNet LLC, 2026-11-15.
/*
    SPDX-FileCopyrightText: 2026 Kristen McWilliam <kristen@kde.org>

    SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
*/

#include "overlaycontroller.h"

#include "inputplugin.h"
#include "logging.h"
#include "overlaytrigger.h"

OverlayController::OverlayController(InputPlugin *inputPlugin, QObject *parent)
    : QObject(parent)
    , m_inputPlugin(inputPlugin)
    , m_candidateModel(new CandidateModel(this))
{
    m_holdTimer.setSingleShot(true);
    connect(&m_holdTimer, &QTimer::timeout, this, &OverlayController::handleTimerExpired);

    m_overlayGraceTimer.setSingleShot(true);
    connect(&m_overlayGraceTimer, &QTimer::timeout, this, &OverlayController::handleOverlayGraceTimer);

    // The settle timer is a single-shot guard that absorbs extra surrounding_text
    // echoes from clients that send more than one event per commit_string.
    // 100 ms is well above any realistic Wayland roundtrip but well below the
    // long-press threshold, so genuine external cursor moves are not masked.
    static constexpr int SURROUNDING_TEXT_SETTLE_DELAY_MS = 100;
    m_surroundingTextSettleTimer.setSingleShot(true);
    m_surroundingTextSettleTimer.setInterval(SURROUNDING_TEXT_SETTLE_DELAY_MS);

    const char *locale = setlocale(LC_CTYPE, nullptr);
    m_compose.reset(fllm_compose_new(locale && locale[0] ? locale : "C"));
}

OverlayController::~OverlayController() = default;

void OverlayController::registerTrigger(OverlayTrigger *trigger)
{
    if (!trigger) {
        return;
    }
    trigger->setParent(this);
    m_triggers.append(trigger);
}

bool OverlayController::processKeyPress(QKeyEvent *event)
{
    if (!event) return false;
    QPointer<OverlayController> guard(this);
    if (m_inputPlugin && m_inputPlugin->contentPurpose() == InputPlugin::content_purpose_terminal) return false;
    if (fllm_overlay_suppress_repeat(m_state.get(), event->nativeScanCode(), event->isAutoRepeat())) return true;
    const auto decision = fllm_overlay_key(m_state.get(), event->key(), size_t(m_candidateModel->rowCount()));
    if (decision >= 16) { commitCandidate(int(decision - 16)); return true; }
    if (decision == 3) { Q_EMIT overlayNavigationKeyPressed(event->key()); return true; }
    if (decision == 1 || decision == 2) { cancelOverlay(); if (!guard || decision == 2) return true; }

    const auto compose = fllm_compose_feed(m_compose.get(), event->nativeVirtualKey());
    if (compose == 1 || compose == 2) {
        // Retire the old overlay without erasing the new compose sequence.
        if (m_holdTimer.isActive() || overlayVisible()) cancelOverlayImpl(false);
        if (!guard) return true;
        if (compose == 2 && m_inputPlugin) {
            size_t length = 0;
            const auto *text = fllm_compose_text(m_compose.get(), &length);
            if (length) {
                fllm_overlay_credit(m_state.get());
                m_surroundingTextSettleTimer.start();
                m_inputPlugin->commit(QString::fromUtf8(text, qsizetype(length)));
            }
        }
        return true;
    }
    for (auto *trigger : m_triggers) {
        if (!trigger->isEnabled()) continue;
        auto result = trigger->processEvent(OverlayInputEvent::KeyPress, event, event->text(), this);
        if (result.action != OverlayAction::None || result.consumeEvent) { executeAction(result, trigger); return result.consumeEvent; }
    }
    return false;
}

bool OverlayController::processKeyRelease(QKeyEvent *event)
{
    if (!event) return false;
    const auto flags = fllm_overlay_release(m_state.get(), event->nativeScanCode(), event->isAutoRepeat(), m_overlayGraceTimer.isActive());
    if (flags & 1) m_overlayGraceTimer.stop();
    if (flags & 8) m_holdTimer.stop();
    if (flags & 2) resetState();
    if (flags & 4) return true;
    if (flags & 2) return false;
    for (auto *trigger : m_triggers) {
        if (!trigger->isEnabled()) continue;
        auto result = trigger->processEvent(OverlayInputEvent::KeyRelease, event, event->text(), this);
        if (result.action != OverlayAction::None || result.consumeEvent) { executeAction(result, trigger); return result.consumeEvent; }
    }
    return false;
}

bool OverlayController::processPreeditChanged(const QString &preedit)
{
    for (auto *trigger : m_triggers) {
        if (!trigger->isEnabled()) {
            continue;
        }

        auto result = trigger->processEvent(OverlayInputEvent::PreeditChanged, nullptr, preedit, this);
        if (result.action != OverlayAction::None) {
            executeAction(result, trigger);
            return true;
        }
    }
    return false;
}

bool OverlayController::processTextCommitted(const QString &text)
{
    for (auto *trigger : m_triggers) {
        if (!trigger->isEnabled()) {
            continue;
        }

        auto result = trigger->processEvent(OverlayInputEvent::TextCommitted, nullptr, text, this);
        if (result.action != OverlayAction::None) {
            executeAction(result, trigger);
            return true;
        }
    }
    return false;
}

bool OverlayController::overlayVisible() const
{
    return fllm_overlay_visible(m_state.get());
}

QString OverlayController::activeTriggerId() const
{
    return qtText(fllm_overlay_text(m_state.get(), true));
}

QString OverlayController::pendingText() const
{
    return qtText(fllm_overlay_text(m_state.get(), false));
}

CandidateModel *OverlayController::candidateModel() const
{
    return m_candidateModel;
}

quint32 OverlayController::pendingNativeScanCode() const
{
    return fllm_overlay_scan(m_state.get());
}

InputPlugin *OverlayController::inputPlugin() const
{
    return m_inputPlugin;
}

void OverlayController::commitCandidate(int index)
{
    const QString text = m_candidateModel->insertTextAt(index);
    if (text.isEmpty()) {
        return;
    }
    commitText(text);
}

void OverlayController::commitText(const QString &text)
{
    if (text.isEmpty()) {
        return;
    }

    qCDebug(PlasmaKeyboard) << "Committing overlay selection";

    const auto bytes = fllm_overlay_replacement_bytes(m_state.get());
    if (bytes < 0) { cancelOverlay(); return; }
    if (m_inputPlugin) {
        // Wayland applies deletion with the following commit. Never leave a
        // standalone deletion queued for an unrelated later character.
        if (bytes) m_inputPlugin->deleteSurroundingText(-bytes, bytes);
        m_inputPlugin->commit(text);
    }
    fllm_overlay_discard(m_state.get(), false);
    resetState();
}

void OverlayController::cancelOverlay() { cancelOverlayImpl(true); }

void OverlayController::cancelOverlayImpl(bool resetCompose)
{
    // Retire original state before any observer runs. The already committed
    // base character stays in the client; cancellation never deletes it.
    fllm_overlay_discard(m_state.get(), true);
    for (auto *trigger : m_triggers) trigger->reset();
    resetState(resetCompose);
}

void OverlayController::handleSurroundingTextChanged()
{
    if (fllm_overlay_external_change(m_state.get(), m_surroundingTextSettleTimer.isActive(), m_holdTimer.isActive())) cancelOverlay();
}

void OverlayController::openOverlay(const QString &triggerId, const QString &baseText, const QStringList &candidates)
{
    if (candidates.isEmpty()) {
        // No candidates: the base character was already committed on key-press
        // and is present in the text field, so no further commit is needed.
        // Simply reset state and leave the text as-is.
        resetState();
        return;
    }

    fllm_overlay_open(m_state.get(), rustText(triggerId), rustText(baseText));

    const QPointer<OverlayController> guard(this);
    const auto revision = fllm_overlay_revision(m_state.get());
    const auto current = [guard, revision] {
        return guard && fllm_overlay_revision(guard->m_state.get()) == revision;
    };
    m_candidateModel->setTriggerId(triggerId);
    if (!current()) return;
    m_candidateModel->setCandidates(candidates);
    if (!current()) return;
    setOverlayVisible(true);
    if (!current()) return;
    Q_EMIT activeTriggerIdChanged();
    if (!current()) return;
    Q_EMIT pendingTextChanged();
    if (!current()) return;
    Q_EMIT overlayRequested(triggerId, baseText);

    // Alt-hold choices remain open until selected or dismissed. Never forward
    // a synthetic Alt-modified repeat to the application.
}

void OverlayController::handleTimerExpired()
{
    if (pendingText().isEmpty() || !m_pendingTrigger) {
        return;
    }

    auto result = m_pendingTrigger->processEvent(OverlayInputEvent::TimerExpired, nullptr, pendingText(), this);

    // If opening the overlay, the base character that was committed on key-press
    // is intentionally left in the text field. It will be replaced atomically
    // (delete + commit_string) when the user selects a candidate in commitText().
    // Do NOT call deleteSurroundingText here: delete_surrounding_text is deferred
    // by the compositor until the next commit_string, so a standalone delete
    // without a following commit would be consumed by a future unrelated commit
    // at a potentially different cursor position, corrupting the text.
    executeAction(result, m_pendingTrigger);
}

void OverlayController::executeAction(const OverlayTriggerResult &result, OverlayTrigger *trigger)
{
    switch (result.action) {
    case OverlayAction::OpenOverlay: {
        const auto candidates = trigger->candidates(pendingText());
        openOverlay(trigger->triggerId(), pendingText(), candidates);
        break;
    }
    case OverlayAction::CloseOverlay:
        cancelOverlay();
        break;
    case OverlayAction::CommitText:
        if (!result.commitText.isEmpty()) {
            commitText(result.commitText);
        } else if (!pendingText().isEmpty()) {
            commitText(pendingText());
        }
        break;
    case OverlayAction::ReplaceText:
        // For text expansion: delete chars before cursor, then commit.
        // Both operations are sent back-to-back; delete_surrounding_text is
        // deferred by the compositor until the following commit_string, so
        // they are applied atomically. No counter increment is needed —
        // resetState() is called immediately below before the compositor's
        // surrounding_text echo can arrive, so the echo is harmless.
        if (m_inputPlugin && result.deleteBeforeCursor > 0) {
            m_inputPlugin->deleteSurroundingText(-result.deleteBeforeCursor, result.deleteBeforeCursor);
        }
        if (!result.commitText.isEmpty() && m_inputPlugin) {
            m_inputPlugin->commit(result.commitText);
        }
        resetState();
        break;
    case OverlayAction::StartTimer:
        if (fllm_overlay_start(m_state.get(), rustText(result.pendingText), result.pendingNativeScanCode)) m_holdTimer.stop();
        m_pendingTrigger = trigger;
        if (result.timerDurationMs > 0) {
            // qCDebug(PlasmaKeyboard) << "Starting timer for" << pendingText() << "duration" << result.timerDurationMs << "ms";
            m_holdTimer.start(result.timerDurationMs);
        }

        // Commit the base character immediately without forwarding the Alt shortcut.
        //
        // The client will respond by inserting text and sending surrounding_text
        // back through the text-input protocol.
        //
        // Increment the echo counter and start the settle timer to prevent this
        // echo from being misidentified as an external cursor move (which would cancel the overlay).
        if (m_inputPlugin && !pendingText().isEmpty()) {
            // qCDebug(PlasmaKeyboard) << "Forwarding key press for" << pendingText();
            // The primary credit counter absorbs the first echo. The settle
            // timer absorbs any additional echoes from clients that send
            // multiple surrounding_text events per commit_string.
            fllm_overlay_credit(m_state.get());
            m_surroundingTextSettleTimer.start();
            // Commit text without forwarding Alt+A as an application shortcut.
            // The physical release is consumed by the pending-key handler.
            m_inputPlugin->commit(pendingText());
        }
        break;
    case OverlayAction::None:
        break;
    }
}

void OverlayController::handleOverlayGraceTimer()
{
    const auto scan = fllm_overlay_repeat(m_state.get());
    if (!scan) return;
    const QPointer<OverlayController> guard(this);
    setOverlayVisible(false);
    if (guard && m_inputPlugin) m_inputPlugin->key(InputPlugin::Pressed, scan);
}

void OverlayController::resetState(bool resetCompose)
{
    m_holdTimer.stop();
    m_overlayGraceTimer.stop();
    const auto changed = fllm_overlay_reset(m_state.get());
    m_pendingTrigger = nullptr;
    m_surroundingTextSettleTimer.stop();
    if (resetCompose) fllm_compose_reset(m_compose.get());
    const QPointer<OverlayController> guard(this);
    const auto revision = fllm_overlay_revision(m_state.get());
    const auto current = [guard, revision] {
        return guard && fllm_overlay_revision(guard->m_state.get()) == revision;
    };
    m_candidateModel->clear();
    if (!current()) return;
    if (changed & 1) Q_EMIT overlayVisibleChanged();
    if (!current()) return;
    if (changed & 2) Q_EMIT pendingTextChanged();
    if (!current()) return;
    if (changed & 4) Q_EMIT activeTriggerIdChanged();
}

void OverlayController::setOverlayVisible(bool visible)
{
    if (fllm_overlay_set_visible(m_state.get(), visible)) Q_EMIT overlayVisibleChanged();
}

#include "moc_overlaycontroller.cpp"
