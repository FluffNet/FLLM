// SPDX-License-Identifier: GPL-2.0-or-later
// Qt test adapter only: exercise the actual QML with real KDE catalogs.
#include <QGuiApplication>
#include <QQmlEngine>
#include <QQmlComponent>
#include <QDebug>
#include <KLocalizedString>
#include <KLocalizedQmlContext>
#include <memory>

int main(int argc, char **argv)
{
    QGuiApplication app(argc, argv);
    if (argc != 3) return 2;
    KLocalizedString::setApplicationDomain("plasma_login");
    KLocalizedString::addDomainLocaleDir("plasma_login", QString::fromLocal8Bit(argv[2]));
    KLocalizedString::setLanguages({QStringLiteral("en")});
    QQmlEngine engine;
    KLocalization::setupLocalizedContext(&engine);
    QQmlComponent component(&engine, QUrl::fromLocalFile(QString::fromLocal8Bit(argv[1])));
    std::unique_ptr<QObject> object(component.createWithInitialProperties({{QStringLiteral("rawDetails"), QString()}}));
    if (!object) { qCritical() << component.errors(); return 3; }
    const auto check = [&](const QString &input, const QString &expected) {
        object->setProperty("rawDetails", input);
        if (object->property("summary").toString() != expected) {
            qCritical() << "Wrong explanation" << object->property("summary");
            return false;
        }
        return true;
    };
    const QStringList explanations = {
        QStringLiteral("Authentication or account validation failed."),
        QStringLiteral("The desktop session could not start or ended unexpectedly."),
        QStringLiteral("The login helper encountered an internal or system error."),
        QStringLiteral("The login helper could not take control of the virtual terminal."),
        QStringLiteral("The login helper returned an unknown exit code.")
    };
    for (int code = 1; code <= 5; ++code)
        if (!check(QStringLiteral("FLLM helper exit code: %1\n").arg(code), explanations[code - 1])) return 4;
    if (!check(QStringLiteral("Desktop process exit code: 64\n"), QStringLiteral("The desktop startup program reported an error."))) return 5;
    if (!check(QStringLiteral("FLLM helper exit code: 2\nDesktop process exit code: -1\nSession process terminated by signal 64: Real-time signal 30"), QStringLiteral("The desktop session could not start or ended unexpectedly."))) return 6;
    if (!check(QStringLiteral("external program exit code: 64\n<b>not markup</b>"), QStringLiteral("The login manager reported an error."))) return 7;
    const auto mixed = QString::fromUtf8("שגיאה בFLLM: קוד 64 (/dev/tty8)\nProcess crashed: -1\n");
    object->setProperty("rawDetails", mixed + QChar(0x202e) + QStringLiteral("64") + QChar(0x2069));
    const auto shown = object->property("displayDetails").toString();
    if (shown.contains(QChar(0x202e)) || shown.count(QChar(0x2068)) != 3 || shown.count(QChar(0x2069)) != shown.count(QChar(0x2068)) + shown.count(QChar(0x2066))
        || !shown.contains(QStringLiteral("64 (/dev/tty8)")) || !shown.contains(QStringLiteral("Process crashed: -1"))) return 8;
    if (!object->property("rawDetails").toString().contains(QChar(0x202e))) return 9; // original acknowledgement remains untouched
    object->setProperty("rawDetails", QStringLiteral("Desktop process exit code: -1"));
    KLocalizedString::setLanguages({QStringLiteral("he")});
    engine.setUiLanguage(QStringLiteral("he"));
    engine.retranslate();
    app.processEvents();
    const auto hebrew = QString::fromUtf8("הפעלת שולחן העבודה לא התחילה או הסתיימה באופן בלתי צפוי.");
    if (object->property("summary").toString() != hebrew) { qCritical() << object->property("summary") << engine.uiLanguage() << i18nd("plasma_login", "The desktop session could not start or ended unexpectedly."); return 10; }
    KLocalizedString::setLanguages({QStringLiteral("en")});
    engine.setUiLanguage(QStringLiteral("en"));
    engine.retranslate();
    app.processEvents();
    if (object->property("summary").toString() != QStringLiteral("The desktop session could not start or ended unexpectedly.")) return 11;
    qInfo() << "PASS: code namespaces, unknown diagnostics, mixed-direction isolation, immutable original and live Hebrew/English retranslation";
    return 0;
}
