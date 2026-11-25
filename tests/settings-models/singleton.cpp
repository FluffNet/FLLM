// SPDX-FileCopyrightText: 2026 FluffNet LLC
// SPDX-License-Identifier: GPL-2.0-or-later
#include "plasmaloginsettings.h"
#include <QtTest/QTest>

class SettingsSingletonTest : public QObject
{
    Q_OBJECT
private Q_SLOTS:
    void readsCannotAccumulateConfigurationSources()
    {
        auto &original = PlasmaLoginSettings::getInstance();
        const auto config = original.sharedConfig();
        const auto sources = config->additionalConfigSources();
        QVERIFY(!sources.isEmpty());
        const auto controls = original.controlsTimeout();
        const auto screenOff = original.screenOffTimeout();
        for (int cycle = 0; cycle < 10000; ++cycle) {
            auto &current = PlasmaLoginSettings::getInstance();
            QCOMPARE(&current, &original);
            QCOMPARE(current.sharedConfig(), config);
            QCOMPARE(config->additionalConfigSources(), sources);
            QCOMPARE(current.controlsTimeout(), controls);
            QCOMPARE(current.screenOffTimeout(), screenOff);
        }
    }
};
QTEST_GUILESS_MAIN(SettingsSingletonTest)
#include "singleton.moc"
