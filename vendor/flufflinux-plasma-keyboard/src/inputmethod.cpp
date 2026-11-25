// Modified by FluffNet LLC, 2026-10-29.
/*
    SPDX-FileCopyrightText: 2021 Aleix Pol Gonzalez <aleixpol@kde.org>

    SPDX-License-Identifier: LGPL-2.1-only OR LGPL-3.0-only OR LicenseRef-KDE-Accepted-LGPL
*/

#include "inputmethod_p.h"
#include "logging.h"

#include <QDateTime>
#include <QDebug>
#include <QGuiApplication>
#include <QInputMethod>
#include <QKeyEvent>
#include <QStandardPaths>

#include <fcntl.h>
#include <sys/mman.h>
#include <unistd.h>

InputMethod::InputMethod()
    : QWaylandClientExtensionTemplate<InputMethod>(1)
{
    // This extension is process-global. Release its active context while the
    // application and Wayland connection still exist, not at static teardown.
    connect(qApp, &QCoreApplication::aboutToQuit, this, [this] {
        setCurrentContext(nullptr);
    });
    connect(
        this,
        &InputMethod::activeChanged,
        this,
        [this]() {
            if (!isActive()) {
                qCDebug(PlasmaKeyboard) << "Connection to the Wayland compositor has been lost; exiting plasma-keyboard.";
                QCoreApplication::quit();
            }
        },
        Qt::QueuedConnection);
}

InputMethod::~InputMethod()
{
    if (m_activeContext) m_activeContext->retire();
}

void InputMethod::zwp_input_method_v1_activate(struct ::zwp_input_method_context_v1 *id)
{
    setCurrentContext(new InputMethodContext(id));
}

void InputMethod::zwp_input_method_v1_deactivate(struct ::zwp_input_method_context_v1 *context)
{
    if (!m_activeContext || m_activeContext->object() != context) return;
    setCurrentContext(nullptr);
}

void InputMethod::setCurrentContext(InputMethodContext *context)
{
    if (m_activeContext.get() == context) {
        return;
    }
    if (m_activeContext) m_activeContext->retire();
    m_activeContext.reset(context);
    const auto original = m_activeContext;
    QPointer<InputMethod> self(this);
    Q_EMIT activityChanged(bool(original));
    if (!self || m_activeContext != original) return;
    if (original)
        Q_EMIT activate();
    else
        Q_EMIT deactivate();
}

InputMethodContext::InputMethodContext(struct ::zwp_input_method_context_v1 *id)
    : QtWayland::zwp_input_method_context_v1(id)
{
}

InputMethodContext::~InputMethodContext()
{
    // Generated QtWayland destructors do not release protocol objects.
    if (isInitialized()) {
        destroy();
    }
}

void InputMethodContext::zwp_input_method_context_v1_reset()
{
    if (!active()) return;
    Q_EMIT reset();
}

void InputMethodContext::zwp_input_method_context_v1_commit_state(uint32_t serial)
{
    if (!active()) return;
    fllm_input_context_serial(m_state.get(), serial);
    Q_EMIT receivedCommit();
}

void InputMethodContext::zwp_input_method_context_v1_content_type(uint32_t hint, uint32_t purpose)
{
    if (!active()) return;
    fllm_input_context_content(m_state.get(), hint, purpose);
    Q_EMIT contentTypeChanged();
}

void InputMethodContext::zwp_input_method_context_v1_preferred_language(const QString &language)
{
    if (!active()) return;
    Q_EMIT preferredLanguageChanged(language);
}

void InputMethodContext::zwp_input_method_context_v1_surrounding_text(const QString &text, uint32_t cursor, uint32_t anchor)
{
    if (!active()) return;
    fllm_input_context_surrounding(m_state.get(), rustText(text), cursor, anchor);
    Q_EMIT surroundingTextChanged(text, cursor, anchor);
}

void InputMethodContext::zwp_input_method_context_v1_invoke_action(uint32_t /*button*/, uint32_t /*index*/)
{
}

std::shared_ptr<Keyboard> InputMethodContext::keyboard()
{
    if (!active()) return {};
    if (auto existing = m_keyboard.lock()) {
        return existing;
    }

    auto wlKeyboard = grab_keyboard();
    auto keyboard = std::make_shared<Keyboard>(wlKeyboard, this);
    m_keyboard = keyboard;
    return keyboard;
}

Keyboard::Keyboard(::wl_keyboard *keyboard, InputMethodContext *parent)
    : wl_keyboard(keyboard)
    , m_parent(parent)
{
}

Keyboard::~Keyboard()
{
    if (!isInitialized()) {
        return;
    }
    // Input-method v1 grabs normally have version 1, independently of wl_seat.
    // Older keyboards have no release request, but still need local teardown.
    if (::wl_keyboard_get_version(object()) >= WL_KEYBOARD_RELEASE_SINCE_VERSION) {
        release();
    } else {
        ::wl_keyboard_destroy(object());
    }
}

void Keyboard::keyboard_keymap(uint32_t format, int32_t fd, uint32_t size)
{
    // Rust takes ownership of the received descriptor on every path. Qt keeps
    // only the system key-symbol conversion bridge and no XKB allocation.
    if (fllm_physical_load(m_state.get(), format, fd, size))
        QXkbCommon::verifyHasLatinLayout(static_cast<xkb_keymap *>(fllm_physical_map(m_state.get())));

}

void Keyboard::keyboard_key(uint32_t serial, uint32_t time, uint32_t key, uint32_t state)
{
    if (!m_parent || !m_parent->active()) return;
    // Store the serial and time from the compositor so they can be used later
    // by InputPlugin::key() for synthetic key event forwarding.
    m_parent->recordKey(serial, time);

    xkb_keysym_t sym = 0;
    if (!fllm_physical_key(m_state.get(), key, &sym)) {
        m_parent->key(serial, time, key, state);
        return;
    }
    const auto code = key + 8; // checked by Rust before conversion
    auto *xkbState = static_cast<xkb_state *>(fllm_physical_state(m_state.get()));
    auto modifiers = QXkbCommon::modifiers(xkbState);
    int qtkey = QXkbCommon::keysymToQtKey(sym, modifiers, xkbState, code);
    QString text = QXkbCommon::lookupString(xkbState, code);

    // wl_keyboard::key_state: 0 = released, 1 = pressed, 2 = repeated (since v10).
    // Repeated is semantically a press with auto-repeat.
    const bool isRepeat = (state == 2);
    QEvent::Type type = (state == 0) ? QEvent::KeyRelease : QEvent::KeyPress;

    QKeyEvent keyEvent(type, qtkey, modifiers, key, sym, 0, text, isRepeat);
    keyEvent.setAccepted(false);
    QPointer<Keyboard> self(this);

    if (type == QEvent::KeyPress) {
        Q_EMIT keyPressed(&keyEvent);
    } else {
        Q_EMIT keyReleased(&keyEvent);
    }

    if (self && m_parent && m_parent->active() && !keyEvent.isAccepted()) {
        m_parent->key(serial, time, key, state);
    }
}

void Keyboard::keyboard_modifiers(uint32_t serial, uint32_t mods_depressed, uint32_t mods_latched, uint32_t mods_locked, uint32_t group)
{
    fllm_physical_modifiers(m_state.get(), mods_depressed, mods_latched, mods_locked, group);

    // currently not filterable
    if (m_parent && m_parent->active()) m_parent->modifiers(serial, mods_depressed, mods_latched, mods_locked, group);
}

#include "moc_inputmethod_p.cpp"
