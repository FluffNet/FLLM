// SPDX-FileCopyrightText: 2026 FluffNet LLC
// SPDX-License-Identifier: GPL-2.0-or-later
#include <QtTest>
#include <QBuffer>
#include <QLocalSocket>
#include <QLocalServer>
#include <QTemporaryDir>
#include <thread>
#include <cstring>
#include <memory>
#include <limits>
#include "../../src/common/SafeDataStream.h"

// Exercise QIODevice's real short-read/write contracts with unchanged Qt payloads.
class FragmentDevice : public QIODevice {
public:
    QByteArray input,output;
    qint64 cursor=0,fragment=1;
    FragmentDevice(QByteArray bytes,qint64 size):input(bytes),fragment(size){open(QIODevice::ReadWrite|QIODevice::Unbuffered);}
    bool isSequential() const override{return true;}
    qint64 bytesAvailable() const override{return input.size()-cursor;}
    bool waitForReadyRead(int) override{return bytesAvailable()>0;}
    bool waitForBytesWritten(int) override{return true;}
protected:
    qint64 readData(char *data,qint64 maximum) override {
        const auto count=std::min({maximum,fragment,qint64(input.size())-cursor});
        if(count>0)std::memcpy(data,input.constData()+cursor,size_t(count));cursor+=count;return count;
    }
    qint64 writeData(const char *data,qint64 count) override{count=std::min(count,fragment);output.append(data,count);return count;}
};
class HelperFramingTest : public QObject {
    Q_OBJECT
private:
    QByteArray payload() {QByteArray bytes;QDataStream stream(&bytes,QIODevice::WriteOnly);stream<<qint32(4)<<QStringLiteral("dummy-only")<<QByteArray("fixture reply");return bytes;}
    QByteArray frame(QByteArray body){const qint64 length=body.size();return QByteArray(reinterpret_cast<const char *>(&length),8)+body;}
private slots:
    void fragmentsAndAdjacentFramesKeepWireBytes() {
        const auto body=payload(),wire=frame(body);
        for (int size=1;size<=12;++size) {
            FragmentDevice input(wire+wire,size);PLASMALOGIN::SafeDataStream reader(&input);
            for(int i=0;i<2;++i) {
                reader.receive();QCOMPARE(reader.status(),QDataStream::Ok);
                qint32 opcode=0;QString text;QByteArray response;reader>>opcode>>text>>response;
                QCOMPARE(opcode,4);QCOMPARE(text,QStringLiteral("dummy-only"));QCOMPARE(response,QByteArray("fixture reply"));
            }
            FragmentDevice output({},size);PLASMALOGIN::SafeDataStream writer(&output);
            writer<<qint32(4)<<QStringLiteral("dummy-only")<<QByteArray("fixture reply");writer.send();
            QCOMPARE(writer.status(),QDataStream::Ok);QCOMPARE(output.output,wire);
        }
    }
    void eofInEveryHeaderOrBodyPositionRefuses() {
        const auto wire=frame(payload());
        for(int end=0;end<wire.size();++end) {
            FragmentDevice input(wire.first(end),3);PLASMALOGIN::SafeDataStream reader(&input);
            reader.receive();QCOMPARE(reader.status(),QDataStream::ReadPastEnd);
        }
        for(qint64 length:{qint64(-1),qint64(16777217),std::numeric_limits<qint64>::max()}) {
            FragmentDevice input(QByteArray(reinterpret_cast<const char *>(&length),8),1);PLASMALOGIN::SafeDataStream reader(&input);
            reader.receive();QCOMPARE(reader.status(),QDataStream::ReadCorruptData);
        }
    }
    void originalSocketCloseDuringPartialFrameDoesNotHang() {
        QTemporaryDir dir;QLocalServer server;const auto name=dir.filePath("private-helper");QVERIFY(server.listen(name));
        const auto bytes=frame(payload());
        std::jthread sender([name,bytes]{QLocalSocket socket;socket.connectToServer(name);if(!socket.waitForConnected(2000))return;
            for(int i=0;i<11;++i){socket.write(bytes.mid(i,1));socket.waitForBytesWritten(2000);std::this_thread::sleep_for(std::chrono::milliseconds(1));}
            socket.disconnectFromServer();if(socket.state()!=QLocalSocket::UnconnectedState)socket.waitForDisconnected(2000);
        });
        QVERIFY(server.waitForNewConnection(2000));std::unique_ptr<QLocalSocket> peer(server.nextPendingConnection());QVERIFY(peer);
        PLASMALOGIN::SafeDataStream reader(peer.get());QElapsedTimer timer;timer.start();reader.receive();
        QCOMPARE(reader.status(),QDataStream::ReadPastEnd);QVERIFY(timer.elapsed()<2000);
    }
};
QTEST_GUILESS_MAIN(HelperFramingTest)
#include "framing.moc"
