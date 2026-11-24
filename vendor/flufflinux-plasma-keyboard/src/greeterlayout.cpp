// Modified by FluffNet LLC, 2026-10-30.
// SPDX-License-Identifier: GPL-2.0-or-later
#include "greeterlayout.h"
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCall>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include "core.h"
#include <memory>
#include <QStandardPaths>
#include <QCoreApplication>
#include <QEvent>

GreeterLayout::GreeterLayout(bool enabled, QObject *parent) : QObject(parent), m_state(fllm_greeter_state_new(enabled), fllm_greeter_state_free)
{
    const QString dictionary = QStandardPaths::locate(QStandardPaths::GenericDataLocation, "plasma/emoji/en.dict");
    const std::unique_ptr<FllmEmoji, decltype(&fllm_emoji_free)> emoji(fllm_emoji_load(rustText(dictionary)), fllm_emoji_free);
    for (size_t i = 0; i < fllm_emoji_count(emoji.get()); ++i) m_emojiGroups.append(qtText(fllm_emoji_group(emoji.get(), i)));
    if (!enabled) return;
    QCoreApplication::instance()->installEventFilter(this);
    auto bus = QDBusConnection::sessionBus();
    bus.registerObject(QStringLiteral("/Keyboard"), this, QDBusConnection::ExportAllSlots | QDBusConnection::ExportAllSignals);
    bus.registerService(QStringLiteral("org.flufflinux.PlasmaKeyboard"));
}
bool GreeterLayout::eventFilter(QObject *watched, QEvent *event)
{
    uint32_t kind = 0;
    switch (event->type()) {
    case QEvent::MouseButtonPress: case QEvent::MouseButtonRelease:
    case QEvent::TouchBegin: case QEvent::TouchEnd: case QEvent::Wheel: case QEvent::KeyPress:
        kind = 1; break;
    case QEvent::MouseMove: case QEvent::HoverMove: case QEvent::TouchUpdate:
        kind = 2; break;
    default: break;
    }
    if (fllm_greeter_activity(m_state.get(), kind)) Q_EMIT userActivity();
    return QObject::eventFilter(watched, event);
}
GreeterLayout::~GreeterLayout() = default;
bool GreeterLayout::notifyPanel(uint32_t changes)
{
    if (changes & 2) Q_EMIT panelRequestedChanged();
    if (changes & 8) Q_EMIT displayChanged();
    if (changes & 4) Q_EMIT panelVisibleChanged(fllm_greeter_value(m_state.get(), 6));
    return changes & 1;
}
void GreeterLayout::setPanelVisible(bool visible) { notifyPanel(fllm_greeter_visible(m_state.get(), visible)); }
bool GreeterLayout::SetPanelRequested(bool requested) { return notifyPanel(fllm_greeter_request_panel(m_state.get(), requested)); }
bool GreeterLayout::SetDisplay(const QString &name) { return notifyPanel(fllm_greeter_display(m_state.get(), rustText(name))); }
bool GreeterLayout::SetProfile(uint serial, const QString &json, uint active, bool ready)
{
    // QJsonDocument is the system JSON bridge; Rust owns validation, serial
    // continuity, original keymap replacement and compose retirement.
    if (json.size() > 16384) return false;
    const auto profile = QJsonDocument::fromJson(json.toUtf8()).object();
    const auto sender = calledFromDBus() ? message().service() : QString();
    const auto layout = profile["LayoutList"].toString(), variant = profile["VariantList"].toString();
    const auto model = profile["Model"].toString(), options = profile["Options"].toString();
    QStringList names, languages;
    for (const auto &name : profile["Names"].toArray()) names.append(name.toString());
    for (const auto &language : profile["Languages"].toArray()) languages.append(language.toString());
    QList<FllmText> spans;
    for (const auto &name : std::as_const(names)) spans.append(rustText(name));
    const FllmGreeterProfile input{rustText(sender), rustText(json), rustText(layout), rustText(variant), rustText(model), rustText(options),
                                 spans.constData(), size_t(spans.size()), serial, active, ready, calledFromDBus()};
    const auto result = fllm_greeter_profile(m_state.get(), &input);
    if (result & 4) Q_EMIT languageRequested(languages);
    if (result & 2) Q_EMIT changed();
    return result & 1;
}
QStringList GreeterLayout::names() const {
    QStringList names;
    for (uint i = 0; i < fllm_greeter_value(m_state.get(), 2); ++i) names.append(qtText(fllm_greeter_text(m_state.get(), 3, i)));
    return names;
}
int GreeterLayout::keycode(const QString &name) const { return fllm_greeter_code(m_state.get(), rustText(name)); }
QString GreeterLayout::label(const QString &name, bool shift) { return qtText(fllm_greeter_label(m_state.get(), rustText(name), shift)); }
QString GreeterLayout::typeKey(int key, bool shift) { return qtText(fllm_greeter_type(m_state.get(), key, shift)); }
bool GreeterLayout::cancelCompose() { return fllm_greeter_cancel(m_state.get()); }

void GreeterLayout::switchLayout(uint index)
{
    if (!fllm_greeter_can_switch(m_state.get(), index)) return;
    auto call = QDBusMessage::createMethodCall("org.kde.keyboard", "/Layouts", "org.kde.KeyboardLayouts", "setLayout");
    call << index;
    QDBusConnection::sessionBus().asyncCall(call);
}
