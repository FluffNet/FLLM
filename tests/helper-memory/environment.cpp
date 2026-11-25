// SPDX-FileCopyrightText: 2026 FluffNet LLC
// SPDX-License-Identifier: GPL-2.0-or-later
#include <QtTest>
#include "../../src/common/SessionEnvironment.h"
#include "../../src/auth/AuthMessages.h"
#include "../../src/common/Identity.h"
#include <unistd.h>
using namespace PLASMALOGIN;
class EnvironmentTest : public QObject {
    Q_OBJECT
private slots:
    void selectedUserLaunchKeepsExactOriginalEnvironment() {
        const QString path="/usr/bin",seatPath="/seat/0",sessionPath="/session/42",desktop="plasma",kind="wayland",seat="seat0";
        for(const auto &names:{QString(),QString("KDE:Plasma")}) for(int vt:{-1,0,7}) {
            const FllmUserLaunch c{rustText(path),rustText(seatPath),rustText(sessionPath),rustText(desktop),rustText(names),rustText(kind),rustText(seat),vt};
            QProcessEnvironment previous; previous.insert("UNRELATED","not-inherited");
            SessionEnvironment actual(previous); fllm_user_launch_environment(actual.state(),&c);
            QProcessEnvironment expected;
            expected.insert("PATH",path); expected.insert("XDG_SEAT_PATH",seatPath); expected.insert("XDG_SESSION_PATH",sessionPath);
            expected.insert("DESKTOP_SESSION",desktop); expected.insert("XDG_SESSION_TYPE",kind); expected.insert("XDG_SEAT",seat);
            expected.insert("XDG_SESSION_DESKTOP",names); expected.insert("XDG_SESSION_CLASS","user");
            if(!names.isEmpty())expected.insert("XDG_CURRENT_DESKTOP",names);
            if(vt>0)expected.insert("XDG_VTNR",QString::number(vt));
            QCOMPARE(actual.toQt(),expected);
        }
    }
    void startupFiltersMatchOriginalQtPolicy() {
        const QStringList names={QStringLiteral("_"),QStringLiteral("SHELL"),QStringLiteral("SHLVL"),QStringLiteral("SHLVL2"),QStringLiteral("SHLV"),QStringLiteral("SNAP"),QStringLiteral("SNAP_NAME"),QStringLiteral("SNAPPY"),QStringLiteral("DISPLAY"),QStringLiteral("XAUTHORITY"),QStringLiteral("WAYLAND_DISPLAY"),QStringLiteral("WAYLAND_SOCKET"),QStringLiteral("XDG_RUNTIME_DIR"),QStringLiteral("XDG_"),QStringLiteral("XDG"),QStringLiteral("PAM_KWALLET5_LOGIN"),QStringLiteral("LANG"),QStringLiteral("עברית")};
        QProcessEnvironment original,expected;
        for(const auto &key:names){original.insert(key,QStringLiteral("שלום=日本語🙂"));}
        expected=original;
        for(const auto &key:names)if(key==QStringLiteral("_")||key==QStringLiteral("SHELL")||key.startsWith(QStringLiteral("SHLVL"))||key==QStringLiteral("SNAP")||key.startsWith(QStringLiteral("SNAP_")))expected.remove(key);
        SessionEnvironment actual(original);fllm_startup_filter(actual.state());QCOMPARE(actual.toQt(),expected);
        for(const auto &key:names){
            SessionEnvironment missing(QProcessEnvironment{});
            const bool session=key==QStringLiteral("DISPLAY")||key==QStringLiteral("XAUTHORITY")||key==QStringLiteral("WAYLAND_DISPLAY")||key==QStringLiteral("WAYLAND_SOCKET")||key.startsWith(QStringLiteral("XDG_"));
            QCOMPARE(fllm_startup_drop(missing.state(),rustText(key)),session);
            QCOMPARE(fllm_startup_drop(actual.state(),rustText(key)),false);
        }
    }
    void originalItemPolicyAndQtConversion() {
        for (const auto &vt : {QString(), QStringLiteral("7"), QStringLiteral(" -2 "), QStringLiteral("bad"), QStringLiteral("2147483648")}) {
            for (const auto &type : {QStringLiteral("wayland"), QStringLiteral("x11")}) {
                for (const auto &kind : {QStringLiteral("user"), QStringLiteral("greeter")}) {
                    QProcessEnvironment original;
                    original.insert(QStringLiteral("XDG_SESSION_TYPE"), type);
                    original.insert(QStringLiteral("XDG_SESSION_CLASS"), kind);
                    original.insert(QStringLiteral("DISPLAY"), QStringLiteral(":2"));
                    if (!vt.isNull()) original.insert(QStringLiteral("XDG_VTNR"), vt);
                    original.insert(QStringLiteral("UNICODE"), QStringLiteral("שלום日本語🙂"));
                    SessionEnvironment environment(original);
                    QCOMPARE(environment.toQt(), original);
                    QCOMPARE(environment.item(0), vt.isNull() ? QString() : QStringLiteral("/dev/tty%1").arg(vt.toInt()));
                    QCOMPARE(environment.item(1), type == QLatin1String("x11") && kind == QLatin1String("user") ? QStringLiteral(":2") : QString());
                }
            }
        }
    }
    void mergesOriginalPamEnvironmentAndCanonicalIdentity() {
        const Identity user{uint32_t(getuid())}; QVERIFY(user);
        QProcessEnvironment original;
        original.insert(QStringLiteral("XDG_SESSION_CLASS"), QStringLiteral("greeter"));
        original.insert(QStringLiteral("HOME"), QStringLiteral("stale"));
        SessionEnvironment environment(original);
        QProcessEnvironment pam;
        pam.insert(QStringLiteral("PAM_KWALLET5_LOGIN"), QStringLiteral("fixture-path-only"));
        pam.insert(QStringLiteral("HOME"), QStringLiteral("module-home"));
        environment.merge(pam);
        environment.finish(user.text(0));
        const auto result = environment.toQt();
        QCOMPARE(result.value(QStringLiteral("HOME")), user.text(1));
        QCOMPARE(result.value(QStringLiteral("PWD")), user.text(1));
        QCOMPARE(result.value(QStringLiteral("SHELL")), user.text(2));
        QCOMPARE(result.value(QStringLiteral("USER")), user.text(0));
        QCOMPARE(result.value(QStringLiteral("LOGNAME")), user.text(0));
        QCOMPARE(result.value(QStringLiteral("PAM_KWALLET5_LOGIN")), QStringLiteral("fixture-path-only"));
        QCOMPARE(result.value(QStringLiteral("QT_NO_XDG_DESKTOP_PORTAL")), QStringLiteral("1"));
    }
    void malformedEnvironmentDoesNotReplaceOriginalReply() {
        for (const auto &entry : {QStringLiteral("BAD"), QStringLiteral("=value"), QStringLiteral("NAME=x\0y")}) {
            QByteArray bytes; QDataStream write(&bytes, QIODevice::WriteOnly);
            write << AUTHENTICATED << QStringList{entry};
            QDataStream read(bytes); Msg opcode = MSG_UNKNOWN;
            QProcessEnvironment value; value.insert(QStringLiteral("ORIGINAL"), QStringLiteral("kept"));
            read >> opcode >> value;
            QVERIFY(!fllm_helper_reply(AUTHENTICATED, opcode, read.status() == QDataStream::Ok, read.atEnd()));
            QCOMPARE(value.value(QStringLiteral("ORIGINAL")), QStringLiteral("kept"));
        }
        QProcessEnvironment original; original.insert(QStringLiteral("VALUE"), QStringLiteral("more=values🙂"));
        QByteArray bytes; QDataStream write(&bytes, QIODevice::WriteOnly); write << AUTHENTICATED << original;
        for (int removed = 0; removed < bytes.size(); ++removed) {
            QDataStream read(bytes.first(removed)); Msg opcode = MSG_UNKNOWN; QProcessEnvironment value;
            read >> opcode >> value;
            QVERIFY(!fllm_helper_reply(AUTHENTICATED, opcode, read.status() == QDataStream::Ok, read.atEnd()));
        }
        QDataStream read(bytes); Msg opcode = MSG_UNKNOWN; QProcessEnvironment value;
        read >> opcode >> value;
        QVERIFY(fllm_helper_reply(AUTHENTICATED, opcode, read.status() == QDataStream::Ok, read.atEnd()));
        QCOMPARE(value, original);
        bytes.append('x'); QDataStream trailing(bytes); trailing >> opcode >> value;
        QVERIFY(!fllm_helper_reply(AUTHENTICATED, opcode, trailing.status() == QDataStream::Ok, trailing.atEnd()));
    }
};
QTEST_GUILESS_MAIN(EnvironmentTest)
#include "environment.moc"
