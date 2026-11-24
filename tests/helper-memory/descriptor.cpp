// SPDX-FileCopyrightText: 2026 FluffNet LLC
// SPDX-License-Identifier: GPL-2.0-or-later
#include <QtTest>
#include <QTemporaryFile>
#include <fcntl.h>
#include <poll.h>
#include <unistd.h>
#include "../../src/common/filedescriptor.h"
using PLASMALOGIN::FileDescriptor;
static_assert(POLLIN==1 && POLLERR==8 && POLLHUP==16 && POLLNVAL==32);
class DescriptorTest:public QObject {
    Q_OBJECT
private slots:
    void originalOpenDescriptionAndCloexecSurviveMoveDuplicateAndTake() {
        QTemporaryFile file;QVERIFY(file.open());QCOMPARE(file.write("fixture-only"),12);QVERIFY(file.flush());
        FileDescriptor original(fcntl(file.handle(),F_DUPFD_CLOEXEC,0));QVERIFY(original);QCOMPARE(lseek(original.get(),0,SEEK_SET),off_t(0));
        auto alias=original.duplicate();QVERIFY(alias);QVERIFY(alias.get()!=original.get());QVERIFY(fcntl(alias.get(),F_GETFD)&FD_CLOEXEC);
        char first[4];QCOMPARE(::read(alias.get(),first,4),ssize_t(4));QCOMPARE(QByteArray(first,4),QByteArray("fixt"));
        QCOMPARE(lseek(original.get(),0,SEEK_CUR),off_t(4));
        const auto fd=original.get();FileDescriptor moved(std::move(original));QVERIFY(!original);QCOMPARE(moved.get(),fd);
        auto &same=moved;moved=std::move(same);QCOMPARE(moved.get(),fd);
        original=std::move(moved);QVERIFY(original);QVERIFY(!moved);
        const int taken=original.take();QCOMPARE(taken,fd);QVERIFY(!original);QCOMPARE(original.take(),-1);
        original.reset();QVERIFY(fcntl(taken,F_GETFD)>=0);QCOMPARE(::close(taken),0);
        QCOMPARE(lseek(alias.get(),0,SEEK_CUR),off_t(4));
    }
    void invalidOwnershipStaysEmpty() {
        FileDescriptor empty;QVERIFY(!empty);QCOMPARE(empty.get(),-1);QVERIFY(!empty.duplicate());QCOMPARE(empty.take(),-1);
        empty.reset();FileDescriptor invalid(-1);QVERIFY(!invalid);
    }
};
QTEST_GUILESS_MAIN(DescriptorTest)
#include "descriptor.moc"
