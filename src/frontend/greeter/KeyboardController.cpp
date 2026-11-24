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
#include <KLocalizedString>
#include <QGuiApplication>
#include <QWindow>
#include <QShortcut>
#include "core.h"
#include <memory>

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
        fllm_keyboard_controller_connected(m_state.get(), m_proxy->isConnected());
        connect(m_proxy, &PLASMALOGIN::GreeterProxy::keyboardConfigReceived, this, &KeyboardController::receive);
        connect(m_proxy, &PLASMALOGIN::GreeterProxy::daemonConnected, this, [this] {
            fllm_keyboard_controller_connected(m_state.get(), true);
            selectUser(text(0));
        });
        connect(m_proxy, &PLASMALOGIN::GreeterProxy::socketDisconnected, this, [this] {
            fllm_keyboard_controller_connected(m_state.get(), false);
            fail(i18n("Keyboard configuration service disconnected."));
        });
    }
}

QString KeyboardController::shortCode() const
{
    if (!ready() || activeIndex() >= m_layouts.size()) return QString();
    return m_layouts[activeIndex()].toMap().value("code").toString();
}

void KeyboardController::selectUser(const QString &user)
{
    if (!fllm_keyboard_controller_select(m_state.get(),rustText(user))) {
        fail(i18n("Keyboard configuration service disconnected."));
        return;
    }
    qDeleteAll(m_shortcuts);
    m_shortcuts.clear();
    m_elapsed.restart();
    emit changed();
    if (state(6)) {
        m_proxy->requestKeyboardConfig(state(0), user);
        if (!state(9)) m_timeout.start();
    } else if (!m_proxy) {
        receive(state(0), "{}");
    } else {
        m_timeout.start();
    }
}

void KeyboardController::receive(quint32 serial, const QString &json)
{
    if (!fllm_keyboard_controller_accept(m_state.get(),serial)) return;
    m_profile = QJsonDocument::fromJson(json.toUtf8()).object();
    m_displaySetups = m_profile.take("DisplaySetups").toArray().toVariantList();
    m_languages.clear();
    for (const auto &language : m_profile.take("Languages").toArray()) m_languages.append(language.toString());
    emit languageRequested(m_languages);
    fllm_keyboard_controller_set_text(m_state.get(),2,rustText(m_profile.take("DateLocale").toString()));
    emit changed();
    if (!fllm_keyboard_controller_queue(m_state.get(),serial)) return;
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
    const std::unique_ptr<FllmLayoutProfile, decltype(&fllm_layout_profile_free)> checked(
        fllm_layout_profile_new(rustText(profile["LayoutList"].toString()), rustText(profile["VariantList"].toString()),
                                rustText(profile["Model"].toString()), rustText(profile["Options"].toString())),
        fllm_layout_profile_free);
    if (!checked) return false;
    profile["Model"] = qtText(fllm_layout_profile_text(checked.get(), 0, 0));
    profile["VariantList"] = qtText(fllm_layout_profile_text(checked.get(), 1, 0));
    layouts.clear();
    for (size_t i = 0; i < fllm_layout_profile_count(checked.get()); ++i) {
        const QString originalName = qtText(fllm_layout_profile_text(checked.get(), 2, i));
        const QString translatedName = i18nd("xkeyboard-config", originalName.toUtf8().constData());
        QString name = translatedName;
        if (fllm_layout_profile_qwerty(checked.get(), i)) name += " (QWERTY)";
        layouts.append(QVariantMap{{"id", QString::number(i)}, {"name", name},
                                  {"code", qtText(fllm_layout_profile_text(checked.get(), 3, i))},
                                  {"originalName", originalName}, {"translatedName", translatedName}});
    }
    return true;
}

void KeyboardController::applyNext()
{
    if (!fllm_keyboard_controller_begin(m_state.get())) return;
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
    fllm_keyboard_controller_applied(m_state.get(),uint(m_layouts.size()));
    installShortcuts(profile["Shortcuts"].toObject());
    m_timeout.start();
    auto signal = QDBusMessage::createSignal("/kxkbrc", "org.kde.kconfig.notify", "ConfigChanged");
    signal << QVariant::fromValue(ChangeMap{{"Layout", keys}});
    if (!QDBusConnection::sessionBus().send(signal)) fail(i18n("Could not notify KWin of keyboard changes."));
}

void KeyboardController::layoutListChanged()
{
    if (!fllm_keyboard_controller_confirm(m_state.get())) return;
    auto call = keyboardCall("setLayout");
    call << uint(0);
    auto watcher = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(call, 1000), this);
    const auto serial = state(2);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, serial](QDBusPendingCallWatcher *done) {
        const QDBusPendingReply<bool> reply = *done;
        done->deleteLater();
        const auto result = fllm_keyboard_controller_complete(m_state.get(),serial,!reply.isError() && reply.value());
        if (!result) return;
        m_timeout.stop();
        if (result == 2) { fail(i18n("KWin could not select the default keyboard layout.")); return; }
        if (result == 3) {
            qInfo() << "FLLM keyboard selection applied in" << m_elapsed.elapsed() << "ms";
            emit changed();
        }
        applyNext();
        if (!ready() && !state(9)) m_timeout.start();
    });
}

void KeyboardController::layoutChanged(uint index)
{
    if (!fllm_keyboard_controller_layout(m_state.get(),index)) return;
    emit changed();
}

void KeyboardController::switchLayout(int index)
{
    if (!fllm_keyboard_controller_can_switch(m_state.get(),index)) return;
    auto call = keyboardCall("setLayout");
    call << uint(index);
    auto watcher = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(call, 1000), this);
    const auto serial = state(0);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, serial, index](QDBusPendingCallWatcher *done) {
        const QDBusPendingReply<bool> reply = *done;
        done->deleteLater();
        if (!fllm_keyboard_controller_accept(m_state.get(),serial)) return;
        if (reply.isError() || !reply.value()) { fail(i18n("Could not switch keyboard layout.")); return; }
        if (!fllm_keyboard_controller_layout(m_state.get(),uint(index))) return;
        emit changed();
    });
}

void KeyboardController::fail(const QString &reason)
{
    m_timeout.stop();
    // Resolve language and direction too when the initial lookup fails.
    if (fllm_keyboard_controller_fail(m_state.get(),rustText(reason))) emit languageRequested({});
    qWarning() << reason;
    emit changed();
    if (fllm_keyboard_controller_fallback(m_state.get())) {
        m_profile = systemDefaults();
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
                if (!ready() || m_layouts.isEmpty()) return;
                switchLayout(target == -1 ? (activeIndex() + 1) % m_layouts.size() : target == -2 ? int(state(4)) : target);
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
    if (!fllm_keyboard_controller_set_text(m_state.get(),3,rustText(name))) return;
    syncVirtualKeyboard();
}

void KeyboardController::panelVisibilityChanged(bool visible)
{
    if (!fllm_keyboard_controller_panel(m_state.get(),visible)) return;
    emit virtualKeyboardVisibilityChanged();
}

void KeyboardController::syncVirtualKeyboard()
{
    auto displayCall = QDBusMessage::createMethodCall("org.flufflinux.PlasmaKeyboard", "/Keyboard",
                                              "org.flufflinux.PlasmaKeyboard1", "SetDisplay");
    displayCall << text(3);
    QDBusConnection::sessionBus().asyncCall(displayCall);
    auto call = QDBusMessage::createMethodCall("org.flufflinux.PlasmaKeyboard", "/Keyboard",
                                              "org.flufflinux.PlasmaKeyboard1", "SetProfile");
    call << uint(state(0)) << QString::fromUtf8(QJsonDocument(m_appliedProfile).toJson(QJsonDocument::Compact))
         << uint(activeIndex()) << ready();
    QDBusConnection::sessionBus().asyncCall(call);
}
