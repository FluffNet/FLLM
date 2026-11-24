// SPDX-License-Identifier: GPL-2.0-or-later
#include "ReuseInventory.h"
#include <Login1Manager.h>
#include <QDBusConnectionInterface>
#include <QDebug>
#include <QDBusMessage>
#include <QDBusReply>
#include <QElapsedTimer>
#include <cstring>
#include <functional>
extern "C" int fllm_reuse_candidate(const char *, const char *, unsigned, const char *, const char *);
extern "C" int fllm_reuse_scan(void *, int (*)(void *, char *, size_t), const char *);
namespace PLASMALOGIN {
ReuseInventory readReuseInventory(const QDBusConnection &bus, const QString &service,
    const QString &user, uint uid, const QString &seat, const QString &type, const QString &originalPin)
{
    ReuseInventory result;
    const auto owner = bus.interface()->serviceOwner(service);
    if (!owner.isValid() || owner.value().isEmpty()) {
        result.error = QStringLiteral("Could not verify the session manager connection.");
        return result;
    }
    // Address the original unique owner; never reconnect to a replacement.
    const QString originalOwner = owner.value();
    OrgFreedesktopLogin1ManagerInterface manager(originalOwner, QStringLiteral("/org/freedesktop/login1"), bus);
    manager.setTimeout(2000);
    QElapsedTimer deadline;
    deadline.start();
    std::function<int(char *, size_t)> scan = [&](char *out, size_t cap) {
        result.id.clear();
        result.pin.clear();
        result.error.clear();
        auto currentOwner = bus.interface()->serviceOwner(service);
        if (!currentOwner.isValid() || currentOwner.value() != originalOwner) {
            result.error = QStringLiteral("The session manager changed during login."); return 2;
        }
        auto reply = manager.ListSessions();
        reply.waitForFinished();
        if (reply.isError()) { result.error = reply.error().message(); return 2; }
        for (const SessionInfo &info : reply.value()) {
            if (info.userName != user) continue;
            if (deadline.elapsed() >= 6000) {
                result.error = QStringLiteral("Session verification timed out."); return 2;
            }
            auto request = QDBusMessage::createMethodCall(originalOwner, info.sessionPath.path(),
                QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("GetAll"));
            request << QStringLiteral("org.freedesktop.login1.Session");
            const QDBusReply<QVariantMap> properties = bus.call(request, QDBus::Block, 2000);
            if (!properties.isValid()) {
                result.error = QStringLiteral("Could not verify session %1: %2 %3").arg(info.sessionId,
                    properties.error().name(), properties.error().message());
                return properties.error().name() == QLatin1String("org.freedesktop.DBus.Error.UnknownObject") ? 1 : 2;
            }
            const auto map = properties.value();
            const auto typed = [&](const char *key, int metaType) {
                return map.contains(QLatin1String(key)) && map.value(QLatin1String(key)).metaType().id() == metaType;
            };
            const auto structure = [&](const char *key, const QString &signature) {
                const auto value = map.value(QLatin1String(key));
                return value.metaType() == QMetaType::fromType<QDBusArgument>()
                    && value.value<QDBusArgument>().currentSignature() == signature;
            };
            if (!typed("Name", QMetaType::QString) || !typed("Id", QMetaType::QString)
                || !typed("Class", QMetaType::QString) || !typed("Type", QMetaType::QString)
                || !typed("State", QMetaType::QString) || !typed("Service", QMetaType::QString)
                || !typed("Remote", QMetaType::Bool) || !typed("VTNr", QMetaType::UInt)
                || !typed("Leader", QMetaType::UInt) || !typed("TimestampMonotonic", QMetaType::ULongLong)
                || !structure("User", QStringLiteral("(uo)")) || !structure("Seat", QStringLiteral("(so)"))) {
                result.error = QStringLiteral("Session properties were incomplete or malformed."); return 2;
            }
            const QStringList fields{map["Name"].toString(), QString::number(qdbus_cast<NamedUserPath>(map["User"]).userId),
                qdbus_cast<NamedSeatPath>(map["Seat"]).name, map["Class"].toString(), map["Type"].toString(),
                map["Remote"].toBool() ? QStringLiteral("1") : QStringLiteral("0"), map["State"].toString(),
                map["Service"].toString(), QString::number(map["VTNr"].toUInt()), QString::number(map["Leader"].toUInt()),
                QString::number(map["TimestampMonotonic"].toULongLong()), map["Id"].toString()};
            if (fields[0].isEmpty() || fields[3].isEmpty() || fields[6].isEmpty()) {
                result.error = QStringLiteral("Session properties were incomplete or malformed."); return 2;
            }
            const auto row = fields.join(QLatin1Char('\t'));
            const auto decision = fllm_reuse_candidate(row.toUtf8().constData(), user.toUtf8().constData(), uid,
                seat.toUtf8().constData(), type.toUtf8().constData());
            if (decision < 0 || (decision == 1 && !result.id.isEmpty())) {
                result.error = QStringLiteral("Existing desktop sessions are ambiguous or unsuitable for safe reuse. No second desktop was started.");
                return 2;
            }
            if (decision == 1) {
                if (fields[11] != info.sessionId) {
                    result.error = QStringLiteral("Session identity changed during login."); return 2;
                }
                result.id = info.sessionId;
                auto pin = fields;
                pin[6] = QStringLiteral("live");
                result.pin = pin.join(QLatin1Char('\t')) + info.sessionPath.path() + originalOwner;
                const auto bytes = result.pin.toUtf8();
                if (size_t(bytes.size()) >= cap) {
                    result.error = QStringLiteral("Session identity exceeded the verification limit."); return 2;
                }
                // Publish even partial observations so Rust never forgets a desktop
                // already seen before another session disappeared.
                std::memcpy(out, bytes.constData(), size_t(bytes.size()) + 1);
            }
        }
        currentOwner = bus.interface()->serviceOwner(service);
        if (!currentOwner.isValid() || currentOwner.value() != originalOwner) {
            result.error = QStringLiteral("The session manager changed during login."); return 2;
        }
        return 0;
    };
    const auto code = fllm_reuse_scan(&scan, [](void *ctx, char *out, size_t cap) {
        return (*static_cast<std::function<int(char *, size_t)> *>(ctx))(out, cap);
    }, originalPin.toUtf8().constData());
    if (code != 0) {
        result.id.clear();
        result.pin.clear();
        if (code == 3) result.error = QStringLiteral("The selected desktop ended or changed during authentication. Please try again.");
        else if (code == 4) result.error = QStringLiteral("Session inventory kept changing during login. Please try again.");
        else if (result.error.isEmpty()) result.error = QStringLiteral("Could not verify the session inventory.");
    }
    return result;
}
}
