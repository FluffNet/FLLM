// Modified by FluffNet LLC, 2026-10-27 through 2026-10-29; see MODIFICATIONS.txt in the FLLM source root.
// SPDX-License-Identifier: GPL-2.0-or-later
#include <QtTest>
#include <QQmlEngine>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlExpression>
#include <QQuickWindow>
#include <QQuickItem>
#include <QStyleHints>
#include <QTemporaryDir>
#include <QDirIterator>
#include <KLocalizedQmlContext>
#include "../../vendor/flufflinux-plasma-keyboard/src/greeterlayout.h"
static QQuickItem *visualItem(QQuickItem *parent, const QString &name) {
    if (parent->objectName() == name) return parent;
    for (auto child : parent->childItems()) if (auto found = visualItem(child, name)) return found;
    return nullptr;
}
class ToolsTest : public QObject {
    Q_OBJECT
private slots:
    void skinTones() {
        QTemporaryDir config;
        qputenv("XDG_CONFIG_HOME", config.path().toUtf8());
        QCoreApplication::setOrganizationName("FllmKeyboardTests");
        QCoreApplication::setApplicationName("SkinToneTest");
        GreeterLayout keyboard(false);
        QQmlEngine engine;
        engine.rootContext()->setContextProperty("GreeterLayout", &keyboard);
        auto localized = new KLocalizedQmlContext(&engine);
        localized->setTranslationDomain("plasma-keyboard");
        engine.rootContext()->setContextObject(localized);
        QQmlComponent component(&engine, QUrl::fromLocalFile(QStringLiteral(SOURCE_ROOT "/vendor/flufflinux-plasma-keyboard/src/qml/KeyboardTools.qml")));
        std::unique_ptr<QObject> root(component.create());
        QVERIFY2(root, qPrintable(component.errorString()));
        auto evaluate = [&](const QString &code) { return QQmlExpression(qmlContext(root.get()), root.get(), code).evaluate(); };
        QCOMPARE(evaluate("toneVariants('👍').length").toInt(), 6);
        QCOMPARE(evaluate("toneVariants('👍').join(' ')").toString(), QString::fromUtf8("👍 👍🏻 👍🏼 👍🏽 👍🏾 👍🏿"));
        QCOMPARE(evaluate("toneVariants('👍🏽')[0]").toString(), QString::fromUtf8("👍"));
        QCOMPARE(evaluate("toneVariants('😀').length").toInt(), 0);
        QCOMPARE(evaluate("toneVariants('👩‍💻').length").toInt(), 6);
        QCOMPARE(evaluate("toneVariants('☝️').length").toInt(), 6);
        QVERIFY(evaluate("toneVariants('🧑‍🤝‍🧑').length > 6").toBool());
        QVERIFY(evaluate("compactGroups.join(' ').includes('👍') && !compactGroups.join(' ').includes('👍🏽')").toBool());
        QQuickWindow window;
        window.resize(900, 260);
        window.show();
        root->setProperty("parent", QVariant::fromValue(window.contentItem()));
        root->setProperty("width", 900);
        root->setProperty("height", 260);
        QVERIFY(QMetaObject::invokeMethod(root.get(), "open"));
        QVERIFY(QMetaObject::invokeMethod(root.get(), "showTones", Q_ARG(QVariant, QString::fromUtf8("👍")), Q_ARG(QVariant, QVariant::fromValue(window.contentItem()))));
        auto picker = root->findChild<QObject *>("skinTonePicker");
        QVERIFY(picker);
        QTRY_VERIFY(picker->property("opened").toBool());
        // Short alternate lists must retain full-size cells, not six tiny columns.
        for (int count : {1, 2, 5, 6, 9}) {
            QStringList choices;
            for (int i = 0; i < count; ++i) choices.append(QString::number(i));
            picker->setProperty("choices", choices);
            QCoreApplication::processEvents();
            QCOMPARE(picker->property("columns").toInt(), qMin(count, 6));
            QCOMPARE(picker->property("width").toReal(), qMin(count, 6) * 48.0 + 16);
        }
        QVERIFY(QMetaObject::invokeMethod(root.get(), "showTones", Q_ARG(QVariant, QString::fromUtf8("👍")), Q_ARG(QVariant, QVariant::fromValue(window.contentItem()))));
        QCOMPARE(evaluate("sections[0]").toString(), QString());
        QVERIFY(QMetaObject::invokeMethod(root.get(), "chooseTone", Q_ARG(QVariant, 3)));
        QTRY_VERIFY(!picker->property("visible").toBool());
        QCOMPARE(evaluate("sections[0]").toString(), QString::fromUtf8("👍🏽"));
        QVERIFY(root->property("opened").toBool());
        QVERIFY(QMetaObject::invokeMethod(root.get(), "showTones", Q_ARG(QVariant, QString::fromUtf8("👩‍💻")), Q_ARG(QVariant, QVariant::fromValue(window.contentItem()))));
        QTRY_VERIFY(picker->property("opened").toBool());
        QVERIFY(QMetaObject::invokeMethod(picker, "close"));
        QCOMPARE(evaluate("sections[0]").toString(), QString::fromUtf8("👍🏽"));

        // Hold, move and release using real pointer events. The list must not
        // steal the grab, and the initial emoji must not also be inserted.
        auto sections = root->findChild<QQuickItem *>("emojiSections");
        QVERIFY(sections);
        QTest::qWait(100);
        QVERIFY(QMetaObject::invokeMethod(sections, "forceLayout"));
        QVERIFY(QMetaObject::invokeMethod(sections, "goToGroup", Q_ARG(QVariant, 2)));
        QCoreApplication::processEvents();
        QQuickItem *wave = nullptr;
        QTRY_VERIFY((wave = visualItem(window.contentItem(), QString::fromUtf8("emoji-👋"))));
        const auto start = wave->mapToScene(QPointF(wave->width()/2, wave->height()/2)).toPoint();
        const auto scroll = sections->property("contentX").toReal();
        QTest::mousePress(&window, Qt::LeftButton, Qt::NoModifier, start);
        QTest::qWait(QGuiApplication::styleHints()->mousePressAndHoldInterval() + 100);
        QTRY_VERIFY(picker->property("opened").toBool());
        QVERIFY(root->property("dragSelecting").toBool());
        QVERIFY(!sections->property("interactive").toBool());
        auto choice = visualItem(window.contentItem(), QString::fromUtf8("tone-👋🏽"));
        QVERIFY(choice);
        const auto end = choice->mapToScene(QPointF(choice->width()/2, choice->height()/2)).toPoint();
        QTest::mouseMove(&window, end, 50);
        QCOMPARE(sections->property("contentX").toReal(), scroll);
        QTest::mouseRelease(&window, Qt::LeftButton, Qt::NoModifier, end);
        QTRY_VERIFY(!picker->property("visible").toBool());
        QVERIFY(!root->property("dragSelecting").toBool());
        QVERIFY(sections->property("interactive").toBool());
        QCOMPARE(evaluate("sections[0]").toString(), QString::fromUtf8("👋🏽 👍🏽"));
        QTest::qWait(100);
        QVERIFY(QMetaObject::invokeMethod(sections, "forceLayout"));
        QVERIFY(QMetaObject::invokeMethod(sections, "goToGroup", Q_ARG(QVariant, 2)));
        QTRY_VERIFY((wave = visualItem(window.contentItem(), QString::fromUtf8("emoji-👋"))));
        const auto cancelStart = wave->mapToScene(QPointF(wave->width()/2, wave->height()/2)).toPoint();
        QTest::mousePress(&window, Qt::LeftButton, Qt::NoModifier, cancelStart);
        QTest::qWait(QGuiApplication::styleHints()->mousePressAndHoldInterval() + 100);
        QTRY_VERIFY(picker->property("opened").toBool());
        const QPoint outside(window.width() - 2, 2);
        QTest::mouseMove(&window, outside, 50);
        QTest::mouseRelease(&window, Qt::LeftButton, Qt::NoModifier, outside);
        QTRY_VERIFY(!picker->property("visible").toBool());
        QVERIFY(sections->property("interactive").toBool());
        QCOMPARE(evaluate("sections[0]").toString(), QString::fromUtf8("👋🏽 👍🏽"));
    }
    void history() {
        QTemporaryDir config;
        qputenv("XDG_CONFIG_HOME", config.path().toUtf8());
        QCoreApplication::setOrganizationName("FllmKeyboardTests");
        QCoreApplication::setApplicationName("EmojiHistory");
        for (bool greeter : {true, false, true, false}) {
            GreeterLayout keyboard(greeter);
            QQmlEngine engine;
            engine.rootContext()->setContextProperty("GreeterLayout", &keyboard);
            auto localized = new KLocalizedQmlContext(&engine);
            localized->setTranslationDomain("plasma-keyboard");
            engine.rootContext()->setContextObject(localized);
            QQmlComponent component(&engine, QUrl::fromLocalFile(QStringLiteral(SOURCE_ROOT "/vendor/flufflinux-plasma-keyboard/src/qml/KeyboardTools.qml")));
            std::unique_ptr<QObject> root(component.create());
            QVERIFY2(root, qPrintable(component.errorString()));
            QCoreApplication::processEvents();
            QCOMPARE(QQmlExpression(engine.rootContext(), root.get(), "sections.length").evaluate().toInt(), greeter ? 9 : 10);
            QVERIFY(QMetaObject::invokeMethod(root.get(), "insertEmoji", Q_ARG(QVariant, QString::fromUtf8("😀"))));
            QCoreApplication::processEvents();
            if (!greeter) {
                QCOMPARE(QQmlExpression(engine.rootContext(), root.get(), "sections[0]").evaluate().toString(), QString::fromUtf8("😀"));
            }
        }
    }
};
QTEST_MAIN(ToolsTest)
#include "toolstest.moc"
