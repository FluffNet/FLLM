// SPDX-FileCopyrightText: 2026 FluffNet LLC
// SPDX-License-Identifier: GPL-2.0-or-later
#include "FileText.h"
#include <QDBusUnixFileDescriptor>
#include <QFile>
#include <QTemporaryDir>
#include <QTest>
#include <memory>
class Probe:public QObject {
    Q_OBJECT
private slots:
    void originalTextEncodingAndNewlines() {
        QTemporaryDir directory;QVERIFY(directory.isValid());
        for(auto encoding:{QStringConverter::Utf8,QStringConverter::Utf16LE,QStringConverter::Utf16BE,QStringConverter::Utf32LE,QStringConverter::Utf32BE}) {
            const auto path=directory.filePath(QStringLiteral("config"));
            QFile output(path);QVERIFY(output.open(QIODevice::WriteOnly));
            QTextStream writer(&output);writer.setEncoding(encoding);writer.setGenerateByteOrderMark(true);
            writer<<QString::fromUtf8("Name=תמונה 🐱\r\nValue=1\r\n");writer.flush();output.close();
            QFile original(path);QVERIFY(original.open(QIODevice::ReadOnly|QIODevice::Text));QTextStream reader(&original);const auto expected=reader.readAll();
            std::unique_ptr<FllmSettingsContent,decltype(&fllm_settings_content_free)> value(fllm_settings_content_new(rustText(path)),fllm_settings_content_free);
            QVERIFY(!fllm_settings_content_error(value.get()).len);QCOMPARE(FllmFileText::text(value.get()),expected);
        }
    }
    void originalDescriptorSurvivesAdapterAndPathReplacement() {
        QTemporaryDir directory;QVERIFY(directory.isValid());const auto path=directory.filePath(QStringLiteral("wallpaper.png"));
        QFile file(path);QVERIFY(file.open(QIODevice::WriteOnly));QCOMPARE(file.write("original"),8);file.close();
        QDBusUnixFileDescriptor transferred;
        {
            std::unique_ptr<FllmSettingsSources,decltype(&fllm_settings_sources_free)> source(fllm_settings_sources_new(rustText(path)),fllm_settings_sources_free);
            QCOMPARE(fllm_settings_sources_count(source.get()),size_t(1));
            QVERIFY(!fllm_settings_sources_error(source.get()).len);
            QCOMPARE(qtText(fllm_settings_sources_name(source.get(),0)),QStringLiteral("wallpaper.png"));
            transferred=QDBusUnixFileDescriptor(fllm_settings_sources_descriptor(source.get(),0));
        }
        QVERIFY(transferred.isValid());QVERIFY(QFile::rename(path,path+QStringLiteral(".old")));
        QVERIFY(file.open(QIODevice::WriteOnly));QCOMPARE(file.write("replacement"),11);file.close();
        QFile retained;QVERIFY(retained.open(transferred.fileDescriptor(),QIODevice::ReadOnly));QCOMPARE(retained.readAll(),QByteArray("original"));
    }
};
QTEST_GUILESS_MAIN(Probe)
#include "probe.moc"
