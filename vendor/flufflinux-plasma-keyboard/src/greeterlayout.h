// Modified by FluffNet LLC, 2026-10-30.
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QObject>
#include <QDBusContext>
#include <QStringList>
#include "core.h"
#include <memory>

class GreeterLayout : public QObject, protected QDBusContext {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.flufflinux.PlasmaKeyboard1")
    Q_PROPERTY(QStringList emojiGroups READ emojiGroups CONSTANT)
    Q_PROPERTY(bool panelRequested READ panelRequested NOTIFY panelRequestedChanged)
    Q_PROPERTY(QString displayName READ displayName NOTIFY displayChanged)
    Q_PROPERTY(bool enabled READ enabled CONSTANT)
    Q_PROPERTY(bool ready READ ready NOTIFY changed)
    Q_PROPERTY(uint revision READ revision NOTIFY changed)
    Q_PROPERTY(QStringList names READ names NOTIFY changed)
    Q_PROPERTY(uint active READ active NOTIFY changed)
    Q_PROPERTY(QString activeLayout READ activeLayout NOTIFY changed)
    Q_PROPERTY(QString activeName READ activeName NOTIFY changed)
public:
    explicit GreeterLayout(bool enabled, QObject *parent = nullptr);
    ~GreeterLayout() override;
    QStringList emojiGroups() const { return m_emojiGroups; }
    QStringList names() const;
    uint active() const { return fllm_greeter_value(m_state.get(), 0); }
    Q_INVOKABLE void switchLayout(uint index);
    void setPanelVisible(bool visible);
    bool panelRequested() const { return fllm_greeter_value(m_state.get(), 5); }
    QString displayName() const { return qtText(fllm_greeter_text(m_state.get(), 0, 0)); }
    bool enabled() const { return fllm_greeter_value(m_state.get(), 3); }
    bool ready() const { return fllm_greeter_value(m_state.get(), 4); }
    uint revision() const { return fllm_greeter_value(m_state.get(), 1); }
    QString activeLayout() const { return qtText(fllm_greeter_text(m_state.get(), 1, 0)); }
    QString activeName() const { return qtText(fllm_greeter_text(m_state.get(), 2, 0)); }
    Q_INVOKABLE int keycode(const QString &name) const;
    Q_INVOKABLE QString label(const QString &name, bool shift);
    Q_INVOKABLE QString typeKey(int code, bool shift);
    Q_INVOKABLE bool cancelCompose();
public Q_SLOTS:
    bool SetDisplay(const QString &name);
    bool SetPanelRequested(bool requested);
    bool SetProfile(uint serial, const QString &profile, uint active, bool ready);
Q_SIGNALS:
    void displayChanged();
    void panelRequestedChanged();
    void userActivity();
    void panelVisibleChanged(bool visible);
    void changed();
    void languageRequested(const QStringList &languages);
    void showLayoutMenu(qreal x, qreal y);
    void beginChoiceDrag(const QStringList &choices, qreal x, qreal y);
    void moveChoiceDrag(qreal x, qreal y);
    void endChoiceDrag(bool cancelled);
    void showTools(const QString &mode, const QStringList &alternatives = {});
protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
private:
    QStringList m_emojiGroups;
    std::unique_ptr<FllmGreeterState, decltype(&fllm_greeter_state_free)> m_state;
    bool notifyPanel(uint32_t changes);
};
