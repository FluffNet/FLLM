// Modified by FluffNet LLC, 2026-10-30.
// SPDX-License-Identifier: GPL-2.0-or-later
#include <QtTest>
#include <QJsonDocument>
#include <QJsonObject>
#include "../../vendor/flufflinux-plasma-keyboard/src/greeterlayout.h"
class VirtualKeyboardTest : public QObject {
    Q_OBJECT
private slots:
    void activityDoesNotInhibitIdle() {
        GreeterLayout greeter(true);
        QObject target;
        QSignalSpy activity(&greeter, &GreeterLayout::userActivity);
        QEvent press(QEvent::MouseButtonPress);
        QCoreApplication::sendEvent(&target, &press);
        QCOMPARE(activity.count(), 0);
        QVERIFY(greeter.SetPanelRequested(true));
        QCoreApplication::sendEvent(&target, &press);
        QCOMPARE(activity.count(), 1);
        QCoreApplication::sendEvent(&target, &press);
        QCOMPARE(activity.count(), 2);
        QTest::qWait(180);
        QCOMPARE(activity.count(), 2);
        QEvent touch(QEvent::TouchUpdate);
        QCoreApplication::sendEvent(&target, &touch);
        QCOMPARE(activity.count(), 3);
        QVERIFY(greeter.SetPanelRequested(false));
        QTest::qWait(180);
        QCoreApplication::sendEvent(&target, &press);
        QCOMPARE(activity.count(), 3);
    }
    void displayPinning() {
        GreeterLayout greeter(true);
        QVERIFY(greeter.SetDisplay("DP-1"));
        QCOMPARE(greeter.displayName(), "DP-1");
        QVERIFY(!greeter.SetDisplay(QString(129, QLatin1Char('x'))));
        QCOMPARE(greeter.displayName(), "DP-1");
        GreeterLayout desktop(false);
        QVERIFY(!desktop.SetDisplay("DP-1"));
        QVERIFY(desktop.displayName().isEmpty());
        QSignalSpy visibility(&greeter, &GreeterLayout::panelVisibleChanged);
        QVERIFY(greeter.SetPanelRequested(true));
        visibility.clear();
        greeter.setPanelVisible(true);
        QCOMPARE(visibility.count(), 1);
        QVERIFY(greeter.SetDisplay("HDMI-A-1"));
        QCOMPARE(visibility.last().first().toBool(), true);
        greeter.setPanelVisible(false);
        QVERIFY(!greeter.panelRequested());
        QVERIFY(!desktop.SetPanelRequested(true));
    }
    void profiles() {
        GreeterLayout keyboard(true);
        auto profile = [](QString layouts, QString variants) {
            return QString::fromUtf8(QJsonDocument(QJsonObject{{"LayoutList", layouts}, {"VariantList", variants},
                {"Model", "pc105"}, {"Options", "grp:alt_shift_toggle"}}).toJson());
        };
        const auto hebrew = profile("il,us", ",intl");
        QVERIFY(keyboard.SetProfile(1, hebrew, 0, true));
        QCOMPARE(keyboard.typeKey(keyboard.keycode("AC01"), false), QString::fromUtf8("ש"));
        QVERIFY(keyboard.SetProfile(1, hebrew, 1, true));
        QCOMPARE(keyboard.typeKey(keyboard.keycode("AC11"), false), QString());
        QCOMPARE(keyboard.typeKey(keyboard.keycode("AD03"), false), QString::fromUtf8("é"));
        QVERIFY(keyboard.SetProfile(2, "{}", 0, false));
        QCOMPARE(keyboard.typeKey(keyboard.keycode("AD01"), false), QString());
        QVERIFY(!keyboard.SetProfile(1, hebrew, 0, true));
        const auto russian = profile("ru,us", "phonetic,");
        QVERIFY(keyboard.SetProfile(2, russian, 0, true));
        QCOMPARE(keyboard.typeKey(keyboard.keycode("AD10"), false), QString::fromUtf8("п"));
        QCOMPARE(keyboard.typeKey(keyboard.keycode("AD10"), true), QString::fromUtf8("П"));
        QVERIFY(!keyboard.SetProfile(3, profile("../bad", ""), 0, true));
        QVERIFY(!keyboard.ready());
        QVERIFY(keyboard.SetProfile(4, hebrew, 1, true));
        keyboard.typeKey(keyboard.keycode("AC11"), false);
        QVERIFY(keyboard.SetProfile(5, russian, 0, true));
        QCOMPARE(keyboard.typeKey(keyboard.keycode("AD10"), false), QString::fromUtf8("п"));
        QVERIFY(!keyboard.SetProfile(5, russian, 99, true));
        QVERIFY(!keyboard.ready());
    }
};
QTEST_GUILESS_MAIN(VirtualKeyboardTest)
#include "virtualkeyboardtest.moc"
