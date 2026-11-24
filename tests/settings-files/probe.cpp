// SPDX-License-Identifier: GPL-2.0-or-later
#include "plasmaloginauthhelper.h"
#include "core.h"
#include "config.h"
#include <QTest>
#include <QTemporaryFile>
#include <QDBusUnixFileDescriptor>
#include <fcntl.h>
#include <unistd.h>

namespace {
uint32_t operation;
QString path;
QByteArray config;
QMap<QString,QByteArray> files;
QMap<QString,QByteArray> images;
bool success = true;
QByteArray copy(FllmBytes bytes) { return QByteArray(reinterpret_cast<const char *>(bytes.data),qsizetype(bytes.len)); }
}
// Tests the real Qt/KAuth argument bridge. This substitute is only linked into
// this fixture, which performs no authorization or privileged mutation.
extern "C" bool fllm_settings_apply(uint32_t op,FllmText p,FllmBytes c,const FllmConfigEntry *e,size_t n,const FllmWallpaperEntry *w,size_t count)
{
    operation=op; path=qtText(p); config=copy(c); files.clear(); images.clear();
    for (size_t i=0;i<n;++i) files.insert(qtText(e[i].name),copy(e[i].content));
    for (size_t i=0;i<count;++i) {
        char data[256]{};
        const auto size=pread(w[i].descriptor,data,sizeof(data),0);
        images.insert(qtText(w[i].name),size < 0 ? QByteArray("invalid") : QByteArray(data,size));
    }
    return success;
}
class Probe : public QObject {
    Q_OBJECT
private Q_SLOTS:
    void synchronizationAndErrors() {
        PlasmaLoginAuthHelper helper;
        QVariantMap args{{"kdeglobals",QString::fromUtf8("עברית 日本語🙂")},{"fontconfig/fonts.conf",QString("fonts")}};
        success=true;
        QVERIFY(helper.sync(args).succeeded());
        QCOMPARE(operation,0u); QVERIFY(path.isEmpty()); QVERIFY(config.isEmpty());
        QCOMPARE(files.size(),2); QCOMPARE(files.value("kdeglobals"),QString::fromUtf8("עברית 日本語🙂").toUtf8());
        QCOMPARE(files.value("fontconfig/fonts.conf"),QByteArray("fonts"));
        success=false; QVERIFY(!helper.sync(args).succeeded());
        success=true; QVERIFY(helper.reset({}).succeeded());
        QCOMPARE(operation,1u); QVERIFY(files.isEmpty()); QVERIFY(images.isEmpty());
    }
    void fixedPathOriginalDescriptorsAndInvalidDescriptor() {
        PlasmaLoginAuthHelper helper;
        QTemporaryFile file; QVERIFY(file.open()); QVERIFY(file.write("original")>0); QVERIFY(file.flush());
        const auto position=file.pos();
        const QString name=QString::fromUtf8("package/תמונה.png");
        QVariantMap args{{"config",QString::fromUtf8("[General]\nName=עברית")},{"wallpapers",QStringList{name}},
                         {"_fd_"+name,QVariant::fromValue(QDBusUnixFileDescriptor(file.handle()))},
                         {"path",QString("/untrusted/caller/path")}};
        success=true; QVERIFY(helper.save(args).succeeded());
        QCOMPARE(operation,2u); QCOMPARE(path,QString::fromUtf8(PLASMALOGIN_CONFIG_FILE));
        QCOMPARE(config,args.value("config").toString().toUtf8());
        QCOMPARE(images.value(name),QByteArray("original"));
        QCOMPARE(file.pos(),position); QVERIFY(fcntl(file.handle(),F_GETFD)>=0);
        args.remove("_fd_"+name); QVERIFY(helper.save(args).succeeded());
        QCOMPARE(images.value(name),QByteArray("invalid")); // Rust owns refusal.
        success=false; QVERIFY(!helper.save(args).succeeded());
    }
};
QTEST_GUILESS_MAIN(Probe)
#include "probe.moc"
