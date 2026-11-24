// SPDX-License-Identifier: GPL-2.0-or-later
// Qt ownership regression: exercise the real window/plugin glue, not PAM.
#include "wallpaperapp.h"
#include "wallpaperwindow.h"
#include <KConfigPropertyMap>
#include <KCoreConfigSkeleton>
#include <QDebug>
#include <QPointer>
#include <QQuickItem>
#include <QScreen>
#include <QTimer>
#include <QTemporaryDir>

int main(int argc, char **argv)
{
    QTemporaryDir config;
    if (!config.isValid()) return 7;
    qputenv("XDG_CONFIG_HOME", config.path().toUtf8());
    qputenv("XDG_CACHE_HOME", (config.path() + "/cache").toUtf8());
    qputenv("XDG_DATA_HOME", (config.path() + "/data").toUtf8());
    QCoreApplication::setApplicationName(QStringLiteral("plasma-login-wallpaper"));
    WallpaperApp app(argc, argv);
    auto *screen = app.primaryScreen();
    if (!screen || screen->name().isEmpty()) return 2;
    const bool migrated = qEnvironmentVariableIsSet("FLLM_TEST_MIGRATED_SCREEN");
    const bool preserveOther = qEnvironmentVariableIsSet("FLLM_TEST_KEEP_SECOND_SCREEN");
    if (preserveOther && !migrated) return 10;
    QList<QPointer<WallpaperWindow>> unaffected;
    QScreen *fallback = nullptr;
    if (migrated) {
        for (auto *candidate : app.screens()) if (candidate != screen) fallback = candidate;
        if (!fallback) return 8;
        for (auto *window : app.topLevelWindows()) {
            if (auto *view = qobject_cast<WallpaperWindow *>(window); view && window->screen() != screen) {
                if (preserveOther) unaffected.append(view);
                else delete view;
            }
        }
    }
    const int requestedCycles = qEnvironmentVariableIntValue("FLLM_TEST_CYCLES");
    const int cycleLimit = requestedCycles == 0 ? 30 : requestedCycles;
    if (cycleLimit < 1 || cycleLimit > 1000) return 9;
    int cycles = 0;
    int leaked = 0;
    QTimer timer;
    QObject::connect(&timer, &QTimer::timeout, &app, [&] {
        QList<QPointer<WallpaperWindow>> windows;
        QList<QPointer<QQuickItem>> roots;
        for (auto *window : app.topLevelWindows()) {
            auto *view = qobject_cast<WallpaperWindow *>(window);
            if (!view || view->screen() != screen) continue;
            if (!view->rootObject()) { app.exit(3); return; }
            auto *container = view->rootObject()->property("wallpaperContainer").value<QQuickItem *>();
            if (!container || container->childItems().size() != 1) { app.exit(4); return; }
            windows.append(view);
            roots.append(container->childItems().first());
        }
        if (windows.isEmpty()) { app.exit(5); return; }
        // Synthetic signal, while the platform screen remains alive: exercise
        // the production removal callback without altering a real output.
        // Model Qt migrating the window before the removal callback arrives.
        if (migrated) for (const auto &window : windows) window->setScreen(fallback);
        app.screenRemoved(screen);
        for (const auto &window : windows) if (window) ++leaked;
        for (const auto &root : roots) if (root) ++leaked;
        for (const auto &window : unaffected) if (!window || !window->rootObject()) ++leaked;
        const auto loaders = app.findChildren<KCoreConfigSkeleton *>().size();
        const auto maps = app.findChildren<KConfigPropertyMap *>().size();
        qInfo() << "cycle" << ++cycles << "retained roots/windows" << leaked
                << "retained config loaders/maps" << loaders << maps;
        if (migrated && leaked) { app.exit(1); return; }
        if (cycles == cycleLimit) { app.exit(leaked || loaders != unaffected.size() || maps != unaffected.size() ? 1 : 0); return; }
        app.screenAdded(screen);
    });
    timer.start(100);
    QTimer::singleShot(cycleLimit * 100 + 15000, &app, [&] { app.exit(6); });
    return app.exec();
}
