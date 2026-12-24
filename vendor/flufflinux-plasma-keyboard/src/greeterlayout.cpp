// Modified by FluffNet LLC, 2026-10-30.
// SPDX-License-Identifier: GPL-2.0-or-later
#include "greeterlayout.h"
#include <KConfig>
#include <KConfigGroup>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCall>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QFile>
#include <QDataStream>
#include <QStandardPaths>
#include <QCoreApplication>
#include <QEvent>
#include <QRegularExpression>
#include <xkbcommon/xkbcommon-keysyms.h>

GreeterLayout::GreeterLayout(bool loginSession, QObject *parent) : QObject(parent), m_loginSession(loginSession)
{
    // Reuse Plasma Desktop's installed emoji dictionary (qCompress + a
    // little-endian stream of UTF-8 entries, category and keyword arrays).
    QFile dictionary(QStandardPaths::locate(QStandardPaths::GenericDataLocation, "plasma/emoji/en.dict"));
    if (dictionary.open(QIODevice::ReadOnly) && dictionary.size() <= 4 * 1024 * 1024) {
        const auto compressed = dictionary.readAll();
        QDataStream header(compressed);
        quint32 size = 0;
        header >> size;
        if (size > 0 && size <= 8 * 1024 * 1024) {
            const auto bytes = qUncompress(compressed);
            QDataStream stream(bytes);
            stream.setByteOrder(QDataStream::LittleEndian);
            quint32 count = 0;
            stream >> count;
            QStringList groups(9);
            const QMap<quint32, int> indices{{1,0},{2,1},{4,2},{5,3},{7,4},{6,5},{8,6},{9,7},{10,8}};
            if (count <= 10000) {
                for (quint32 i = 0; i < count && stream.status() == QDataStream::Ok; ++i) {
                    QByteArray emoji, description;
                    quint32 category;
                    QList<QByteArray> keywords;
                    stream >> emoji >> description >> category >> keywords;
                    if (indices.contains(category) && !emoji.isEmpty()) {
                        auto &group = groups[indices[category]];
                        if (!group.isEmpty()) group += QLatin1Char(' ');
                        group += QString::fromUtf8(emoji);
                    }
                }
                if (stream.status() == QDataStream::Ok && stream.atEnd()) m_emojiGroups = groups;
            }
        }
    }
    m_context = xkb_context_new(xkb_context_flags(XKB_CONTEXT_NO_DEFAULT_INCLUDES | XKB_CONTEXT_NO_ENVIRONMENT_NAMES));
    if (!m_context) return;
    xkb_context_include_path_append(m_context, "/usr/share/X11/xkb");
    m_table = xkb_compose_table_new_from_locale(m_context, "C.UTF-8", XKB_COMPOSE_COMPILE_NO_FLAGS);
    if (m_table) m_compose = xkb_compose_state_new(m_table, XKB_COMPOSE_STATE_NO_FLAGS);
    auto bus = QDBusConnection::sessionBus();
    if (!loginSession) {
        // KWin keeps the input method alive outside the lock screen. Only
        // observe it while locked, and never broadcast key timing to the bus.
        connect(this, &GreeterLayout::lockedChanged, this, [this] {
            if (m_locked) QCoreApplication::instance()->installEventFilter(this);
            else QCoreApplication::instance()->removeEventFilter(this);
        });
        if (bus.registerService(QStringLiteral("org.flufflinux.LockKeyboard"))) {
            connect(this, &GreeterLayout::userActivity, this, [bus] {
                bus.send(QDBusMessage::createTargetedSignal(QStringLiteral("org.flufflinux.LockScreen"),
                    QStringLiteral("/LockKeyboard"), QStringLiteral("org.flufflinux.LockKeyboard1"),
                    QStringLiteral("UserActivity")));
            });
        }
        return;
    }
    // Only the standalone login greeter accepts profile and panel requests over D-Bus.
    QCoreApplication::instance()->installEventFilter(this);
    bus.registerObject(QStringLiteral("/Keyboard"), this, QDBusConnection::ExportAllSlots | QDBusConnection::ExportAllSignals);
    bus.registerService(QStringLiteral("org.flufflinux.PlasmaKeyboard"));
}

QJsonObject GreeterLayout::layoutConfig() const
{
    const KConfig config(QStringLiteral("kxkbrc"), KConfig::NoGlobals);
    const KConfigGroup layout(&config, "Layout");
    return {{"LayoutList", layout.readEntry("LayoutList", QString())},
            {"VariantList", layout.readEntry("VariantList", QString())},
            {"Model", layout.readEntry("Model", QString())},
            {"Options", layout.readEntry("Options", QString())}};
}

bool GreeterLayout::eventFilter(QObject *watched, QEvent *event)
{
    if (m_loginSession ? m_panelRequested : (m_locked && m_panelVisible)) {
        switch (event->type()) {
        case QEvent::MouseButtonPress:
        case QEvent::MouseButtonRelease:
        case QEvent::TouchBegin:
        case QEvent::TouchEnd:
        case QEvent::Wheel:
        case QEvent::KeyPress:
            m_activityTimer.start();
            Q_EMIT userActivity();
            break;
        case QEvent::MouseMove:
        case QEvent::HoverMove:
        case QEvent::TouchUpdate:
            // Coalesce motion only. Every tap/key press resets the idle timer.
            if (!m_activityTimer.isValid() || m_activityTimer.elapsed() >= 150) {
                m_activityTimer.start();
                Q_EMIT userActivity();
            }
            break;
        default:
            break;
        }
    }
    return QObject::eventFilter(watched, event);
}

GreeterLayout::~GreeterLayout()
{
    xkb_compose_state_unref(m_compose);
    xkb_compose_table_unref(m_table);
    xkb_state_unref(m_state);
    xkb_keymap_unref(m_keymap);
    xkb_context_unref(m_context);
}
void GreeterLayout::setPanelVisible(bool visible)
{
    if (m_panelVisible == visible) return;
    m_panelVisible = visible;
    if (!visible && m_panelRequested) {
        m_panelRequested = false;
        Q_EMIT panelRequestedChanged();
    }
    Q_EMIT panelVisibleChanged(m_panelVisible && m_panelRequested);
}

bool GreeterLayout::SetPanelRequested(bool requested)
{
    if (!m_loginSession) return false;
    if (m_panelRequested != requested) {
        m_panelRequested = requested;
        Q_EMIT panelRequestedChanged();
    }
    Q_EMIT panelVisibleChanged(m_panelVisible && m_panelRequested);
    return true;
}

bool GreeterLayout::SetDisplay(const QString &name)
{
    if (!m_loginSession || name.size() > 128 || name.contains(QChar::Null)) return false;
    if (m_displayName != name) {
        m_displayName = name;
        Q_EMIT displayChanged();
    }
    Q_EMIT panelVisibleChanged(m_panelVisible && m_panelRequested);
    return true;
}

bool GreeterLayout::SetProfile(uint serial, const QString &json, uint active, bool ready)
{
    if (calledFromDBus() && message().service() != m_sender) {
        m_sender = message().service();
        m_serial = 0;
    }
    const bool resetCompose = !ready || !m_ready || json != m_profile || active != m_active;
    if (!enabled() || !m_context || serial < m_serial || json.size() > 16384) return false;
    m_serial = serial;
    m_ready = false;
    if (!ready) { if (m_compose) xkb_compose_state_reset(m_compose); ++m_revision; Q_EMIT changed(); return true; }
    if (json != m_profile) {
        const auto profile = QJsonDocument::fromJson(json.toUtf8()).object();
        const QRegularExpression token(QStringLiteral("^[a-zA-Z0-9_:+,.-]*$"));
        for (const auto &key : {"LayoutList", "VariantList", "Model", "Options"}) {
            const auto value = profile[QString::fromLatin1(key)].toString();
            if (value.size() > 1024 || !token.match(value).hasMatch() || value.contains(QStringLiteral(".."))) { Q_EMIT changed(); return false; }
        }
        const auto layouts = profile[QStringLiteral("LayoutList")].toString().toLatin1();
        const auto variants = profile[QStringLiteral("VariantList")].toString().toLatin1();
        const auto model = profile[QStringLiteral("Model")].toString().toLatin1();
        const auto options = profile[QStringLiteral("Options")].toString().toLatin1();
        if (layouts.isEmpty()) { Q_EMIT changed(); return false; }
        xkb_rule_names names{"evdev", model.constData(), layouts.constData(), variants.constData(), options.constData()};
        auto keymap = xkb_keymap_new_from_names(m_context, &names, XKB_KEYMAP_COMPILE_NO_FLAGS);
        if (!keymap || active >= xkb_keymap_num_layouts(keymap)) { xkb_keymap_unref(keymap); Q_EMIT changed(); return false; }
        auto state = xkb_state_new(keymap);
        if (!state) { xkb_keymap_unref(keymap); Q_EMIT changed(); return false; }
        xkb_state_unref(m_state);
        xkb_keymap_unref(m_keymap);
        m_state = state;
        m_keymap = keymap;
        m_profile = json;
        m_layoutIds = profile["LayoutList"].toString().split(',');
        QStringList languages;
        for (const auto &language : profile["Languages"].toArray()) languages.append(language.toString());
        if (m_loginSession) Q_EMIT languageRequested(languages);
        m_names.clear();
        for (const auto &name : profile[QStringLiteral("Names")].toArray()) m_names.append(name.toString());
    }
    if (!m_state || active >= xkb_keymap_num_layouts(m_keymap)) { Q_EMIT changed(); return false; }
    m_active = active;
    if (m_compose && resetCompose) xkb_compose_state_reset(m_compose);
    m_ready = true;
    ++m_revision;
    Q_EMIT changed();
    return true;
}
void GreeterLayout::modifiers(bool shift)
{
    const auto index = xkb_keymap_mod_get_index(m_keymap, XKB_MOD_NAME_SHIFT);
    const xkb_mod_mask_t mask = shift && index != XKB_MOD_INVALID ? xkb_mod_mask_t(1) << index : 0;
    xkb_state_update_mask(m_state, mask, 0, 0, 0, 0, m_active);
}
int GreeterLayout::keycode(const QString &name) const
{
    if (!m_keymap) return 0;
    const auto code = xkb_keymap_key_by_name(m_keymap, name.toLatin1().constData());
    return code == XKB_KEYCODE_INVALID ? 0 : int(code) + 0x02000000;
}
QString GreeterLayout::label(const QString &name, bool shift)
{
    if (!m_ready) return QString();
    modifiers(shift);
    const auto code = xkb_keymap_key_by_name(m_keymap, name.toLatin1().constData());
    char buffer[128]{};
    if (xkb_state_key_get_utf8(m_state, code, buffer, sizeof(buffer)) > 0) return QString::fromUtf8(buffer);
    const auto symbol = xkb_state_key_get_one_sym(m_state, code);
    switch (symbol) {
    case XKB_KEY_dead_acute: return QString::fromUtf8("´");
    case XKB_KEY_dead_grave: return QStringLiteral("`");
    case XKB_KEY_dead_circumflex: return QStringLiteral("^");
    case XKB_KEY_dead_diaeresis: return QString::fromUtf8("¨");
    case XKB_KEY_dead_tilde: return QStringLiteral("~");
    default: return QString();
    }
}
QString GreeterLayout::typeKey(int key, bool shift)
{
    if (!m_ready || key < 0x02000000 || key > 0x020001ff) return QString();
    const auto code = uint(key - 0x02000000);
    modifiers(shift);
    char buffer[256]{};
    if (m_compose) {
        xkb_compose_state_feed(m_compose, xkb_state_key_get_one_sym(m_state, code));
        switch (xkb_compose_state_get_status(m_compose)) {
        case XKB_COMPOSE_COMPOSING: return QString();
        case XKB_COMPOSE_COMPOSED:
            xkb_compose_state_get_utf8(m_compose, buffer, sizeof(buffer));
            xkb_compose_state_reset(m_compose);
            return QString::fromUtf8(buffer);
        case XKB_COMPOSE_CANCELLED: xkb_compose_state_reset(m_compose); return QString();
        case XKB_COMPOSE_NOTHING: break;
        }
    }
    xkb_state_key_get_utf8(m_state, code, buffer, sizeof(buffer));
    return QString::fromUtf8(buffer);
}
bool GreeterLayout::cancelCompose()
{
    if (!m_compose || xkb_compose_state_get_status(m_compose) == XKB_COMPOSE_NOTHING) return false;
    xkb_compose_state_reset(m_compose);
    return true;
}

void GreeterLayout::switchLayout(uint index)
{
    if (!m_ready || index >= uint(m_names.size())) return;
    auto call = QDBusMessage::createMethodCall("org.kde.keyboard", "/Layouts", "org.kde.KeyboardLayouts", "setLayout");
    call << index;
    QDBusConnection::sessionBus().asyncCall(call);
}
