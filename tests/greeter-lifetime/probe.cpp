// SPDX-License-Identifier: GPL-2.0-or-later
// Test-only Qt glue: exercise the actual greeter's queued display activation.
#include <QGuiApplication>
#include <QQuickView>
#include <QQuickItem>
#include <QQmlExpression>
#include <QQmlEngine>
#include <QTimer>
#include <QFileInfo>
#include <QPointer>
#include <cstdio>
#include <atomic>
#include <algorithm>

static std::atomic<bool> delayedError = false;
static bool active(QQuickView *view)
{
    if (!view || !view->rootObject()) return false;
    auto *root = view->rootObject();
    QQmlExpression expression(qmlContext(root), root,
        QStringLiteral("PlasmaLogin.GreeterState.activeWindow === root.Window.window"));
    const auto result = expression.evaluate();
    if (expression.hasError()) fprintf(stderr, "%s\n", qPrintable(expression.error().toString()));
    return !expression.hasError() && result.toBool();
}
static void start()
{
    QTimer::singleShot(2000, [] {
        auto *app = qobject_cast<QGuiApplication *>(QCoreApplication::instance());
        if (!app || !app->arguments().contains(QStringLiteral("--test"))
            || QFileInfo(app->applicationFilePath()).fileName() != QStringLiteral("plasma-login-greeter")) return;
        const auto previous = qInstallMessageHandler([](QtMsgType, const QMessageLogContext &, const QString &message) {
            if (message.contains(QStringLiteral("delayed function evaluation"))) delayedError = true;
            fprintf(stderr, "%s\n", qPrintable(message));
        });
        QList<QPointer<QQuickView>> views;
        for (auto *window : app->allWindows()) {
            if (auto *view = qobject_cast<QQuickView *>(window); view && view->rootObject()) {
                views.append(view);
                view->rootObject()->setProperty("loginDisplay", false);
            }
        }
        if (views.size() < 2) { qInstallMessageHandler(previous); app->exit(2); return; }
        views[0]->rootObject()->setProperty("loginDisplay", true);
        QTimer::singleShot(100, app, [views, previous, app] {
            if (!active(views[0])) { qInstallMessageHandler(previous); app->exit(3); return; }
            // Queue activation for the old selection, then change selection
            // before that queued work can execute.
            views[0]->rootObject()->setProperty("loginDisplay", false);
            views[0]->rootObject()->setProperty("loginDisplay", true);
            views[0]->rootObject()->setProperty("loginDisplay", false);
            views[1]->rootObject()->setProperty("loginDisplay", true);
            QTimer::singleShot(100, app, [views, previous, app] {
                if (!active(views[1]) || active(views[0])) { qInstallMessageHandler(previous); app->exit(4); return; }
                if (qEnvironmentVariableIsSet("FLLM_TEST_GREETER_LIVE_EXIT")) {
                    fprintf(stderr, "greeter live-window exit: views=%lld\n", static_cast<long long>(views.size()));
                    qInstallMessageHandler(previous);
                    app->exit(0);
                    return;
                }
                int removed = 0;
                QList<QPointer<QQuickItem>> buttonVisuals;
                for (const auto &view : views) {
                    if (!view || !view->rootObject()) { qInstallMessageHandler(previous); app->exit(5); return; }
                    auto *root = view->rootObject();
                    QQmlExpression buttonContent(qmlContext(root), root,
                        QStringLiteral("failureDialog.standardButton(QQC2.Dialog.Close).contentItem"));
                    auto *content = qobject_cast<QQuickItem *>(buttonContent.evaluate().value<QObject *>());
                    if (!content || content->childItems().isEmpty()) {
                        qInstallMessageHandler(previous); app->exit(6); return;
                    }
                    for (auto *item : content->childItems()) buttonVisuals.append(item);
                    view->rootObject()->setProperty("loginDisplay", false);
                    view->rootObject()->setProperty("loginDisplay", true);
                    delete view;
                    ++removed;
                }
                QTimer::singleShot(100, app, [previous, removed, buttonVisuals] {
                    const auto retained = std::count_if(buttonVisuals.cbegin(), buttonVisuals.cend(), [](const auto &item) { return !item.isNull(); });
                    fprintf(stderr, "Close button visuals: observed=%lld retained=%lld\n", static_cast<long long>(buttonVisuals.size()), static_cast<long long>(retained));
                    fprintf(stderr, "greeter activation/selection/teardown: views=%d delayed_error=%d\n", removed, int(delayedError.load()));
                    qInstallMessageHandler(previous);
                    QCoreApplication::exit(retained ? 7 : (delayedError.load() ? 1 : 0));
                });
            });
        });
    });
}
Q_COREAPP_STARTUP_FUNCTION(start)
