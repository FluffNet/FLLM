// SPDX-FileCopyrightText: 2026 FluffNet LLC
// SPDX-License-Identifier: GPL-2.0-or-later
#include "UserLockout.h"
#include <QDateTime>
#include <QDataStream>
#include <QSysInfo>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QRegularExpression>
#include <QSet>
#include <fcntl.h>
#include <grp.h>
#include <pwd.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>

namespace FllmLockout {
qint64 remaining(const QByteArray &records, quint64 now, quint32 deny, quint32 interval, quint32 unlock)
{
    // Linux-PAM's native tally format: 52 source bytes, reserved uint16,
    // status uint16, timestamp uint64. Do not interpret source strings.
    if (records.size() % 64 || records.size() > 64 * 1024) return -2;
    QList<quint64> times;
    quint64 latest = 0;
    QDataStream stream(records);
    stream.setByteOrder(QSysInfo::ByteOrder == QSysInfo::LittleEndian ? QDataStream::LittleEndian : QDataStream::BigEndian);
    for (qsizetype offset = 0; offset < records.size(); offset += 64) {
        quint16 status; quint64 time;
        stream.skipRawData(54);
        stream >> status >> time;
        if (stream.status() != QDataStream::Ok) return -2;
        if (!(status & 1)) continue;
        if (time > now) return -2; // Clock rollback: do not invent a deadline.
        times.append(time);
        latest = qMax(latest, time);
    }
    quint32 failures = 0;
    for (auto time : times) if (latest - time < interval) ++failures;
    if (!deny || failures < deny) return 0;
    if (!unlock) return -1;
    // PAM accepts a retry strictly after latest + unlock_time.
    return now > latest + unlock ? 0 : qint64(latest + unlock - now + 1);
}

static bool readFile(const QString &path, QByteArray &contents, uid_t owner = 0, bool missingOK = false)
{
    const int fd = ::open(QFile::encodeName(path).constData(), O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);
    if (fd < 0) return missingOK && errno == ENOENT;
    struct stat st {};
    bool ok = fstat(fd, &st) == 0 && S_ISREG(st.st_mode) && (st.st_uid == 0 || st.st_uid == owner)
        && !(st.st_mode & 0002) && (!(st.st_mode & 0020) || st.st_gid == 0) && st.st_size <= 1024 * 1024 && flock(fd, LOCK_SH | LOCK_NB) == 0;
    if (ok) {
        QFile file;
        ok = file.open(fd, QIODevice::ReadOnly, QFileDevice::DontCloseHandle);
        if (ok) { contents = file.read(1024 * 1024 + 1); ok = file.error() == QFileDevice::NoError && contents.size() <= 1024 * 1024; }
    }
    ::close(fd);
    return ok;
}

static bool pamOptions(const QString &service, QStringList &options, QSet<QString> &seen, const QString &pamDirectory, const QString &vendorPamDirectory)
{
    if (!QRegularExpression(QStringLiteral("^[A-Za-z0-9_.-]+$")).match(service).hasMatch() || seen.contains(service) || seen.size() >= 16) return false;
    seen.insert(service);
    QByteArray data;
    QString path = pamDirectory + "/" + service;
    // Linux-PAM uses the vendor policy when /etc has no override.
    if (!QFileInfo::exists(path) )
        path = vendorPamDirectory + "/" + service;
    if (!readFile(path, data)) return false;
    for (auto line : QString::fromUtf8(data).split('\n')) {
        line = line.section('#', 0, 0).trimmed();
        const auto fields = line.split(QRegularExpression("\\s+"), Qt::SkipEmptyParts);
        if (fields.size() < 3 || (fields[0] != "auth" && fields[0] != "-auth")) continue;
        if (fields[1] == "include" || fields[1] == "substack") {
            if (!pamOptions(fields[2], options, seen, pamDirectory, vendorPamDirectory)) return false;
        }
        for (qsizetype i = 2; i < fields.size(); ++i) {
            if (fields[i].section('/', -1) != "pam_faillock.so" || !fields.mid(i + 1).contains("preauth")) continue;
            if (!options.isEmpty()) return false; // Ambiguous multiple lockout policies.
            options = fields.mid(i + 1);
        }
    }
    return true;
}

qint64 readUser(const QString &username, const QString &pamDirectory, const QString &vendorPamDirectory, const QString &service)
{
    if (username.isEmpty() || username.size() > 256 || username.contains('/') || username.contains(QChar::Null) || username == "." || username == "..") return -2;
    const auto encoded = username.toLocal8Bit();
    const auto *account = getpwnam(encoded.constData());
    if (!account) return -2;
    const uid_t uid = account->pw_uid;
    const gid_t gid = account->pw_gid;
    QStringList options; QSet<QString> seen;
    if (!pamOptions(service, options, seen, pamDirectory, vendorPamDirectory) || options.isEmpty()) return -2;
    QString config = "/etc/security/faillock.conf";
    for (const auto &option : options) if (option.startsWith("conf=")) config = option.mid(5);
    if (!config.startsWith('/')) return -2;
    QByteArray data;
    if (!readFile(config, data, 0, config == "/etc/security/faillock.conf")) return -2;
    QHash<QString, QString> values;
    for (auto line : QString::fromUtf8(data).split('\n')) {
        line = line.section('#', 0, 0).trimmed();
        if (!line.isEmpty()) values.insert(line.section('=', 0, 0).trimmed(), line.contains('=') ? line.section('=', 1).trimmed() : QString());
    }
    for (const auto &option : options) values.insert(option.section('=', 0, 0), option.section('=', 1));
    if (values.contains("local_users_only")) {
        QByteArray passwd;
        if (!readFile("/etc/passwd", passwd)) return -2;
        bool local = false;
        for (const auto &entry : passwd.split('\n')) if (entry.startsWith(encoded + ':')) local = true;
        if (!local) return 0;
    }
    bool admin = uid == 0;
    if (values.contains("admin_group")) {
        const auto groupName = values["admin_group"].toLocal8Bit();
        const auto *group = getgrnam(groupName.constData());
        if (!group) return -2;
        const gid_t adminGid = group->gr_gid;
        int count = 0;
        getgrouplist(encoded.constData(), gid, nullptr, &count);
        if (count <= 0 || count > 65536) return -2;
        QList<gid_t> groups(count);
        if (getgrouplist(encoded.constData(), gid, groups.data(), &count) < 0) return -2;
        admin = admin || groups.contains(adminGid);
    }
    if (admin && !values.contains("even_deny_root") && !values.contains("root_unlock_time")) return 0;
    auto number = [&values](const QString &key, quint32 fallback, bool &valid) {
        if (!values.contains(key)) return fallback;
        if (values[key] == "never" && key.endsWith("unlock_time")) return quint32(0);
        bool ok = false;
        const auto n = values[key].toUInt(&ok);
        valid = valid && ok && n <= 604800;
        return n;
    };
    bool valid = true;
    const auto deny = number("deny", 3, valid);
    const auto interval = number("fail_interval", 900, valid);
    auto unlock = number("unlock_time", 600, valid);
    if (admin) unlock = number("root_unlock_time", unlock, valid);
    if (!valid) return -2;
    const auto dir = values.value("dir", "/var/run/faillock");
    if (!dir.startsWith('/')) return -2;
    QByteArray records;
    if (!readFile(dir + '/' + username, records, uid, true)) return -2;
    return remaining(records, QDateTime::currentSecsSinceEpoch(), deny, interval, unlock);
}
}
