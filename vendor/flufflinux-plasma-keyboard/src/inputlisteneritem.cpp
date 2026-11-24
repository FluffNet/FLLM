// Modified by FluffNet LLC, 2026-10-29.
/*
    SPDX-FileCopyrightText: 2024 Aleix Pol i Gonzalez <aleixpol@kde.org>
    SPDX-FileCopyrightText: 2025 Devin Lin <devin@kde.org>
    SPDX-FileCopyrightText: 2026 Kristen McWilliam <kristen@kde.org>

    SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
*/

#include "inputlisteneritem.h"
#include "inputmethod_p.h"
#include "inputpolicy.h"
#include "logging.h"
#include "plasmakeyboardsettings.h"

#include "overlay/longpresstrigger.h"
#include "overlay/overlaycontroller.h"
#include "overlay/prefixquerytrigger.h"
#include "overlay/textexpansiontrigger.h"

#include <QLoggingCategory>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCall>
#include <QDBusVariant>
#include <QTextFormat>


#include <QtWaylandClient/private/qwaylandwindow_p.h>
#include <qpa/qwindowsysteminterface.h>

Q_GLOBAL_STATIC(InputMethod, s_im)

InputListenerItem::InputListenerItem()
    : m_input(&(*s_im))
    , m_overlayController(new OverlayController(&m_input, this))
{
    // Grab and listen to physical keyboard input
    m_input.setGrabbing(true);

    // Register overlay triggers
    m_overlayController->registerTrigger(new LongPressTrigger(m_overlayController));
    m_overlayController->registerTrigger(new PrefixQueryTrigger(m_overlayController));
    m_overlayController->registerTrigger(new TextExpansionTrigger(m_overlayController));

    connect(&m_input, &InputPlugin::contextChanged, this, [this] {
        const bool hasContext = m_input.hasContext();

        // Cancel any pending overlay state when the input context changes (focus loss or target swap)
        if (m_overlayController) {
            m_overlayController->cancelOverlay();
        }

        if (hasContext) {
            QGuiApplication::inputMethod()->update(Qt::ImQueryAll);
            QGuiApplication::inputMethod()->show();
        } else {
            QGuiApplication::inputMethod()->setVisible(false);
        }
    });
    connect(&m_input, &InputPlugin::surroundingTextChanged, this, [this] {
        // Notify the overlay controller first so it can cancel the overlay if an
        // external cursor movement is detected (e.g. user tapped elsewhere in the
        // text field while the diacritics overlay was open or the hold timer was
        // still running). The controller uses an internal counter to distinguish
        // its own commit_string echoes from external cursor moves.
        if (m_overlayController) {
            m_overlayController->handleSurroundingTextChanged();
        }

        if (m_input.hasContext()) {
            // Re-activate when text input activates, and there is context
            if (window() && !window()->isVisible()) {
                QGuiApplication::inputMethod()->setVisible(true);
            }

            // Update vkbd input method only if the virtual keyboard panel is shown
            if (window() && window()->isExposed()) {
                QGuiApplication::inputMethod()->update(Qt::ImSurroundingText);
            }
        }
    });
    connect(&m_input, &InputPlugin::deactivate, this, [this] {
        QGuiApplication::inputMethod()->setVisible(false);
        QGuiApplication::inputMethod()->reset();
    });
    connect(&m_input, &InputPlugin::resetRequested, this, [] {
        QGuiApplication::inputMethod()->reset();
    });
    connect(QGuiApplication::inputMethod(), &QInputMethod::visibleChanged, this, [this] {
        const bool visible = QGuiApplication::inputMethod()->isVisible();
        if (window()) window()->setVisible(visible);
        // An explicit hide leaves the text input focused. Tell KWin too, so a
        // later surrounding-text/focus update cannot briefly reopen the panel.
        // Context loss already deactivates it and must not affect a new context.
        if (!visible && m_input.hasContext() && qEnvironmentVariableIntValue("FLLM_GREETER_KEYBOARD") == 1) {
            auto message = QDBusMessage::createMethodCall(QStringLiteral("org.kde.KWin"),
                                                        QStringLiteral("/VirtualKeyboard"),
                                                        QStringLiteral("org.freedesktop.DBus.Properties"),
                                                        QStringLiteral("Set"));
            message << QStringLiteral("org.kde.kwin.VirtualKeyboard") << QStringLiteral("active")
                    << QVariant::fromValue(QDBusVariant(false));
            QDBusConnection::sessionBus().asyncCall(message);
        }
    });

    connect(&m_input, &InputPlugin::keyPressed, this, [this](QKeyEvent *keyEvent) {
        // qCDebug(PlasmaKeyboard) << "keyPressed. keycode:" << keyEvent->key() << "text:" << keyEvent->text() << "modifiers:" << keyEvent->modifiers();

        // Delegate to overlay controller for diacritics/emoji/text expansion
        if (m_overlayController && m_overlayController->processKeyPress(keyEvent)) {
            keyEvent->accept();
            return;
        }
        const bool arrow=keyEvent->key()==Qt::Key_Left || keyEvent->key()==Qt::Key_Right
            || keyEvent->key()==Qt::Key_Up || keyEvent->key()==Qt::Key_Down;
        if (fllm_input_navigation(arrow,keyEvent->key()==Qt::Key_Return,
                PlasmaKeyboardSettings::self()->keyboardNavigationEnabled(),m_keyboardNavigationActive,
                window() && window()->isExposed())) {
            keyEvent->accept();
            Q_EMIT keyNavigationPressed(keyEvent->key());
        }
    });
    connect(&m_input, &InputPlugin::keyReleased, this, [this](QKeyEvent *keyEvent) {
        // qCDebug(PlasmaKeyboard) << "keyReleased. keycode:" << keyEvent->key() << "text:" << keyEvent->text();

        // Let the overlay controller handle release events (e.g. diacritics, emoji)
        if (m_overlayController && m_overlayController->processKeyRelease(keyEvent)) {
            keyEvent->accept();
            return;
        }
        const bool arrow=keyEvent->key()==Qt::Key_Left || keyEvent->key()==Qt::Key_Right
            || keyEvent->key()==Qt::Key_Up || keyEvent->key()==Qt::Key_Down;
        if (fllm_input_navigation(arrow,keyEvent->key()==Qt::Key_Return,
                PlasmaKeyboardSettings::self()->keyboardNavigationEnabled(),m_keyboardNavigationActive,
                window() && window()->isExposed())) {
            keyEvent->accept();
            Q_EMIT keyNavigationReleased(keyEvent->key());
        }
    });

    // Don't hook into the &InputPlugin::receivedCommit signal and call setVisible(true)
    // -> it can cause a race condition as receivedCommit is emitted when the text field loses focus.
    //
    // If the virtual keyboard (vkbd) is manually closed and then the text field loses focus,
    // setVisible(true/false) calls in quick succession may reopen the vkbd in a broken state.
    //
    // Series of events:
    // - vkbd is manually closed (by user), but text field still focused -> setVisible(false)
    // - User unfocuses the text field
    // - receivedCommit() emitted -> setVisible(true)
    // - contextChanged() (m_input.hasContext() = false) -> setVisible(false)
    // - keyboard gets reopened by KWin because the input context gets from setVisible(true) finishes initializing!
    //
    // This happens because of a delay in InputPanelV1Window initialization, which confuses KWin
    // into creating a new input context even when no text field is focused.
    //
    // TODO: Investigate other places this might happen and how to fix it.

    QGuiApplication::inputMethod()->update(Qt::ImQueryAll);
}

OverlayController *InputListenerItem::overlayController() const
{
    return m_overlayController;
}

QVariant InputListenerItem::inputMethodQuery(Qt::InputMethodQuery query) const
{
    if (!m_input.hasContext()) {
        if (query == Qt::ImEnabled) {
            return false;
        }
        return {};
    }

    switch (query) {
    case Qt::ImEnabled:
        return true;
    case Qt::ImSurroundingText:
        return m_input.surroundingText();
    case Qt::ImHints:
        return QVariant::fromValue<int>(InputPolicy::hints(m_input.contentHint(),m_input.contentPurpose(),
            PlasmaKeyboardSettings::self()->autoCapitalizationEnabled()));
    case Qt::ImCurrentSelection:
    case Qt::ImAnchorPosition:
    case Qt::ImCursorPosition:
    case Qt::ImTextBeforeCursor:
    case Qt::ImTextAfterCursor: {
        const auto text=m_input.surroundingText().toUtf8();
        const uint32_t kind=query==Qt::ImCurrentSelection?0:query==Qt::ImTextAfterCursor?2:query==Qt::ImAnchorPosition?3:1;
        const auto range=fllm_input_byte_range(size_t(text.size()),m_input.cursorPos(),m_input.anchorPos(),kind);
        const auto result=QString::fromUtf8(text.mid(qsizetype(range.start),qsizetype(range.end-range.start)));
        if(query==Qt::ImAnchorPosition || query==Qt::ImCursorPosition)return result.length();
        return result;
    }
    case Qt::ImCursorRectangle:
    case Qt::ImFont:
    case Qt::ImMaximumTextLength:
    case Qt::ImPreferredLanguage:
    case Qt::ImPlatformData:
    case Qt::ImAbsolutePosition:
    case Qt::ImEnterKeyType:
    case Qt::ImAnchorRectangle:
    case Qt::ImInputItemClipRectangle:
    case Qt::ImReadOnly:
        // We don't do that
        break;
    default:
        qWarning() << "Unhandled query" << query;
        break;
    }
    return {};
}

void InputListenerItem::keyPressEvent(QKeyEvent *event)
{
    for (auto key : QXkbCommon::toKeysym(event)) {
        if (fllm_input_key_forward(event->key()==Qt::Key_Context1,event->text().isEmpty(),key==XKB_KEY_Return,false)==1)
            m_input.keysym(QDateTime::currentMSecsSinceEpoch(),key,InputPlugin::Pressed,0);
    }
}
void InputListenerItem::keyReleaseEvent(QKeyEvent *event)
{
    for (auto key : QXkbCommon::toKeysym(event)) {
        const auto action=fllm_input_key_forward(event->key()==Qt::Key_Context1,event->text().isEmpty(),key==XKB_KEY_Return,true);
        if(action==1)m_input.keysym(QDateTime::currentMSecsSinceEpoch(),key,InputPlugin::Released,0);
        else if(action==2)m_input.commit(event->text());
    }
}

void InputListenerItem::inputMethodEvent(QInputMethodEvent *event)
{
    // Don't forward events from Qt VKBD to KWin if the keyboard window isn't open
    // This avoids the possibility of Qt VKBD causing text changes from receiving
    // events (ex. cursor movement) done by its input engine (for features like text prediction).
    if (!window() || !window()->isExposed()) {
        return;
    }

    QString commit = event->commitString();
    QString preedit = event->preeditString();
    bool needsReplacement = event->replacementStart() != 0 || event->replacementLength() != 0;

    // Delete characters that are supposed to be replaced
    if (needsReplacement) {
        // The positions we send to need to be in bytes (to support UTF8)
        QString surroundingText = m_input.surroundingText();
        QByteArray surroundingUtf8 = surroundingText.toUtf8();
        const auto cursor=fllm_input_byte_range(size_t(surroundingUtf8.size()),m_input.cursorPos(),0,1);
        const auto boundedCursorBytes=qsizetype(cursor.end);
        const auto cursorChars=QString::fromUtf8(surroundingUtf8.first(boundedCursorBytes)).size();
        const auto range=fllm_input_character_range(size_t(surroundingText.size()),size_t(cursorChars),event->replacementStart(),event->replacementLength(),false);
        const auto startBytes=surroundingText.first(qsizetype(range.start)).toUtf8().size();
        const auto endBytes=surroundingText.first(qsizetype(range.end)).toUtf8().size();

        if (endBytes > startBytes) {
            m_input.deleteSurroundingText(startBytes - boundedCursorBytes, endBytes - startBytes);
        }
    }

    // Commit string if there is something to commit, or we did a replacement
    if (needsReplacement || !commit.isEmpty()) {
        m_input.commit(commit);
    }

    // Set attributes for style (ex. needed for CJK)
    for (const auto &x : event->attributes()) {
        if (x.type == QInputMethodEvent::TextFormat) {
            const auto range=fllm_input_character_range(size_t(preedit.size()),0,x.start,x.length,true);
            if(range.end<range.start)continue;
            const auto startBytes=preedit.first(qsizetype(range.start)).toUtf8().size();
            const auto endBytes=preedit.first(qsizetype(range.end)).toUtf8().size();
            m_input.setPreEditStyle(startBytes,endBytes-startBytes,x.value.value<QTextFormat>().type());
        }
    }

    // Send cursor position (must be before preedit string)
    int preEditCursorPos = preedit.toUtf8().size();
    for (const auto &attribute : event->attributes()) {
        if (attribute.type != QInputMethodEvent::Cursor) {
            continue;
        }

        // Set special attribute preedit cursor position (ex. needed for CJK)
        if (!attribute.value.isValid() || !attribute.value.toBool()) {
            preEditCursorPos = -1;
        } else {
            const auto range=fllm_input_character_range(size_t(preedit.size()),0,attribute.start,0,true);
            preEditCursorPos=preedit.first(qsizetype(range.start)).toUtf8().size();
        }
        break;
    }
    m_input.setPreEditCursor(preEditCursorPos);

    // Send currently being edited string
    m_input.setPreEditString(preedit);
}

#include "moc_inputlisteneritem.cpp"
