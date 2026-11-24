// Modified by FluffNet LLC, 2026-10-29.
/*
    SPDX-FileCopyrightText: 2019 Filip Fila <filipfila.kde@gmail.com>
    SPDX-FileCopyrightText: 2013 Reza Fatahilah Shah <rshah0385@kireihana.com>
    SPDX-FileCopyrightText: 2011, 2012 David Edmundson <kde@davidedmundson.co.uk>

    SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "plasmaloginauthhelper.h"
#include "config.h"
#include "core.h"

#include <QDBusUnixFileDescriptor>
#include <QStringList>
#include <vector>
#include <fcntl.h>
#include <linux/openat2.h>
#include <sys/syscall.h>

// The native Rust adapter uses the supported Linux ABI, never another platform's
// numeric flags. KAuth authorization and its fixed action surface stay unchanged.
static_assert(O_DIRECTORY == 0x10000 && O_NOFOLLOW == 0x20000 && O_CLOEXEC == 0x80000);
static_assert(O_PATH == 0x200000 && AT_EMPTY_PATH == 0x1000 && F_GETFL == 3);
static_assert(RESOLVE_BENEATH == 0x08 && RESOLVE_NO_MAGICLINKS == 0x02 && SYS_openat2 == 437);
static_assert(O_WRONLY == 1 && O_CREAT == 0x40 && O_TRUNC == 0x200);

namespace {
FllmBytes bytes(const QByteArray &value)
{
    return {reinterpret_cast<const unsigned char *>(value.constData()), size_t(value.size())};
}
ActionReply reply(bool success)
{
    return success ? ActionReply::SuccessReply() : ActionReply::HelperErrorReply();
}
}

ActionReply PlasmaLoginAuthHelper::sync(const QVariantMap &args)
{
    // Stable Qt storage owns every view until the synchronous Rust copy returns.
    const QStringList names = args.keys();
    std::vector<QByteArray> content;
    content.reserve(size_t(names.size()));
    for (const auto &name : names) {
        content.push_back(args.value(name).toString().toUtf8());
    }
    std::vector<FllmConfigEntry> entries;
    entries.reserve(content.size());
    for (qsizetype i = 0; i < names.size(); ++i) {
        entries.push_back({rustText(names.at(i)), bytes(content[size_t(i)])});
    }
    return reply(fllm_settings_apply(0, {}, {}, entries.data(), entries.size(), nullptr, 0));
}

ActionReply PlasmaLoginAuthHelper::reset(const QVariantMap &args)
{
    Q_UNUSED(args);
    return reply(fllm_settings_apply(1, {}, {}, nullptr, 0, nullptr, 0));
}

ActionReply PlasmaLoginAuthHelper::save(const QVariantMap &args)
{
    const QString configurationPath = QString::fromUtf8(PLASMALOGIN_CONFIG_FILE);
    const QByteArray configuration = args.value(QStringLiteral("config")).toString().toUtf8();
    const QStringList names = args.value(QStringLiteral("wallpapers")).toStringList();
    // QDBus descriptors remain owned through duplication in Rust. No pathname
    // reopening or borrowed integer outlives the original transport object.
    std::vector<QDBusUnixFileDescriptor> descriptors;
    std::vector<FllmWallpaperEntry> entries;
    descriptors.reserve(size_t(names.size()));
    entries.reserve(size_t(names.size()));
    for (const auto &name : names) {
        descriptors.push_back(args.value(QStringLiteral("_fd_") + name).value<QDBusUnixFileDescriptor>());
        entries.push_back({rustText(name), descriptors.back().fileDescriptor()});
    }
    return reply(fllm_settings_apply(2, rustText(configurationPath), bytes(configuration), nullptr, 0, entries.data(), entries.size()));
}

#ifndef FLLM_SETTINGS_ADAPTER_TEST
KAUTH_HELPER_MAIN("org.kde.kcontrol.kcmplasmalogin", PlasmaLoginAuthHelper)
#endif

#include "moc_plasmaloginauthhelper.cpp"
