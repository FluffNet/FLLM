// Modified by FluffNet LLC, 2026-10-30.
// SPDX-License-Identifier: GPL-2.0-or-later
#include "KeyboardController.h"
#include "KeyboardShortcuts.h"
#include "backend/GreeterProxy.h"
#include <QDBusConnection>
#include <QDBusInterface>
#include <QDBusReply>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDir>
#include <QJsonDocument>
#include <QJsonArray>
#include <QDBusServiceWatcher>
#include <QSaveFile>
#include <QStandardPaths>
#include <QRegularExpression>
#include <KLocalizedString>
#include <QGuiApplication>
#include <QWindow>
#include <QShortcut>
#include <xkbcommon/xkbcommon.h>

using ChangeMap = QMap<QString, QList<QByteArray>>;
static QDBusMessage keyboardCall(const QString &method)
{
    return QDBusMessage::createMethodCall(QStringLiteral("org.kde.keyboard"), QStringLiteral("/Layouts"),
                                          QStringLiteral("org.kde.KeyboardLayouts"), method);
}

KeyboardController::KeyboardController(PLASMALOGIN::GreeterProxy *proxy, QObject *parent)
    : QObject(parent), m_proxy(proxy)
{
    qDBusRegisterMetaType<QList<QByteArray>>();
    qDBusRegisterMetaType<ChangeMap>();
    auto bus = QDBusConnection::sessionBus();
    bus.connect("org.kde.keyboard", "/Layouts", "org.kde.KeyboardLayouts", "layoutListChanged", this, SLOT(layoutListChanged()));
    bus.connect("org.kde.keyboard", "/Layouts", "org.kde.KeyboardLayouts", "layoutChanged", this, SLOT(layoutChanged(uint)));
    bus.connect("org.flufflinux.PlasmaKeyboard", "/Keyboard", "org.flufflinux.PlasmaKeyboard1", "panelVisibleChanged", this, SLOT(panelVisibilityChanged(bool)));
    bus.connect("org.flufflinux.PlasmaKeyboard", "/Keyboard", "org.flufflinux.PlasmaKeyboard1", "userActivity", this, SIGNAL(virtualKeyboardActivity()));
    auto keyboardWatcher = new QDBusServiceWatcher("org.flufflinux.PlasmaKeyboard", bus, QDBusServiceWatcher::WatchForOwnerChange, this);
    connect(keyboardWatcher, &QDBusServiceWatcher::serviceRegistered, this, [this] { syncVirtualKeyboard(); });
    connect(keyboardWatcher, &QDBusServiceWatcher::serviceUnregistered, this, [this] { panelVisibilityChanged(false); });
    connect(this, &KeyboardController::changed, this, &KeyboardController::syncVirtualKeyboard);
    m_timeout.setSingleShot(true);
    m_timeout.setInterval(3000);
    connect(&m_timeout, &QTimer::timeout, this, [this] { fail(i18n("Could not apply keyboard layouts. Select the user again to retry.")); });
    if (m_proxy) {
        m_connected = m_proxy->isConnected();
        connect(m_proxy, &PLASMALOGIN::GreeterProxy::keyboardConfigReceived, this, &KeyboardController::receive);
        connect(m_proxy, &PLASMALOGIN::GreeterProxy::daemonConnected, this, [this] {
            m_connected = true;
            selectUser(m_user);
        });
        connect(m_proxy, &PLASMALOGIN::GreeterProxy::socketDisconnected, this, [this] {
            m_connected = false;
            fail(i18n("Keyboard configuration service disconnected."));
        });
    }
}

QString KeyboardController::shortCode() const
{
    if (!m_ready || m_active < 0 || m_active >= m_layouts.size()) return QString();
    return m_layouts[m_active].toMap().value("code").toString();
}

void KeyboardController::selectUser(const QString &user)
{
    m_user = user;
    m_fallbackAttempted = false;
    m_localeResolved = false;
    m_displaySetups.clear();
    m_dateLocale.clear();
    ++m_serial;
    m_ready = false;
    m_error.clear();
    m_pending = false;
    qDeleteAll(m_shortcuts);
    m_shortcuts.clear();
    m_elapsed.restart();
    emit changed();
    if (m_connected) {
        m_proxy->requestKeyboardConfig(m_serial, user);
        if (!m_applying) m_timeout.start();
    } else if (!m_proxy) {
        receive(m_serial, "{}");
    } else {
        m_timeout.start();
    }
}

void KeyboardController::receive(quint32 serial, const QString &json)
{
    if (serial != m_serial) return;
    m_profile = QJsonDocument::fromJson(json.toUtf8()).object();
    m_displaySetups = m_profile.take("DisplaySetups").toArray().toVariantList();
    m_languages.clear();
    for (const auto &language : m_profile.take("Languages").toArray()) m_languages.append(language.toString());
    emit languageRequested(m_languages);
    m_dateLocale = m_profile.take("DateLocale").toString();
    m_localeResolved = true;
    emit changed();
    m_pendingSerial = serial;
    m_pending = true;
    applyNext();
}

QJsonObject KeyboardController::systemDefaults()
{
    QDBusInterface locale("org.freedesktop.locale1", "/org/freedesktop/locale1",
                          "org.freedesktop.DBus.Properties", QDBusConnection::systemBus());
    locale.setTimeout(1000);
    const QDBusReply<QVariantMap> reply = locale.call("GetAll", "org.freedesktop.locale1");
    const auto props = reply.value();
    const QString layout = props.value("X11Layout").toString();
    return {{"LayoutList", layout.isEmpty() ? QStringLiteral("us") : layout},
            {"VariantList", props.value("X11Variant").toString()},
            {"Model", props.value("X11Model", "pc104").toString()},
            {"Options", props.value("X11Options").toString()}, {"ResetOldOptions", true}};
}

bool KeyboardController::validate(QJsonObject &profile, QVariantList &layouts)
{
    auto ids = profile["LayoutList"].toString().split(',');
    if (ids.isEmpty() || ids.contains(QString()) || ids.size() > 32) return false;
    auto variants = profile["VariantList"].toString().split(',');
    if (variants.size() > ids.size()) return false;
    const QRegularExpression identifier("^[a-zA-Z0-9_:+,.-]*$");
    for (const auto &key : {"LayoutList", "VariantList", "Model", "Options"}) {
        auto value = profile[key].toString();
        if (value.size() > 1024 || !identifier.match(value).hasMatch() || value.contains("..")) return false;
    }
    while (variants.size() < ids.size()) variants.append(QString());
    profile["VariantList"] = variants.join(',');
    if (profile["Model"].toString().isEmpty()) profile["Model"] = "pc104";
    QByteArray model = profile["Model"].toString().toLatin1(), names = ids.join(',').toLatin1();
    QByteArray variant = variants.join(',').toLatin1(), options = profile["Options"].toString().toLatin1();
    auto context = xkb_context_new(xkb_context_flags(XKB_CONTEXT_NO_DEFAULT_INCLUDES | XKB_CONTEXT_NO_ENVIRONMENT_NAMES));
    if (!context) return false;
    xkb_context_include_path_append(context, "/usr/share/X11/xkb");
    xkb_rule_names rules{"evdev", model.constData(), names.constData(), variant.constData(), options.constData()};
    auto keymap = xkb_keymap_new_from_names(context, &rules, XKB_KEYMAP_COMPILE_NO_FLAGS);
    xkb_context_unref(context);
    if (!keymap) return false;
    if (xkb_keymap_num_layouts(keymap) != uint(ids.size())) { xkb_keymap_unref(keymap); return false; }
    layouts.clear();
    for (int i = 0; i < ids.size(); ++i) {
        const QString originalName = QString::fromUtf8(xkb_keymap_layout_get_name(keymap, i));
        QString name = i18nd("xkeyboard-config", xkb_keymap_layout_get_name(keymap, i));
        const QString translatedName = name;
        // Like FluffSetup, translate the XKB catalog name first, then append
        // the arrangement. Translating a combined invented string loses the
        // installed xkeyboard-config translation (notably English (US)).
        if (ids[i] == "us" && variants[i].isEmpty()) name += " (QWERTY)";
        QString code = ids[i].toUpper();
        if (ids[i] == "us" || ids[i] == "gb") code = "EN";
        if (ids[i] == "il") code = "HE";
        if (ids[i] == "ara") code = "AR";
        layouts.append(QVariantMap{{"id", QString::number(i)}, {"name", name}, {"code", code},
                                  {"originalName", originalName}, {"translatedName", translatedName}});
    }
    xkb_keymap_unref(keymap);
    return true;
}

void KeyboardController::applyNext()
{
    if (m_applying || !m_pending) return;
    m_pending = false;
    auto profile = m_profile;
    if (profile.isEmpty()) profile = systemDefaults();
    // Match KDE's ResetOldOptions semantics without inheriting the previous user.
    if (!profile["ResetOldOptions"].toBool()) profile["Options"] = systemDefaults()["Options"];
    if (!validate(profile, m_layouts)) {
        profile = systemDefaults();
        if (!validate(profile, m_layouts)) { fail(i18n("System keyboard configuration is unavailable.")); return; }
    }
    // Fluff's two standard switching gestures supplement the user's shortcuts
    // only in this greeter session. Never persist them to the user's settings.
    auto options = profile["Options"].toString().split(',', Qt::SkipEmptyParts);
    for (const auto &option : {QStringLiteral("grp:alt_shift_toggle"), QStringLiteral("grp:win_space_toggle")}) {
        if (!options.contains(option)) options.append(option);
    }
    profile["Options"] = options.join(',');
    const QString runtime = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
    if (runtime.isEmpty() || !QDir().mkpath(runtime + "/fllm-kwin")) { fail(i18n("Could not prepare keyboard configuration.")); return; }
    QSaveFile file(runtime + "/fllm-kwin/kxkbrc");
    if (!file.open(QIODevice::WriteOnly)) { fail(i18n("Could not write temporary keyboard configuration.")); return; }
    QByteArray data("[Layout]\nUse=true\nResetOldOptions=true\nSwitchMode=Global\n");
    QList<QByteArray> keys{"Use", "ResetOldOptions", "SwitchMode"};
    for (const char *key : {"LayoutList", "VariantList", "Model", "Options"}) {
        keys.append(key);
        data += QByteArray(key) + '=' + profile[key].toString().toUtf8() + '\n';
    }
    if (file.write(data) != data.size() || !file.commit()) { fail(i18n("Could not save temporary keyboard configuration.")); return; }
    m_appliedProfile = profile;
    QJsonArray names;
    for (const auto &layout : m_layouts) names.append(layout.toMap().value("name").toString());
    m_appliedProfile["Names"] = names;
    m_appliedProfile["Languages"] = QJsonArray::fromStringList(m_languages);
    m_applying = true;
    m_confirming = false;
    m_applyingSerial = m_pendingSerial;
    installShortcuts(profile["Shortcuts"].toObject());
    m_timeout.start();
    auto signal = QDBusMessage::createSignal("/kxkbrc", "org.kde.kconfig.notify", "ConfigChanged");
    signal << QVariant::fromValue(ChangeMap{{"Layout", keys}});
    if (!QDBusConnection::sessionBus().send(signal)) fail(i18n("Could not notify KWin of keyboard changes."));
}

void KeyboardController::layoutListChanged()
{
    if (!m_applying || m_confirming) return;
    m_confirming = true;
    auto call = keyboardCall("setLayout");
    call << uint(0);
    auto watcher = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(call, 1000), this);
    const auto serial = m_applyingSerial;
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, serial](QDBusPendingCallWatcher *done) {
        const QDBusPendingReply<bool> reply = *done;
        done->deleteLater();
        if (!m_applying || serial != m_applyingSerial) return;
        m_timeout.stop();
        m_applying = false;
        m_confirming = false;
        if (reply.isError() || !reply.value()) { fail(i18n("KWin could not select the default keyboard layout.")); return; }
        m_active = 0;
        m_last = 0;
        if (serial == m_serial) {
            m_error.clear();
            m_ready = true;
            qInfo() << "FLLM keyboard selection applied in" << m_elapsed.elapsed() << "ms";
            emit changed();
        }
        applyNext();
        if (!m_ready && !m_applying) m_timeout.start();
    });
}

void KeyboardController::layoutChanged(uint index)
{
    if (index >= uint(m_layouts.size())) return;
    if (m_active != int(index)) m_last = m_active;
    m_active = int(index);
    emit changed();
}

void KeyboardController::switchLayout(int index)
{
    if (!m_ready || index < 0 || index >= m_layouts.size()) return;
    auto call = keyboardCall("setLayout");
    call << uint(index);
    auto watcher = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(call, 1000), this);
    const auto serial = m_serial;
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, serial, index](QDBusPendingCallWatcher *done) {
        const QDBusPendingReply<bool> reply = *done;
        done->deleteLater();
        if (serial != m_serial) return;
        if (reply.isError() || !reply.value()) { fail(i18n("Could not switch keyboard layout.")); return; }
        if (m_active != index) m_last = m_active;
        m_active = index;
        emit changed();
    });
}

void KeyboardController::fail(const QString &reason)
{
    m_timeout.stop();
    // Resolve language and direction too when the initial lookup fails.
    if (!m_localeResolved) emit languageRequested({});
    m_localeResolved = true;
    m_ready = false;
    m_applying = false;
    m_confirming = false;
    m_error = reason;
    qWarning() << reason;
    emit changed();
    if (!m_pending && !m_fallbackAttempted) {
        m_fallbackAttempted = true;
        // Invalidate delayed replies from the failed per-user request.
        m_pendingSerial = ++m_serial;
        m_profile = systemDefaults();
        m_pending = true;
        qInfo() << "FLLM retrying with system keyboard defaults";
    }
    applyNext();
}

void KeyboardController::installShortcuts(const QJsonObject &actions)
{
    qDeleteAll(m_shortcuts);
    m_shortcuts.clear();
    const auto windows = QGuiApplication::allWindows();
    if (windows.isEmpty()) return;
    auto bind = [this, window = windows.first()](const QString &sequence, int target) {
        for (const auto &part : sequence.split('\t')) {
            if (part.isEmpty() || part == "none") continue;
            const auto key = QKeySequence::fromString(part, QKeySequence::PortableText);
            if (compositorOwnsLayoutShortcut(key)) continue;
            // Do not consume plain typing keys from the password field.
            if (key.isEmpty() || (key[0].keyboardModifiers() == Qt::NoModifier
                && (key[0].key() < Qt::Key_F1 || key[0].key() > Qt::Key_F35))) continue;
            auto shortcut = new QShortcut(key, window);
            shortcut->setContext(Qt::ApplicationShortcut);
            shortcut->setAutoRepeat(false);
            connect(shortcut, &QShortcut::activated, this, [this, target] {
                if (!m_ready || m_layouts.isEmpty()) return;
                switchLayout(target == -1 ? (m_active + 1) % m_layouts.size() : target == -2 ? m_last : target);
            });
            m_shortcuts.append(shortcut);
        }
    };
    bind(actions.value("Switch to Next Keyboard Layout").toString("Meta+Alt+K"), -1);
    bind(actions.value("Switch to Last-Used Keyboard Layout").toString("Meta+Alt+L"), -2);
    for (int i = 0; i < m_layouts.size(); ++i) {
        const auto layout = m_layouts[i].toMap();
        const auto translated = "Switch keyboard layout to " + layout["translatedName"].toString();
        const auto original = "Switch keyboard layout to " + layout["originalName"].toString();
        bind(actions.value(translated).toString(actions.value(original).toString()), i);
    }
}

void KeyboardController::requestVirtualKeyboard(bool visible)
{
    auto call = QDBusMessage::createMethodCall("org.flufflinux.PlasmaKeyboard", "/Keyboard",
                                              "org.flufflinux.PlasmaKeyboard1", "SetPanelRequested");
    call << visible;
    QDBusConnection::sessionBus().asyncCall(call);
}

void KeyboardController::setLoginDisplay(const QString &name)
{
    if (m_loginDisplay == name) return;
    m_loginDisplay = name;
    syncVirtualKeyboard();
}

void KeyboardController::panelVisibilityChanged(bool visible)
{
    if (m_virtualKeyboardVisible == visible) return;
    m_virtualKeyboardVisible = visible;
    emit virtualKeyboardVisibilityChanged();
}

void KeyboardController::syncVirtualKeyboard()
{
    auto displayCall = QDBusMessage::createMethodCall("org.flufflinux.PlasmaKeyboard", "/Keyboard",
                                              "org.flufflinux.PlasmaKeyboard1", "SetDisplay");
    displayCall << m_loginDisplay;
    QDBusConnection::sessionBus().asyncCall(displayCall);
    auto call = QDBusMessage::createMethodCall("org.flufflinux.PlasmaKeyboard", "/Keyboard",
                                              "org.flufflinux.PlasmaKeyboard1", "SetProfile");
    call << uint(m_serial) << QString::fromUtf8(QJsonDocument(m_appliedProfile).toJson(QJsonDocument::Compact))
         << uint(m_active) << m_ready;
    QDBusConnection::sessionBus().asyncCall(call);
}
