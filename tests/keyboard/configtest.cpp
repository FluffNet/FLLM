// Modified by FluffNet LLC, 2026-10-30.
// SPDX-License-Identifier: GPL-2.0-or-later
#include "../../src/daemon/UserKeyboardConfig.h"
#include "../../src/frontend/greeter/KeyboardShortcuts.h"
#include <QtTest>
#include "../../src/frontend/greeter/LoginDisplay.h"
class ConfigTest : public QObject {
    Q_OBJECT
private slots:
    void displayPreference() {
        const QByteArray config = R"([{"name":"outputs","data":[{"connectorName":"DP-1"},{"connectorName":"HDMI-A-1"}]},{"name":"setups","data":[{"outputs":[{"outputIndex":0,"enabled":true,"priority":1},{"outputIndex":1,"enabled":true,"priority":0}]}]}])";
        const auto setups = FllmKeyboard::parseDisplaySetups(config);
        QCOMPARE(setups.size(), 1);
        QCOMPARE(setups[0].toObject()["primary"].toString(), "HDMI-A-1");
        QCOMPARE(setups[0].toObject()["outputs"].toArray().size(), 2);
        const auto preferences = setups.toVariantList();
        QCOMPARE(loginDisplayName({"DP-1", "HDMI-A-1"}, "DP-1", preferences), "HDMI-A-1");
        QCOMPARE(loginDisplayName({"DP-1"}, "DP-1", preferences), "DP-1");
        QCOMPARE(loginDisplayName({"DP-1", "HDMI-A-1"}, "DP-1", {}), "DP-1");
        QCOMPARE(loginDisplayName({}, "DP-1", preferences), QString());
        // The secondary may wake first; returning primary must win even if
        // the compositor still calls the fallback output primary.
        QCOMPARE(loginDisplayName({"DP-1"}, "DP-1", preferences), "DP-1");
        QCOMPARE(loginDisplayName({"HDMI-A-1", "DP-1"}, "DP-1", preferences), "HDMI-A-1");
        QCOMPARE(loginDisplayName({"HDMI-A-1"}, "HDMI-A-1", preferences), "HDMI-A-1");
        QCOMPARE(loginDisplayName({"DP-1", "HDMI-A-1", "DP-2"}, "DP-2", preferences), "HDMI-A-1");
        // A precise saved setup still takes precedence over a partial match.
        auto withSingle = preferences;
        withSingle.prepend(QVariantMap{{"outputs", QVariantList{"DP-1"}}, {"primary", "DP-1"}});
        QCOMPARE(loginDisplayName({"DP-1", "HDMI-A-1"}, "DP-1", withSingle), "HDMI-A-1");
        auto disabled = config; disabled.replace("\"enabled\":true,\"priority\":0", "\"enabled\":false,\"priority\":0");
        QCOMPARE(FllmKeyboard::parseDisplaySetups(disabled)[0].toObject()["primary"].toString(), "DP-1");
        QVERIFY(FllmKeyboard::parseDisplaySetups("broken").isEmpty());
        QVERIFY(FllmKeyboard::parseDisplaySetups(QByteArray(262145, 'x')).isEmpty());
        auto bad = config; bad.replace("\"outputIndex\":1", "\"outputIndex\":99");
        QVERIFY(FllmKeyboard::parseDisplaySetups(bad).isEmpty());
    }

    void compositorShortcutOwnership() {
        for (const auto *text : {"Alt+Shift", "Shift+Alt", "Meta+Space"})
            QVERIFY(compositorOwnsLayoutShortcut(QKeySequence::fromString(text, QKeySequence::PortableText)));
        for (const auto *text : {"Meta+Alt+K", "Meta+Alt+L", "Ctrl+Alt+Space", "Ctrl+K, Ctrl+L"})
            QVERIFY(!compositorOwnsLayoutShortcut(QKeySequence::fromString(text, QKeySequence::PortableText)));
    }
    void orderedProfile() {
        const auto profile = FllmKeyboard::parse("[Layout]\nUse=true\nLayoutList=ru,us,il\nVariantList=phonetic,intl,\nModel=pc105\nOptions=grp:win_space_toggle,compose:ralt\nResetOldOptions=true\nLayoutDefaultGlobal=1\n");
        QCOMPARE(profile["LayoutList"].toString(), "ru,us,il");
        QCOMPARE(profile["VariantList"].toString(), "phonetic,intl,");
        QCOMPARE(profile["Model"].toString(), "pc105");
        QCOMPARE(profile["Options"].toString(), "grp:win_space_toggle,compose:ralt");
        QVERIFY(!profile.contains("LayoutDefaultGlobal"));
    }
    void unavailableOrMalformed() {
        for (const auto &data : {QByteArray(), QByteArray("[Layout]\nUse=false\nLayoutList=us"),
             QByteArray("[Layout]\nUse=true\nLayoutList=us,,il"),
             QByteArray("[Layout]\nUse=true\nLayoutList=../../private"),
             QByteArray("[Layout]\nUse=true\nLayoutList=us\nVariantList=,intl"),
             QByteArray("[Layout]\nUse=true\nLayoutList=us\nbroken"), QByteArray(65537, 'a')}) {
            QVERIFY(FllmKeyboard::parse(data).isEmpty());
        }
        QVERIFY(FllmKeyboard::readUser(QString()).isEmpty());
        QVERIFY(FllmKeyboard::readUser("fllm-nonexistent-test-account").isEmpty());
    }
};
QTEST_GUILESS_MAIN(ConfigTest)
#include "configtest.moc"
