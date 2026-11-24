// SPDX-License-Identifier: GPL-2.0-or-later
// Test-only Qt glue: destroy actual greeter views before queued QML work runs.
#include <QGuiApplication>
#include <QQuickView>
#include <QQuickItem>
#include <QTimer>
#include <QFileInfo>
#include <cstdio>
#include <atomic>

static std::atomic<bool> delayedError = false;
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
        int removed = 0;
        for (auto *window : app->allWindows()) {
            if (auto *view = qobject_cast<QQuickView *>(window)) {
                if (auto *root = view->rootObject()) {
                    root->setProperty("loginDisplay", false);
                    root->setProperty("loginDisplay", true);
                    delete view;
                    ++removed;
                }
            }
        }
        QTimer::singleShot(100, app, [previous, removed] {
            const int result = !removed ? 2 : delayedError.load() ? 1 : 0;
            fprintf(stderr, "greeter queued teardown: views=%d delayed_error=%d\n", removed, int(delayedError.load()));
            qInstallMessageHandler(previous);
            QCoreApplication::exit(result);
        });
    });
}
Q_COREAPP_STARTUP_FUNCTION(start)
