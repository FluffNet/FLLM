// Modified by FluffNet LLC, 2026-10-30.
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QObject>
#include <QJsonObject>
#include <QTimer>
#include <QVariantList>
#include <QElapsedTimer>
#include <QPointer>
namespace PLASMALOGIN { class GreeterProxy; }
class QShortcut;
class KeyboardController : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QVariantList displaySetups READ displaySetups NOTIFY changed)
    Q_PROPERTY(bool localeResolved READ localeResolved NOTIFY changed)
    Q_PROPERTY(QString dateLocale READ dateLocale NOTIFY changed)
    Q_PROPERTY(bool virtualKeyboardVisible READ virtualKeyboardVisible NOTIFY virtualKeyboardVisibilityChanged)
    Q_PROPERTY(bool ready READ ready NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)
    Q_PROPERTY(QVariantList layouts READ layouts NOTIFY changed)
    Q_PROPERTY(int activeIndex READ activeIndex NOTIFY changed)
    Q_PROPERTY(QString shortCode READ shortCode NOTIFY changed)
public:
    void setLoginDisplay(const QString &name);
    Q_INVOKABLE void requestVirtualKeyboard(bool visible);
    bool virtualKeyboardVisible() const { return m_virtualKeyboardVisible; }
    explicit KeyboardController(PLASMALOGIN::GreeterProxy *proxy, QObject *parent = nullptr);
    QVariantList displaySetups() const { return m_displaySetups; }
    bool localeResolved() const { return m_localeResolved; }
    QString dateLocale() const { return m_dateLocale; }
    bool ready() const { return m_ready; }
    QString error() const { return m_error; }
    QVariantList layouts() const { return m_ready ? m_layouts : QVariantList{}; }
    int activeIndex() const { return m_active; }
    QString shortCode() const;
    Q_INVOKABLE void selectUser(const QString &user);
    Q_INVOKABLE void switchLayout(int index);
signals:
    void changed();
    void virtualKeyboardVisibilityChanged();
    void virtualKeyboardActivity();
    void languageRequested(const QStringList &languages);
private slots:
    void panelVisibilityChanged(bool visible);
    void receive(quint32 serial, const QString &json);
    void layoutListChanged();
    void layoutChanged(uint index);
private:
    QString m_loginDisplay;
    bool m_virtualKeyboardVisible = false;
    void syncVirtualKeyboard();
    void applyNext();
    void fail(const QString &reason);
    QJsonObject systemDefaults();
    bool validate(QJsonObject &profile, QVariantList &layouts);
    void installShortcuts(const QJsonObject &actions);
    PLASMALOGIN::GreeterProxy *m_proxy;
    QString m_user, m_error, m_dateLocale;
    QStringList m_languages;
    quint32 m_serial = 0, m_pendingSerial = 0, m_applyingSerial = 0;
    bool m_fallbackAttempted = false;
    bool m_localeResolved = false;
    bool m_connected = false, m_ready = false, m_pending = false, m_applying = false, m_confirming = false;
    QJsonObject m_profile, m_appliedProfile;
    QVariantList m_layouts, m_displaySetups;
    int m_active = 0;
    int m_last = 0;
    QList<QPointer<QShortcut>> m_shortcuts;
    QTimer m_timeout;
    QElapsedTimer m_elapsed;
};
