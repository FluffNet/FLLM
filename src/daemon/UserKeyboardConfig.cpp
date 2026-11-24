// Modified by FluffNet LLC, 2026-10-30.
// SPDX-License-Identifier: GPL-2.0-or-later
#include "UserKeyboardConfig.h"
#include "core.h"
#include <memory>
#include <KConfig>
#include <KConfigGroup>
#include <QLocale>
#include <QJsonArray>
#include <QJsonDocument>
#include <QTemporaryFile>
#include <fcntl.h>

namespace FllmKeyboard {
QJsonObject parse(const QByteArray &contents)
{
    if (!fllm_keyboard_ini_valid({reinterpret_cast<const unsigned char *>(contents.constData()),size_t(contents.size())})) return {};
    QTemporaryFile file;
    if (!file.open() || file.write(contents) != contents.size() || !file.flush()) return {};
    KConfig config(file.fileName(), KConfig::SimpleConfig);
    KConfigGroup group(&config, "Layout");
    if (!group.readEntry("Use", false)) return {};
    QJsonObject result;
    const auto layout = group.readEntry("LayoutList", QString()), variants = group.readEntry("VariantList", QString());
    const auto model = group.readEntry("Model", QString()), options = group.readEntry("Options", QString());
    if (!fllm_keyboard_fields_valid(rustText(layout),rustText(variants),rustText(model),rustText(options))) return {};
    result.insert("LayoutList",layout); result.insert("VariantList",variants);
    result.insert("Model",model); result.insert("Options",options);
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
    QStringList connectors;
    for (const auto &output : outputs) connectors.append(output.toObject()["connectorName"].toString());
    QList<FllmText> names;
    for (const auto &name : std::as_const(connectors)) names.append(rustText(name));
    for (const auto &entry : setups) {
        QList<FllmOutput> rows;
        for (const auto &value : entry.toObject()["outputs"].toArray()) {
            const auto output = value.toObject();
            rows.append({output["outputIndex"].toInt(-1),output["priority"].toInt(-1),output["enabled"].isBool() ? int(output["enabled"].toBool()) : -1});
        }
        const std::unique_ptr<FllmSavedSetup, decltype(&fllm_saved_setup_free)> setup(
            fllm_saved_setup_new(names.constData(),size_t(names.size()),rows.constData(),size_t(rows.size())),fllm_saved_setup_free);
        if (!setup) continue;
        QJsonArray enabled;
        for (size_t i=0;i<fllm_saved_setup_count(setup.get());++i) enabled.append(qtText(fllm_saved_setup_name(setup.get(),i,false)));
        result.append(QJsonObject{{"outputs",enabled},{"primary",qtText(fllm_saved_setup_name(setup.get(),0,true))}});
    }
    return result;
}

QJsonObject readUser(const QString &username)
{
    const std::unique_ptr<FllmConfigFiles, decltype(&fllm_config_files_free)> files(
        fllm_config_files_new(rustText(username), {O_DIRECTORY, O_NOFOLLOW, O_CLOEXEC, O_NONBLOCK}), fllm_config_files_free);
    if (!files) return {};
    auto read = [&](uint32_t field) {
        const auto bytes = fllm_config_files_read(files.get(), field);
        return QByteArray(reinterpret_cast<const char *>(bytes.data), qsizetype(bytes.len));
    };
    auto profile = parse(read(0));
    const auto shortcuts = profile.isEmpty() ? QByteArray{} : read(1);
    const auto localeContents = read(2);
    const auto displaySetups = parseDisplaySetups(read(3));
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
        const std::unique_ptr<FllmLanguages, decltype(&fllm_languages_free)> requested(
            fllm_languages_new(rustText(preference)),fllm_languages_free);
        for (size_t i = 0; i < fllm_languages_count(requested.get()); ++i)
            languages.append(qtText(fllm_languages_name(requested.get(),i)));
        const auto name = formats.readEntry("LC_TIME", formats.readEntry("LANG", QString()));
        if (fllm_locale_token_valid(rustText(name))) {
            const QLocale locale(name);
            if (fllm_date_locale_supported(rustText(name),locale.language() != QLocale::C)) dateLocale = locale.name();
        }
    }
    QTemporaryFile file;
    if (!shortcuts.isEmpty() && !shortcuts.contains('\0') && file.open()
        && file.write(shortcuts) == shortcuts.size() && file.flush()) {
        KConfig config(file.fileName(), KConfig::SimpleConfig);
        const KConfigGroup group(&config, "KDE Keyboard Layout Switcher");
        QJsonObject actions;
        for (const auto &key : group.keyList()) {
            const auto value = group.readEntry(key, QStringList{});
            if (!value.isEmpty() && fllm_shortcut_entry_allowed(rustText(key),rustText(value.first()),size_t(actions.size())))
                actions.insert(key, value.first());
        }
        profile.insert("Shortcuts", actions);
    }
    if (!languages.isEmpty()) profile.insert("Languages", languages);
    if (!dateLocale.isEmpty()) profile.insert("DateLocale", dateLocale);
    return profile;
}
}
