// Modified by FluffNet LLC, 2026-10-27 through 2026-10-29; see MODIFICATIONS.txt in the FLLM source root.
// SPDX-License-Identifier: GPL-2.0-or-later
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QImage>
#include <QDebug>
#include <QIcon>
#include <QQuickItem>
#include <QtTest>
#include <QWheelEvent>
class Capture : public QObject {
    Q_OBJECT
public:
    QQuickWindow *window = nullptr;
public slots:
    void save(const QString &path) {
        const auto image = window->grabWindow();
        if (image.isNull() || !image.save(path)) qFatal("Screenshot failed");
    }
    void verify() {
        auto picker = window->findChild<QQuickItem *>("keyboard-indicator");
        auto menu = window->findChild<QObject *>("keyboard-indicator-menu");
        auto password = window->findChild<QQuickItem *>("test-password");
        const QString content = password->property("text").toString();
        auto require = [](bool result, const char *message) { if (!result) qFatal("%s", message); };
        require(menu->property("opened").toBool(), "Menu not opened");
        QTest::keyClick(window, Qt::Key_Down);
        QTest::keyClick(window, Qt::Key_Return);
        QTest::qWait(200);
        require(!menu->property("opened").toBool(), "Return did not close menu");
        require(picker->property("activeIndex").toInt() == 2, "Arrow/Return did not select entry");
        for (auto key : {Qt::Key_Space, Qt::Key_Return, Qt::Key_Enter, Qt::Key_Down, Qt::Key_Up}) {
            picker->forceActiveFocus(Qt::TabFocusReason);
            QTest::keyClick(window, key);
            QTest::qWait(200);
            require(menu->property("opened").toBool(), "Keyboard did not open menu");
            QTest::keyClick(window, Qt::Key_Escape);
            QTest::qWait(200);
            require(!menu->property("opened").toBool(), "Escape did not close menu");
        }
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
                          picker->mapToScene(QPointF(picker->width()/2, picker->height()/2)).toPoint());
        QTest::qWait(200);
        require(menu->property("opened").toBool(), "Mouse did not open menu");
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
                          picker->mapToScene(QPointF(picker->width()/2, picker->height()/2)).toPoint());
        QTest::qWait(200);
        require(!menu->property("opened").toBool(), "Second button press did not close menu");
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
                          picker->mapToScene(QPointF(picker->width()/2, picker->height()/2)).toPoint());
        QTest::qWait(200);
        QTest::keyClick(window, Qt::Key_Enter);
        QTest::qWait(200);
        require(!menu->property("opened").toBool(), "Numpad Enter did not close menu");
        require(password->property("text").toString() == content, "Menu changed password contents");
        require(password->hasActiveFocus(), "Menu did not restore password focus");
        auto device = QTest::createTouchDevice();
        const auto center = picker->mapToScene(QPointF(picker->width()/2, picker->height()/2)).toPoint();
        QTest::touchEvent(window, device).press(0, center, window);
        QTest::touchEvent(window, device).release(0, center, window);
        QTest::qWait(200);
        require(menu->property("opened").toBool(), "Touch did not open menu");
        auto view = qobject_cast<QQuickItem *>(menu->property("contentItem").value<QObject *>());
        if (view->property("contentHeight").toReal() > view->height()) {
            view->setProperty("contentY", 0);
            const auto position = view->mapToScene(QPointF(view->width()/2, view->height()/2));
            QWheelEvent wheel(position, window->mapToGlobal(position.toPoint()), QPoint(), QPoint(0,-120),
                              Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
            QGuiApplication::sendEvent(window, &wheel);
            QTest::qWait(500);
            require(view->property("contentY").toReal() > 0, "Wheel did not scroll menu");
            view->setProperty("contentY", 0);
            const auto start = view->mapToScene(QPointF(view->width()/2, view->height()-20)).toPoint();
            QTest::touchEvent(window, device).press(0, start, window);
            for (int offset = 20; offset <= 100; offset += 20) {
                QTest::qWait(20);
                QTest::touchEvent(window, device).move(0, start-QPoint(0,offset), window);
            }
            QTest::touchEvent(window, device).release(0, start-QPoint(0,100), window);
            QTest::qWait(200);
            require(view->property("contentY").toReal() > 0, "Touch did not scroll menu");
        }
        QTest::keyClick(window, Qt::Key_Escape);
        qInfo() << "PASS picker keys, mouse, touch, scrolling and preserved password contents";
    }
};
int main(int argc, char **argv) {
    QGuiApplication app(argc, argv);
    QIcon::setThemeName(QStringLiteral("breeze"));
    QQmlApplicationEngine engine;
    engine.load(QUrl::fromLocalFile(QString::fromLocal8Bit(argv[1])));
    if (engine.rootObjects().isEmpty()) return 1;
    Capture capture;
    capture.window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
    QObject::connect(capture.window, SIGNAL(captureRequested(QString)), &capture, SLOT(save(QString)));
    QObject::connect(capture.window, SIGNAL(verifyRequested()), &capture, SLOT(verify()));
    QObject::connect(&engine, &QQmlApplicationEngine::quit, &app, &QGuiApplication::quit);
    return app.exec();
}
#include "capture.moc"
