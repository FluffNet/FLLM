// SPDX-FileCopyrightText: 2026 FluffNet LLC
// SPDX-License-Identifier: GPL-2.0-or-later
// Private-compositor fixture only. This executable is never installed.
#include "inputmethod_p.h"
#include "inputplugin.h"
#include <QGuiApplication>
#include <QPointer>
#include <QTextStream>
#include <KSignalHandler>
#include <csignal>

int main(int argc, char **argv)
{
    QGuiApplication app(argc, argv);
    app.setQuitOnLastWindowClosed(false);
    KSignalHandler::self()->watchSignal(SIGTERM);
    QObject::connect(KSignalHandler::self(), &KSignalHandler::signalReceived, &app, &QCoreApplication::quit);
    InputMethod method;
    QPointer<InputPlugin> plugin = new InputPlugin(&method);
    const bool drop = app.arguments().contains(QStringLiteral("drop"));
    QObject::connect(plugin, &InputPlugin::contextChanged, &app, [&] {
        for (int i = 0; i < 1000; ++i) plugin->setGrabbing(true);
    });
    QObject::connect(plugin, &InputPlugin::keyPressed, &app, [&](QKeyEvent *) {
        QTextStream(stdout) << "PRESS\n" << Qt::flush;
        if (drop) {
            delete plugin.data();
            QTextStream(stdout) << "DROPPED\n" << Qt::flush;
        }
    });
    plugin->setGrabbing(true);
    const int result = app.exec();
    delete plugin.data();
    return result;
}
