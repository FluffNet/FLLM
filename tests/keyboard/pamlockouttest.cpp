// SPDX-FileCopyrightText: 2026 FluffNet LLC
// SPDX-License-Identifier: GPL-2.0-or-later
#include <QtTest>
#include <QDateTime>
#include <QTemporaryDir>
#include <QFile>
#include <pwd.h>
#include <unistd.h>
#include <security/pam_appl.h>
#include "../../src/daemon/UserLockout.h"
#include <cstring>

class PamLockoutTest : public QObject {
    Q_OBJECT
private slots:
    void compareWithPam() {
        if (geteuid() != 0) QSKIP("Run as root to test the privileged reader against PAM with private fixtures.");
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        auto write = [](const QString &path, const QByteArray &data) {
            QFile file(path);
            if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) return false;
            return file.write(data) == data.size();
        };
        // Use the existing unprivileged account only as an identity. Every PAM
        // policy and failure record is private to this temporary directory.
        const QString user = qEnvironmentVariable("SUDO_USER");
        QVERIFY(!user.isEmpty() && user != "root");
        const auto *account = getpwnam(user.toLocal8Bit().constData());
        QVERIFY(account);
        const auto uid = account->pw_uid;
        const auto config = dir.path() + "/faillock.conf";
        const auto service = dir.path() + "/plasmalogin";
        const auto tally = dir.path() + '/' + user;
        auto configure = [&](int seconds, const QByteArray &overrideOptions = QByteArray()) {
            return write(config, "deny = 3\nfail_interval = 900\nunlock_time = " + QByteArray::number(seconds) + "\ndir = " + QFile::encodeName(dir.path()) + '\n')
                && write(service, "auth requisite pam_faillock.so preauth conf=" + QFile::encodeName(config) + ' ' + overrideOptions + "\nauth required pam_permit.so\n");
        };
        auto records = [&](int age, int count = 3) {
            QByteArray data;
            for (int i = 0; i < count; ++i) {
                QByteArray entry(64, '\0');
                const quint16 valid = 1;
                const quint64 time = QDateTime::currentSecsSinceEpoch() - age - count + i + 1;
                std::memcpy(entry.data() + 54, &valid, sizeof(valid));
                std::memcpy(entry.data() + 56, &time, sizeof(time));
                data += entry;
            }
            if (!write(tally, data)) return false;
            return chown(QFile::encodeName(tally).constData(), uid, -1) == 0;
        };
        auto pamResult = [&] {
            pam_handle_t *handle = nullptr;
            pam_conv conversation { [](int, const pam_message **, pam_response **, void *) { return PAM_CONV_ERR; }, nullptr };
            const auto directory = QFile::encodeName(dir.path());
            int result = pam_start_confdir("plasmalogin", user.toLocal8Bit().constData(), &conversation, directory.constData(), &handle);
            if (result == PAM_SUCCESS) result = pam_authenticate(handle, PAM_SILENT);
            if (handle) pam_end(handle, result);
            return result;
        };
        QVERIFY(configure(180));
        QVERIFY(records(20));
        const auto vendor = dir.path() + "/vendor";
        QVERIFY(QDir().mkpath(vendor));
        QVERIFY(QFile::rename(service, vendor + "/plasmalogin"));
        QVERIFY(FllmLockout::readUser(user, dir.path(), vendor) >= 160);
        QVERIFY(QFile::rename(vendor + "/plasmalogin", service));
        QVERIFY(FllmLockout::readUser(user, dir.path()) >= 160);
        QCOMPARE(pamResult(), PAM_AUTH_ERR);
        QVERIFY(configure(60)); // Re-read policy changes without restarting.
        QVERIFY(FllmLockout::readUser(user, dir.path()) <= 41);
        QCOMPARE(pamResult(), PAM_AUTH_ERR);
        QVERIFY(configure(600, "unlock_time=180"));
        QVERIFY(FllmLockout::readUser(user, dir.path()) <= 161);
        QCOMPARE(pamResult(), PAM_AUTH_ERR);
        QVERIFY(records(181));
        QCOMPARE(FllmLockout::readUser(user, dir.path()), 0);
        QCOMPARE(pamResult(), PAM_SUCCESS);
        QVERIFY(configure(0));
        QCOMPARE(FllmLockout::readUser(user, dir.path()), -1);
        QCOMPARE(pamResult(), PAM_AUTH_ERR);
        QVERIFY(records(1, 2));
        QCOMPARE(FllmLockout::readUser(user, dir.path()), 0);
        QCOMPARE(pamResult(), PAM_SUCCESS);
        QVERIFY(records(1, 0));
        QCOMPARE(FllmLockout::readUser(user, dir.path()), 0);
        QCOMPARE(pamResult(), PAM_SUCCESS);
        QVERIFY(write(tally, "malformed"));
        QCOMPARE(FllmLockout::readUser(user, dir.path()), -2);
        QVERIFY(QFile::remove(tally));
        QVERIFY(QFile::link(config, tally)); // Never follow a tally symlink.
        QCOMPARE(FllmLockout::readUser(user, dir.path()), -2);
    }
};
QTEST_GUILESS_MAIN(PamLockoutTest)
#include "pamlockouttest.moc"
