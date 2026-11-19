// SPDX-License-Identifier: GPL-2.0-or-later
#include <QtTest>
#include <QShortcut>
#include <QJsonObject>
#include <QElapsedTimer>
#include <QTimer>
#include <QWindow>
#define private public
#include "../../src/frontend/greeter/KeyboardController.h"
#undef private

class ShortcutLifetimeTest : public QObject {
    Q_OBJECT
private slots:
    void windowLossThenReconfiguration() {
        KeyboardController controller(nullptr);
        for (int cycle = 0; cycle < 30; ++cycle) {
            auto *window = new QWindow;
            controller.installShortcuts({{"Switch to Next Keyboard Layout", "Ctrl+Alt+K"}});
            const auto shortcuts = window->findChildren<QShortcut *>();
            QVERIFY(!shortcuts.isEmpty());
            QPointer<QShortcut> original = shortcuts.first();
            QCOMPARE(original->context(), Qt::ApplicationShortcut);
            QVERIFY(!original->autoRepeat());
            delete window;
            QVERIFY(original.isNull());
            // The real controller must not delete the window's dead child again.
            controller.installShortcuts({});
            QVERIFY(controller.m_shortcuts.isEmpty());
        }
    }
    void liveWindowReplacementReleasesOldShortcuts() {
        QWindow window;
        KeyboardController controller(nullptr);
        controller.installShortcuts({});
        QPointer<QShortcut> original = window.findChild<QShortcut *>();
        QVERIFY(original);
        controller.installShortcuts({{"Switch to Next Keyboard Layout", "Ctrl+Alt+K"}});
        QVERIFY(original.isNull());
        QVERIFY(!window.findChildren<QShortcut *>().isEmpty());
    }
};
QTEST_MAIN(ShortcutLifetimeTest)
#include "shortcutlifetimetest.moc"
