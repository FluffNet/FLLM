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
        app.screenRemoved(screen);
        for (const auto &window : windows) if (window) ++leaked;
        for (const auto &root : roots) if (root) ++leaked;
        const auto loaders = app.findChildren<KCoreConfigSkeleton *>().size();
        const auto maps = app.findChildren<KConfigPropertyMap *>().size();
        qInfo() << "cycle" << ++cycles << "retained roots/windows" << leaked
                << "retained config loaders/maps" << loaders << maps;
        if (cycles == 30) { app.exit(leaked || loaders || maps ? 1 : 0); return; }
        app.screenAdded(screen);
    });
    timer.start(100);
    QTimer::singleShot(15000, &app, [&] { app.exit(6); });
    return app.exec();
}
