// SPDX-License-Identifier: GPL-2.0-or-later
#include "core.h"
#include <QTest>
#include <memory>
class Probe:public QObject {
    Q_OBJECT
private Q_SLOTS:
    void originalCommandsAndFrozenConfiguration() {
        for (const auto &kind : {QStringLiteral("wayland"),QStringLiteral("x11"),QStringLiteral("bad")}) {
            for (const auto &sessionClass : {QStringLiteral("user"),QStringLiteral("greeter")}) {
                std::unique_ptr<FllmSessionLaunch,decltype(&fllm_session_launch_free)> plan(fllm_session_launch_new(),fllm_session_launch_free);
                const QString path=QString::fromUtf8("/session with spaces/עברית 日本語🙂");
                fllm_session_launch_path(plan.get(),rustText(path));
                const QByteArray user="original";
                const QString command="/fixed/Xsession",xhelper="/fixed/x-helper",wayland="/fixed/wayland-session";
                const FllmSessionLaunchConfiguration c{rustText(kind),rustText(sessionClass),{reinterpret_cast<const unsigned char *>(user.constData()),size_t(user.size())},nullptr,0,rustText(command),rustText(xhelper),rustText(wayland),7};
                const bool ok=fllm_session_launch_configure(plan.get(),&c);
                QCOMPARE(ok,kind!=QStringLiteral("bad"));
                if(!ok){QVERIFY(!qtText(fllm_session_launch_text(plan.get(),3)).isEmpty());continue;}
                QCOMPARE(qtText(fllm_session_launch_text(plan.get(),0)),path);
                QCOMPARE(qtText(fllm_session_launch_text(plan.get(),1)),kind=="wayland"?wayland:xhelper);
                QCOMPARE(qtText(fllm_session_launch_text(plan.get(),2)),kind=="wayland"?path:QStringLiteral("%1 \"%2\"").arg(command).arg(path));
                QCOMPARE(fllm_session_launch_value(plan.get(),1),int(kind=="wayland"&&sessionClass=="greeter"));
                QCOMPARE(fllm_session_launch_value(plan.get(),2),sessionClass=="greeter"?5000:60000);
                const QString replacement="replacement";fllm_session_launch_path(plan.get(),rustText(replacement));
                QCOMPARE(qtText(fllm_session_launch_text(plan.get(),0)),path);
                QVERIFY(!fllm_session_launch_configure(plan.get(),&c));
            }
        }
    }
};
QTEST_GUILESS_MAIN(Probe)
#include "launch.moc"
