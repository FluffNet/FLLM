// Modified by FluffNet LLC, 2026-10-30.
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QObject>
#include <QJsonObject>
#include <QTimer>
#include <QVariantList>
#include <QElapsedTimer>
#include <QPointer>
#include "core.h"
#include <memory>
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
    bool virtualKeyboardVisible() const { return state(13); }
    explicit KeyboardController(PLASMALOGIN::GreeterProxy *proxy, QObject *parent = nullptr);
    QVariantList displaySetups() const { return m_displaySetups; }
    bool localeResolved() const { return state(12); }
    QString dateLocale() const { return text(2); }
    bool ready() const { return state(7); }
    QString error() const { return text(1); }
    QVariantList layouts() const { return ready() ? m_layouts : QVariantList{}; }
    int activeIndex() const { return int(state(3)); }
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
    std::unique_ptr<FllmKeyboardController, decltype(&fllm_keyboard_controller_free)> m_state{fllm_keyboard_controller_new(),fllm_keyboard_controller_free};
    uint32_t state(uint32_t field) const { return fllm_keyboard_controller_value(m_state.get(),field); }
    QString text(uint32_t field) const { return qtText(fllm_keyboard_controller_text(m_state.get(),field)); }
    void syncVirtualKeyboard();
    void applyNext();
    void fail(const QString &reason);
    QJsonObject systemDefaults();
    bool validate(QJsonObject &profile, QVariantList &layouts);
    void installShortcuts(const QJsonObject &actions);
    QPointer<PLASMALOGIN::GreeterProxy> m_proxy;
    QStringList m_languages;
    QJsonObject m_profile, m_appliedProfile;
    QVariantList m_layouts, m_displaySetups;
    QList<QPointer<QShortcut>> m_shortcuts;
    QTimer m_timeout;
    QElapsedTimer m_elapsed;
};
