// SPDX-FileCopyrightText: 2026 FluffNet LLC
// SPDX-License-Identifier: GPL-2.0-or-later
#include <QtTest>
#include <QTemporaryDir>
#include <QDir>
#include <QFile>
#include <QAbstractItemModelTester>
#include "core.h"
#include "../../src/common/ConfigSources.h"
#include <memory>
#define private public
#include "../../src/frontend/settings/models/sessionmodel.h"
#undef private
class SettingsModelTest : public QObject {
    Q_OBJECT
private slots:
    void sourceDiscoveryKeepsQtOrderingAndFilters() {
        QTemporaryDir root;
        QVERIFY(root.isValid());
        for(const auto *name:{"20.conf","1.conf","A.conf","a.conf","é.conf","שלום.conf","no-extension",".hidden"}) {
            QFile file(root.filePath(QString::fromUtf8(name)));
            QVERIFY(file.open(QIODevice::WriteOnly));
            QCOMPARE(file.write("[Fixture]\nValue=1\n"), qint64(18));
        }
        QVERIFY(QDir(root.path()).mkdir("nested"));
        QVERIFY(QFile::link(root.filePath("1.conf"),root.filePath("linked.conf")));
        QVERIFY(QFile::link(root.filePath("absent"),root.filePath("broken.conf")));
        QStringList expected;
        for(const auto &file:QDir(root.path()).entryInfoList(QDir::Files|QDir::NoDotAndDotDot,QDir::LocaleAware))
            expected.append(file.absoluteFilePath());
        QCOMPARE(configurationSources(root.path()),expected);
        QCOMPARE(configurationSources(root.path()+"/nested/.."),expected);
        QVERIFY(configurationSources(root.filePath("absent")).isEmpty());
        QVERIFY(configurationSources(QString()).isEmpty());
    }
    void retainedPrecedenceLabelsAndRepeatedRebuild() {
        QTemporaryDir root;
        QVERIFY(root.isValid());
        for (const auto *dir : {"local","system","wayland"}) QVERIFY(QDir(root.path()).mkdir(dir));
        auto write = [&](const QString &path,const QString &name) {
            QFile file(root.filePath(path));
            QVERIFY(file.open(QIODevice::WriteOnly));
            QVERIFY(file.write(("[Desktop Entry]\nType=Application\nName="+name+"\nComment=fixture only\nExec=/bin/false\n").toUtf8())>0);
        };
        write("local/plasma.desktop","Plasma");write("system/plasma.desktop","Shadowed");write("wayland/plasma.desktop","Plasma");
        write("wayland/aaa.desktop","Desktop");write("wayland/bbb.desktop","Desktop");write("wayland/ccc.desktop","Desktop");
        SessionModel model;
        QAbstractItemModelTester tester(&model,QAbstractItemModelTester::FailureReportingMode::QtTest);
        for (int cycle=0;cycle<100;++cycle) {
            model.populate({root.filePath("local"),root.filePath("system")},{root.filePath("wayland")});
            QCOMPARE(model.rowCount(),5);
            QCOMPARE(model.data(model.index(0),SessionModel::TypeRole).toInt(),1);
            QCOMPARE(model.data(model.index(1),SessionModel::TypeRole).toInt(),0);
            QCOMPARE(model.data(model.index(0)).toString(),QStringLiteral("Plasma (Wayland)"));
            QCOMPARE(model.data(model.index(1)).toString(),QStringLiteral("Plasma (X11)"));
            QSet<QString> labels;
            for(int i=2;i<5;++i) labels.insert(model.data(model.index(i)).toString());
            QCOMPARE(labels.size(),3);
            QVERIFY(labels.contains("Desktop (3)"));
            QCOMPARE(model.indexOfData("Shadowed",SessionModel::DisplayNameRole),-1);
            QCOMPARE(model.indexOfData("ccc.desktop",SessionModel::FileNameRole),4);
            model.populate({},{});QCOMPARE(model.rowCount(),0);
        }
    }
};
QTEST_GUILESS_MAIN(SettingsModelTest)
#include "probe.moc"
