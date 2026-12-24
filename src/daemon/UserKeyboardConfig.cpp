// Modified by FluffNet LLC, 2026-10-30.
// SPDX-License-Identifier: GPL-2.0-or-later
#include "UserKeyboardConfig.h"
#include <KConfig>
#include <KConfigGroup>
#include <QFile>
#include <QLocale>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSet>
#include <limits>
#include <QRegularExpression>
#include <QTemporaryFile>
#include <fcntl.h>
#include <pwd.h>
#include <sys/stat.h>
#include <unistd.h>

namespace FllmKeyboard {
static QByteArray readOwnedFile(int directory, const char *name, uid_t uid, qint64 limit)
{
    const int fd = openat(directory, name, O_RDONLY | O_NONBLOCK | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0) return {};
    struct stat info{};
    if (fstat(fd, &info) != 0 || !S_ISREG(info.st_mode) || info.st_uid != uid || info.st_size > limit) {
        close(fd); return {};
    }
    QFile file;
    if (!file.open(fd, QIODevice::ReadOnly, QFileDevice::AutoCloseHandle)) { close(fd); return {}; }
    const auto contents = file.read(limit + 1);
    return contents.size() > limit ? QByteArray{} : contents;
}
QJsonObject parse(const QByteArray &contents)
{
    if (contents.size() > 65536 || contents.contains('\0')) return {};
    // Reject malformed INI rather than accepting a partially parsed layout set.
    for (const QByteArray &line : contents.split('\n')) {
        const auto text = line.trimmed();
        if (text.isEmpty() || text.startsWith('#') || text.startsWith(';')) continue;
        if (text.startsWith('[') ? !text.endsWith(']') : !text.contains('=')) return {};
    }
    QTemporaryFile file;
    if (!file.open() || file.write(contents) != contents.size() || !file.flush()) return {};
    KConfig config(file.fileName(), KConfig::SimpleConfig);
    KConfigGroup group(&config, "Layout");
    if (!group.readEntry("Use", false)) return {};
    QJsonObject result;
    const QRegularExpression token(QStringLiteral("^[a-zA-Z0-9_:+,.-]*$"));
    for (const char *key : {"LayoutList", "VariantList", "Model", "Options"}) {
        const QString value = group.readEntry(key, QString());
        if (value.size() > 1024 || !token.match(value).hasMatch() || value.contains("..")) return {};
        result.insert(QString::fromLatin1(key), value);
    }
    const auto layouts = result["LayoutList"].toString().split(',');
    if (layouts.isEmpty() || layouts.size() > 32 || layouts.contains(QString())) return {};
    const auto variants = result["VariantList"].toString().split(',');
    if (variants.size() > layouts.size()) return {};
    // KDE defines the default as the first layout in the ordered list. Do not
    // import LayoutDefaultGlobal (the last-used desktop session state).
    result.insert("ResetOldOptions", group.readEntry("ResetOldOptions", false));
    return result;
}

QJsonArray parseDisplaySetups(const QByteArray &contents)
{
    if (contents.size() > 262144) return {};
    const auto document = QJsonDocument::fromJson(contents);
    if (!document.isArray()) return {};
    QJsonArray outputs, setups, result;
    for (const auto &entry : document.array()) {
        const auto object = entry.toObject();
        if (object["name"] == "outputs") outputs = object["data"].toArray();
        if (object["name"] == "setups") setups = object["data"].toArray();
    }
    if (outputs.size() > 64 || setups.size() > 128) return {};
    for (const auto &entry : setups) {
        const auto setup = entry.toObject();
        QJsonArray names;
        QJsonObject scales;
        QSet<QString> seen;
        QString primary;
        int priority = std::numeric_limits<int>::max();
        bool valid = true;
        for (const auto &value : setup["outputs"].toArray()) {
            const auto output = value.toObject();
            if (!output["enabled"].isBool()) { valid = false; break; }
            if (!output["enabled"].toBool()) continue;
            const int index = output["outputIndex"].toInt(-1);
            const int rank = output["priority"].toInt(-1);
            if (index < 0 || index >= outputs.size() || rank < 0) { valid = false; break; }
            const auto name = outputs[index].toObject()["connectorName"].toString();
            if (name.isEmpty() || name.size() > 128 || name.contains(QChar::Null) || seen.contains(name)) { valid = false; break; }
            seen.insert(name);
            names.append(name);
            // Pass only the numeric scale for this setup's enabled connector.
            const auto scale = outputs[index].toObject().value("scale");
            if (scale.isDouble()) scales.insert(name, scale);
            if (rank < priority) { primary = name; priority = rank; }
        }
        if (valid && !primary.isEmpty()) result.append(QJsonObject{{"outputs", names}, {"primary", primary}, {"scales", scales}});
    }
    return result;
}

QJsonObject readUser(const QString &username)
{
    if (username.isEmpty() || username.size() > 256 || username.contains(QChar::Null)) return {};
    const QByteArray login = username.toUtf8();
    passwd entry{}; passwd *found = nullptr;
    QByteArray buffer(65536, '\0');
    if (getpwnam_r(login.constData(), &entry, buffer.data(), buffer.size(), &found) != 0 || !found || entry.pw_uid == 0) return {};
    // No caller-supplied paths. Follow neither a symlink home nor .config/file
    // symlinks; reject FIFOs/devices and cap reads even if the file grows.
    const int home = open(entry.pw_dir, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (home < 0) return {};
    const int directory = openat(home, ".config", O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    close(home);
    if (directory < 0) return {};
    auto profile = parse(readOwnedFile(directory, "kxkbrc", entry.pw_uid, 65536));
    // KDE stores custom layout actions separately from XKB group-switch options.
    const auto shortcuts = profile.isEmpty() ? QByteArray{} : readOwnedFile(directory, "kglobalshortcutsrc", entry.pw_uid, 262144);
    const auto localeContents = readOwnedFile(directory, "plasma-localerc", entry.pw_uid, 65536);
    const auto displaySetups = parseDisplaySetups(readOwnedFile(directory, "kwinoutputconfig.json", entry.pw_uid, 262144));
    close(directory);
    if (!displaySetups.isEmpty()) profile.insert("DisplaySetups", displaySetups);
    QTemporaryFile localeFile;
    QString dateLocale;
    QJsonArray languages;
    if (!localeContents.isEmpty() && !localeContents.contains('\0') && localeFile.open()
        && localeFile.write(localeContents) == localeContents.size() && localeFile.flush()) {
        KConfig localeConfig(localeFile.fileName(), KConfig::SimpleConfig);
        const KConfigGroup formats(&localeConfig, "Formats");
        const KConfigGroup translations(&localeConfig, "Translations");
        const auto preference = translations.readEntry("LANGUAGE",
            formats.readEntry("LC_MESSAGES", formats.readEntry("LANG", QString())));
        const QRegularExpression languageToken(QStringLiteral("^[A-Za-z][A-Za-z0-9_@.-]{0,79}$"));
        const auto requested = preference.split(':', Qt::SkipEmptyParts);
        if (requested.size() <= 16) {
            for (auto language : requested) {
                if (!languageToken.match(language).hasMatch()) { languages = {}; break; }
                language.remove(QRegularExpression(QStringLiteral("\\.[^@]*")));
                if (language == "C" || language == "POSIX") language = "en_US";
                languages.append(language);
            }
        }
        const auto name = formats.readEntry("LC_TIME", formats.readEntry("LANG", QString()));
        const QRegularExpression validLocale(QStringLiteral("^[A-Za-z][A-Za-z0-9_.@-]{0,79}$"));
        if (validLocale.match(name).hasMatch()) {
            const QLocale locale(name);
            if (locale.language() != QLocale::C || name == "C" || name == "C.UTF-8" || name == "POSIX")
                dateLocale = locale.name();
        }
    }
    QTemporaryFile file;
    if (!shortcuts.isEmpty() && !shortcuts.contains('\0') && file.open()
        && file.write(shortcuts) == shortcuts.size() && file.flush()) {
        KConfig config(file.fileName(), KConfig::SimpleConfig);
        const KConfigGroup group(&config, "KDE Keyboard Layout Switcher");
        QJsonObject actions;
        for (const auto &key : group.keyList()) {
            if (actions.size() >= 34) break;
            if (key != QStringLiteral("Switch to Next Keyboard Layout")
                && key != QStringLiteral("Switch to Last-Used Keyboard Layout")
                && !key.startsWith(QStringLiteral("Switch keyboard layout to "))) continue;
            const auto value = group.readEntry(key, QStringList{});
            if (key.size() <= 256 && !value.isEmpty() && value.first().size() <= 256)
                actions.insert(key, value.first());
        }
        profile.insert("Shortcuts", actions);
    }
    if (!languages.isEmpty()) profile.insert("Languages", languages);
    if (!dateLocale.isEmpty()) profile.insert("DateLocale", dateLocale);
    return profile;
}
}
