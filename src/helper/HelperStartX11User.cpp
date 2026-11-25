// SPDX-FileCopyrightText: 2021 Aleix Pol Gonzalez <aleixpol@kde.org>
// SPDX-FileCopyrightText: 2026 FluffNet LLC
// SPDX-License-Identifier: GPL-2.0-or-later
// Qt/KDE event and configuration adapter for the original rootless-X11 helper.
#include "MessageHandler.h"
#include "xorguserhelper.h"
#include <KSignalHandler>
#include <QCoreApplication>
#include <QTextStream>
#include <QTimer>
#include <signal.h>
void X11UserHelperMessageHandler(QtMsgType type,const QMessageLogContext &context,const QString &message) {
    PLASMALOGIN::messageHandler(type,context,message,QStringLiteral("X11UserHelper: "));
}
int main(int argc,char **argv) {
    qInstallMessageHandler(X11UserHelperMessageHandler);
    QCoreApplication app(argc,argv);
    if (argc!=2) { QTextStream(stderr)<<"Wrong number of arguments\n";return 33; }
    PLASMALOGIN::XOrgUserHelper helper;
    const auto signalHandler=KSignalHandler::self();
    signalHandler->watchSignal(SIGTERM);
    signalHandler->watchSignal(SIGHUP);
    QObject::connect(signalHandler,&KSignalHandler::signalReceived,&helper,[&helper](int signal) {
        if(signal==SIGTERM||signal==SIGHUP) helper.stop();
    });
    QObject::connect(&helper,&PLASMALOGIN::XOrgUserHelper::finished,&app,&QCoreApplication::exit);
    helper.start(app.arguments()[1]);
    return app.exec();
}
