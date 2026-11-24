// SPDX-FileCopyrightText: 2026 FluffNet LLC
// SPDX-License-Identifier: GPL-2.0-or-later
#include <QtTest>
#include <QDir>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QTemporaryDir>
#include "logging.h"
#include "../src/overlay/diacriticsdataloader.h"
Q_LOGGING_CATEGORY(PlasmaKeyboard,"fllm.test.diacritics")
class DiacriticsDataTest : public QObject {
    Q_OBJECT
private slots:
    void packagedTablesRemainByteExact() {
        const QDir directory(QStringLiteral(DIACRITICS_SOURCE_DIR));
        const auto files=directory.entryList({"*.json"},QDir::Files);
        QVERIFY(files.size()>20);
        for (const auto &name : files) {
            QFile file(directory.filePath(name));QVERIFY(file.open(QIODevice::ReadOnly));
            const auto bytes=file.readAll();
            const auto original=QJsonDocument::fromJson(bytes).object()["map"].toObject();
            auto map=DiacriticsDataLoader::parseJsonContent(bytes,name);
            QCOMPARE(fllm_diacritics_size(map.get()),size_t(original.size()));
            for(auto it=original.constBegin();it!=original.constEnd();++it) {
                const auto key=it.key().at(0).unicode();const auto candidates=it.value().toArray();
                QCOMPARE(fllm_diacritics_count(map.get(),key),size_t(candidates.size()));
                for(int i=0;i<candidates.size();++i) QCOMPARE(qtText(fllm_diacritics_at(map.get(),key,size_t(i))),candidates[i].toString());
            }
        }
    }
    void rejectedRowsAndBoundedRead() {
        auto map=DiacriticsDataLoader::parseJsonContent(R"({"version":1,"map":{"a":["á","","\n",3],"xx":["á"]}})","dummy");
        QCOMPARE(fllm_diacritics_size(map.get()),size_t(1));QCOMPARE(fllm_diacritics_count(map.get(),'a'),size_t(1));
        for (const auto &bytes : {QByteArray("broken"),QByteArray(R"({"version":2,"map":{"a":["á"]}})"),QByteArray(1048577,' ')}) {
            auto rejected=DiacriticsDataLoader::parseJsonContent(bytes,"dummy");QCOMPARE(fllm_diacritics_size(rejected.get()),size_t(0));
        }
    }
};
QTEST_GUILESS_MAIN(DiacriticsDataTest)
#include "diacriticsdata.moc"
