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
    void selectionObserverMayDestroyOriginal() {
        QPointer<KeyboardController> controller=new KeyboardController(nullptr);
        connect(controller,&KeyboardController::changed,this,[&]{delete controller.data();});
        controller->selectUser("fixture");
        QVERIFY(!controller);
    }
    void replacedLanguageCallbackCannotMarkNewSelectionResolved() {
        KeyboardController controller(nullptr);
        QVERIFY(fllm_keyboard_controller_select(controller.m_state.get(),rustText(QStringLiteral("original"))));
        const auto serial=controller.state(0);
        connect(&controller,&KeyboardController::languageRequested,this,[&]{
            QVERIFY(fllm_keyboard_controller_select(controller.m_state.get(),rustText(QStringLiteral("replacement"))));
            controller.m_profile={{"DateLocale","replacement-locale"}};
        });
        controller.receive(serial,R"({"Languages":["he"],"DateLocale":"he_IL","LayoutList":"il","Model":"pc104","ResetOldOptions":true})");
        QVERIFY(!controller.localeResolved());
        QVERIFY(controller.dateLocale().isEmpty());
        QCOMPARE(controller.m_profile.value("DateLocale").toString(),"replacement-locale");
        QVERIFY(!controller.ready());
    }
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
