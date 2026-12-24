// Modified by FluffNet LLC, 2026-10-29.
// SPDX-License-Identifier: GPL-2.0-or-later
// Run with XDG_DATA_DIRS pointing at the staged usr/share directory.
#include <QCoreApplication>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTextStream>
#include <KLocalizedString>
#include <cstdio>

int main(int argc, char **argv)
{
    KLocalizedString::setApplicationDomain("plasma_login");
    QCoreApplication app(argc, argv);
    if (argc != 3) return 2;
    for (const auto *domain : {"plasma_login", "kcm_plasmalogin", "plasma-keyboard", "kcm_plasmakeyboard"}) {
        KLocalizedString::addDomainLocaleDir(domain, QString::fromLocal8Bit(argv[2]));
    }
    QFile input(QString::fromLocal8Bit(argv[1]));
    if (!input.open(QIODevice::ReadOnly)) return 2;
    const auto requests = QJsonDocument::fromJson(input.readAll()).object();
    QJsonObject results;
    for (auto language = requests.begin(); language != requests.end(); ++language) {
        KLocalizedString::setLanguages({language.key()});
        QJsonObject translated;
        const auto domains = language.value().toObject();
        for (auto domain = domains.begin(); domain != domains.end(); ++domain) {
            const auto original = domain.value().toString().toUtf8();
            const auto name = domain.key().toUtf8();
            // Supply the countdown argument and preserve its placeholder for
            // direct comparison with the catalog entry.
            translated.insert(domain.key(), original.contains("%1")
                ? i18nd(name.constData(), original.constData(), QStringLiteral("%1"))
                : i18nd(name.constData(), original.constData()));
        }
        results.insert(language.key(), translated);
    }
    const auto output = QJsonDocument(results).toJson();
    std::fwrite(output.constData(), 1, size_t(output.size()), stdout);
}
