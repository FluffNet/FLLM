// SPDX-FileCopyrightText: 2026 FluffNet LLC
// SPDX-License-Identifier: GPL-2.0-or-later
// Actual KDE KCM/config adapter with an isolated temporary configuration home.
#include <QtTest>
#include <QGuiApplication>
#include <QTemporaryDir>
#include <QPointer>
#include "plasmakeyboardkcm.h"
class Probe:public QObject {
    Q_OBJECT
private Q_SLOTS:
    void originalSettingsSaveReloadAndReentrantEdit() {
        PlasmaKeyboardKcm kcm(nullptr,KPluginMetaData());
        QVERIFY(!kcm.isSaveNeeded());
        QCOMPARE(kcm.soundEnabled(),false);QCOMPARE(kcm.vibrationEnabled(),true);
        QCOMPARE(kcm.keyboardNavigationEnabled(),false);QCOMPARE(kcm.autoCapitalizationEnabled(),true);
        QCOMPARE(kcm.diacriticsPopupEnabled(),true);QCOMPARE(kcm.diacriticsHoldThresholdMs(),600);
        QSignalSpy locales(&kcm,&PlasmaKeyboardKcm::enabledLocalesChanged);
        kcm.enableLocale(QStringLiteral("he_IL"));kcm.enableLocale(QStringLiteral("ja_JP"));kcm.enableLocale(QStringLiteral("he_IL"));
        QCOMPARE(locales.count(),2);QCOMPARE(kcm.enabledLocales(),QStringList({"he_IL","ja_JP"}));
        kcm.setSoundEnabled(true);kcm.setVibrationEnabled(false);kcm.setKeyboardNavigationEnabled(true);
        kcm.setAutoCapitalizationEnabled(false);kcm.setDiacriticsPopupEnabled(false);kcm.setDiacriticsHoldThresholdMs(750);
        QVERIFY(kcm.isSaveNeeded());
        kcm.save();QVERIFY(!kcm.isSaveNeeded());
        auto settings=PlasmaKeyboardSettings::self();settings->load();
        QVERIFY(settings->soundEnabled());QVERIFY(!settings->vibrationEnabled());
        QVERIFY(settings->keyboardNavigationEnabled());QVERIFY(!settings->autoCapitalizationEnabled());
        QVERIFY(!settings->diacriticsPopupEnabled());QCOMPARE(settings->diacriticsHoldThresholdMs(),750);
        QCOMPARE(settings->enabledLocales(),QStringList({"he_IL","ja_JP"}));
        kcm.setSoundEnabled(false);kcm.load();QVERIFY(kcm.soundEnabled());QVERIFY(!kcm.isSaveNeeded());
        kcm.setSoundEnabled(false);
        const auto connection=connect(settings,&PlasmaKeyboardSettings::soundEnabledChanged,&kcm,[&] {kcm.enableLocale(QStringLiteral("ru_RU"));});
        kcm.save();QVERIFY(kcm.isSaveNeeded());
        QVERIFY(kcm.enabledLocales().contains(QStringLiteral("ru_RU")));
        QVERIFY(!settings->enabledLocales().contains(QStringLiteral("ru_RU")));
        disconnect(connection);kcm.save();QVERIFY(!kcm.isSaveNeeded());
        QVERIFY(settings->enabledLocales().contains(QStringLiteral("ru_RU")));
        kcm.disableLocale(QStringLiteral("he_IL"));kcm.disableLocale(QStringLiteral("he_IL"));
        QCOMPARE(kcm.enabledLocales(),QStringList({"ja_JP","ru_RU"}));
    }
};
int main(int argc,char **argv) {
    QTemporaryDir directory;
    if(!directory.isValid())return 1;
    qputenv("XDG_CONFIG_HOME",directory.path().toUtf8());
    QGuiApplication app(argc,argv);
    Probe probe;return QTest::qExec(&probe,argc,argv);
}
#include "probe.moc"
