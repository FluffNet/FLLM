// Modified by FluffNet LLC, 2026-11-16.
#include <QTimer>
// Modified by FluffNet LLC, 2026-10-30.
/*
 * SPDX-FileCopyrightText: David Edmundson
 *
 * SPDX-License-Identifier: LGPL-2.0-or-later
 */

#include <QCommandLineOption>
#include <QCommandLineParser>
#include <QGuiApplication>
#include <QObject>
#include <QQmlContext>
#include <QQuickView>
#include <QScreen>
#include <QQuickItem>
#include <QPointer>
#include <QSet>
#include <QSurfaceFormat>

#include <KLocalizedQmlContext>
#include <KLocalizedString>
#include <LayerShellQt/Window>
#include <PlasmaQuick/PlasmaQuick>
#include <kworkspace6/sessionmanagement.h>

#include "backend/GreeterProxy.h"
#include "mockbackend/MockGreeterProxy.h"

#include "blurscreenbridge.h"
#include "DisplayScaleBridge.h"
#include "KeyboardController.h"
#include "LockoutController.h"
#include "LoginDisplay.h"
#include "SessionInfo.h"
#include "greetereventfilter.h"
#include "MemoryDiagnostics.h"
#include "models/sessionmodel.h"
#include "models/usermodel.h"
#include "plasmaloginsettings.h"
#include "stateconfig.h"

class LoginGreeter : public QObject
{
    Q_OBJECT
public:
    explicit LoginGreeter(KeyboardController *keyboard, QObject *parent = nullptr)
        : QObject(parent)
        , m_engine(PlasmaQuick::globalEngine())
        , m_keyboard(keyboard)
    {
        MemoryDiagnostics::timer(this);
        KLocalization::setupLocalizedContext(m_engine.get());
        const auto systemLanguages = KLocalizedString::languages();
        const auto systemDirection = QGuiApplication::layoutDirection();
        connect(keyboard, &KeyboardController::languageRequested, this,
                [this, systemLanguages, systemDirection](const QStringList &requested) {
            const auto languages = requested.isEmpty() ? systemLanguages : requested;
            KLocalizedString::setLanguages(languages);
            QGuiApplication::setLayoutDirection(requested.isEmpty() ? systemDirection : QLocale(languages.first()).textDirection());
            m_engine->setUiLanguage(languages.value(0));
            m_engine->retranslate();
        });

        connect(qApp, &QGuiApplication::screenAdded, this, [this](QScreen *screen) {
            createWindowForScreen(screen);
        });
        connect(keyboard, &KeyboardController::changed, this, &LoginGreeter::updateLoginDisplay, Qt::QueuedConnection);
        connect(qApp, &QGuiApplication::primaryScreenChanged, this, &LoginGreeter::updateLoginDisplay, Qt::QueuedConnection);
        connect(qApp, &QGuiApplication::screenRemoved, this, &LoginGreeter::updateLoginDisplay, Qt::QueuedConnection);
        for (QScreen *screen : qApp->screens()) {
            createWindowForScreen(screen);
        }
    }
    ~LoginGreeter() override
    {
        const auto windows = findChildren<QQuickView *>(QString(), Qt::FindDirectChildrenOnly);
        qDeleteAll(windows);
    }
    static void setTestModeEnabled(bool testModeEnabled);
    static bool testModeEnabled();

private:
    void updateLoginDisplay()
    {
        if (!m_keyboard->localeResolved()) return;
        QStringList connected;
        QQuickView *chosen = nullptr;
        for (const auto &window : m_windows) {
            if (!window || !window->isVisible()) continue;
            connected.append(window->screen()->name());
            if (!chosen || window->screen() == qApp->primaryScreen()) chosen = window;
        }
        const auto selected = loginDisplayName(connected, chosen ? chosen->screen()->name() : QString(), m_keyboard->displaySetups());
        for (const auto &window : m_windows) {
            if (window && window->isVisible() && window->screen()->name() == selected) chosen = window;
        }
        m_keyboard->setLoginDisplay(selected);
        // Only the login display may claim the Wayland keyboard seat. Mapping
        // decorative windows must not steal focus from the password field.
        for (const auto &window : m_windows) {
            if (!window || window == chosen) continue;
            if (auto layer = LayerShellQt::Window::get(window)) layer->setKeyboardInteractivity(LayerShellQt::Window::KeyboardInteractivityNone);
            if (window->rootObject()) window->rootObject()->setProperty("loginDisplay", false);
        }
        if (chosen && chosen->rootObject()) {
            if (auto layer = LayerShellQt::Window::get(chosen)) layer->setKeyboardInteractivity(LayerShellQt::Window::KeyboardInteractivityExclusive);
            if (!chosen->rootObject()->property("loginDisplay").toBool())
                qInfo() << "Login controls assigned to" << chosen->screen()->name();
            chosen->rootObject()->setProperty("loginDisplay", true);
        }
    }

    void createWindowForScreen(QScreen *screen)
    {
        // Ignore the placeholder screen Qt adds when there are no outputs
        if (screen->name().isEmpty()) {
            return;
        }

        // Retired guarded pointers no longer identify a display. Do not grow
        // the selection registry on every output-loss/recreation cycle.
        m_windows.removeIf([](const auto &candidate) { return candidate.isNull(); });
        auto *window = new QQuickView(m_engine.get(), nullptr);
        window->QObject::setParent(this);
        const auto diagnosticOutput = MemoryDiagnostics::nextOutput();
        MemoryDiagnostics::track(window, 0);
        m_windows.append(window);
        window->setScreen(screen);
        window->setColor(s_testMode || fllm_plain_greeter() ? Qt::darkGray : Qt::transparent);

        // Qt can migrate a window before screenRemoved is delivered. Delete
        // the window belonging to the removed output, not its temporary host.
        connect(qApp, &QGuiApplication::screenRemoved, window, [window, screen, diagnosticOutput](QScreen *screenRemoved) {
            if (screenRemoved == screen) {
                fllm_memory_event(1, diagnosticOutput, -1, -1);
                delete window;
                QTimer::singleShot(0, qApp, [diagnosticOutput] { fllm_memory_event(2, diagnosticOutput, -1, -1); });
            }
        });

        window->setGeometry(screen->geometry());

        if (auto layerShellWindow = LayerShellQt::Window::get(window)) {
            layerShellWindow->setScope(QStringLiteral("plasma-login-greeter"));
            layerShellWindow->setLayer(LayerShellQt::Window::LayerTop);
            layerShellWindow->setExclusiveZone(-1);
            layerShellWindow->setKeyboardInteractivity(LayerShellQt::Window::KeyboardInteractivityNone);
            layerShellWindow->setScreen(screen);
        }

        // Keep each view tied to its original output across DPMS wake and
        // temporary compositor reassignment. Never turn a migrated wallpaper
        // view into another login view on the fallback display.
        const auto restoreOutput = [this, window, screen] {
            if (!qApp->screens().contains(screen)) return;
            if (window->screen() != screen) window->setScreen(screen);
            if (auto layer = LayerShellQt::Window::get(window)) layer->setScreen(screen);
            window->setGeometry(screen->geometry());
            QMetaObject::invokeMethod(this, &LoginGreeter::updateLoginDisplay, Qt::QueuedConnection);
        };
        connect(window, &QQuickWindow::screenChanged, window, restoreOutput, Qt::QueuedConnection);
        connect(screen, &QScreen::geometryChanged, window, restoreOutput);

        window->setResizeMode(QQuickView::SizeRootObjectToView);

        window->setSource(QUrl("qrc:/qt/qml/org/kde/plasma/login/Main.qml"));
        MemoryDiagnostics::track(window->rootObject(), 1);
        fllm_memory_event(0, diagnosticOutput, PlasmaLoginSettings::getInstance().controlsTimeout(), PlasmaLoginSettings::getInstance().screenOffTimeout());
        qInfo() << "Created greeter for" << screen->name() << "QML status:" << window->status();
        // Construct QML first so GreeterState selects the initial account, but
        // do not map a system-language frame before that account is resolved.
        const auto showWhenLocalized = [this, window] {
            if (window->isVisible() || !m_keyboard->localeResolved()) return;
            qInfo() << "Showing localized greeter:" << m_engine->uiLanguage()
                    << "date locale:" << m_keyboard->dateLocale()
                    << "direction:" << QGuiApplication::layoutDirection();
            window->show();
            QMetaObject::invokeMethod(this, &LoginGreeter::updateLoginDisplay, Qt::QueuedConnection);
        };
        connect(m_keyboard, &KeyboardController::changed, window, showWhenLocalized, Qt::QueuedConnection);
        QMetaObject::invokeMethod(window, showWhenLocalized, Qt::QueuedConnection);
    }

    static bool s_testMode;
    std::shared_ptr<QQmlEngine> m_engine;
    KeyboardController *m_keyboard;
    QList<QPointer<QQuickView>> m_windows;
};

bool LoginGreeter::s_testMode = false;

void LoginGreeter::setTestModeEnabled(bool testModeEnabled)
{
    s_testMode = testModeEnabled;
}

bool LoginGreeter::testModeEnabled()
{
    return s_testMode;
}

int main(int argc, char *argv[])
{
    KLocalizedString::setApplicationDomain(QByteArrayLiteral("plasma_login"));

    QCommandLineParser parser;
    parser.addOption(QCommandLineOption(QStringLiteral("test"), QStringLiteral("Run in test mode")));
    parser.addHelpOption();

    if (fllm_plain_greeter()) qputenv("QT_QUICK_BACKEND", "software");
    QGuiApplication app(argc, argv);

    app.setQuitOnLastWindowClosed(false);

    parser.process(app);
    LoginGreeter::setTestModeEnabled(parser.isSet(QStringLiteral("test")));

    auto format = QSurfaceFormat::defaultFormat();
    format.setOption(QSurfaceFormat::ResetNotification);
    QSurfaceFormat::setDefaultFormat(format);

    QQuickWindow::setDefaultAlphaBuffer(true);
    PLASMALOGIN::GreeterProxy *authenticator = nullptr;
    if (LoginGreeter::testModeEnabled()) {
        auto *mock = new MockGreeterProxy;
        qmlRegisterSingletonInstance("org.kde.plasma.login", 0, 1, "Authenticator", mock);
        if (qEnvironmentVariableIsSet("FLLM_TEST_FAILURE")) {
            QTimer::singleShot(1500, &app, [mock, &app] {
                for (auto *window : app.allWindows()) {
                    auto *view = qobject_cast<QQuickView *>(window);
                    if (!view || !view->rootObject()) continue;
                    auto *dialog = view->rootObject()->findChild<QObject *>(QStringLiteral("loginFailureDialog"));
                    auto *details = view->rootObject()->findChild<QObject *>(QStringLiteral("loginFailureDetails"));
                    if (!dialog || !details || !dialog->property("visible").toBool()) continue;
                    // The presentation adds paragraph isolates, but the original report
                    // must remain unchanged for acknowledgement and diagnostics.
                    auto shown = details->property("text").toString();
                    shown.remove(QChar(0x2066));
                    shown.remove(QChar(0x2068));
                    shown.remove(QChar(0x2069));
                    if (shown != mock->m_failureDetails) { app.exit(2); return; }
                    const auto expectedTitle = qEnvironmentVariable("FLLM_TEST_FAILURE_TITLE");
                    if (!expectedTitle.isEmpty() && dialog->property("title").toString() != expectedTitle) { app.exit(5); return; }
                    if (qEnvironmentVariableIsSet("FLLM_TEST_FAILURE_RTL") && app.layoutDirection() != Qt::RightToLeft) { app.exit(6); return; }
                    const auto image = qEnvironmentVariable("FLLM_TEST_FAILURE_IMAGE");
                    if (!image.isEmpty()) view->grabWindow().save(image);
                    mock->dismissFailure();
                    QTimer::singleShot(1000, &app, [dialog, &app] {
                        const bool closed = !dialog->property("visible").toBool();
                        qInfo() << "Failure dialog content/dismissal test:" << closed;
                        app.exit(closed ? 0 : 3);
                    });
                    return;
                }
                qCritical() << "Failure dialog was not visible";
                app.exit(4);
            });
        }
    } else {
        qmlRegisterSingletonInstance("org.kde.plasma.login", 0, 1, "Authenticator", authenticator = new PLASMALOGIN::GreeterProxy);
    }
    qmlRegisterSingletonInstance("org.kde.plasma.login", 0, 1, "Lockout", new LockoutController(authenticator));
    auto *keyboard = new KeyboardController(authenticator);
    qmlRegisterSingletonInstance("org.kde.plasma.login", 0, 1, "Keyboard", keyboard);
    qmlRegisterSingletonInstance("org.kde.plasma.login", 0, 1, "DisplayScale", new DisplayScaleBridge(keyboard, !LoginGreeter::testModeEnabled(), &app));
    qmlRegisterSingletonInstance("org.kde.plasma.login", 0, 1, "SessionModel", new SessionModel);
    qmlRegisterSingletonInstance("org.kde.plasma.login", 0, 1, "UserModel", new UserModel);
    qmlRegisterSingletonInstance("org.kde.plasma.login", 0, 1, "SessionInfo", new SessionInfo);
    qmlRegisterSingletonInstance("org.kde.plasma.login", 0, 1, "SessionManagement", new SessionManagement());
    qmlRegisterSingletonInstance("org.kde.plasma.login", 0, 1, "Settings", &PlasmaLoginSettings::getInstance());
    qmlRegisterSingletonInstance("org.kde.plasma.login", 0, 1, "StateConfig", StateConfig::self());
    qmlRegisterSingletonInstance("org.kde.plasma.login", 0, 1, "BlurScreenBridge", new BlurScreenBridge);
    qmlRegisterType<GreeterEventFilter>("org.kde.plasma.login", 0, 1, "GreeterEventFilter");

    LoginGreeter greeter(keyboard);
    return app.exec();
}

#include "main.moc"
