// Modified by FluffNet LLC, 2026-10-27 through 2026-10-29; see MODIFICATIONS.txt in the FLLM source root.
// SPDX-License-Identifier: GPL-2.0-or-later
#include "../../src/daemon/UserKeyboardConfig.h"
#include "../../src/frontend/greeter/KeyboardShortcuts.h"
#include <QtTest>
class ConfigTest : public QObject {
    Q_OBJECT
private slots:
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
