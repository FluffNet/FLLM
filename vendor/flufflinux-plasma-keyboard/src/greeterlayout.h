// Modified by FluffNet LLC, 2026-10-30.
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QObject>
#include <QElapsedTimer>
#include <QJsonObject>
#include <QDBusContext>
#include <QStringList>
#include <xkbcommon/xkbcommon.h>
#include <xkbcommon/xkbcommon-compose.h>

class GreeterLayout : public QObject, protected QDBusContext {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.flufflinux.PlasmaKeyboard1")
    Q_PROPERTY(QStringList emojiGroups READ emojiGroups CONSTANT)
    Q_PROPERTY(bool panelRequested READ panelRequested NOTIFY panelRequestedChanged)
    Q_PROPERTY(QString displayName READ displayName NOTIFY displayChanged)
    Q_PROPERTY(bool loginSession READ loginSession CONSTANT)
    Q_PROPERTY(bool locked MEMBER m_locked NOTIFY lockedChanged)
    Q_PROPERTY(bool enabled READ enabled NOTIFY lockedChanged)
    Q_PROPERTY(bool ready READ ready NOTIFY changed)
    Q_PROPERTY(uint revision READ revision NOTIFY changed)
    Q_PROPERTY(QStringList names READ names NOTIFY changed)
    Q_PROPERTY(uint active READ active NOTIFY changed)
    Q_PROPERTY(QString activeLayout READ activeLayout NOTIFY changed)
    Q_PROPERTY(QString activeName READ activeName NOTIFY changed)
public:
    explicit GreeterLayout(bool loginSession, QObject *parent = nullptr);
    ~GreeterLayout() override;
    QStringList emojiGroups() const { return m_emojiGroups; }
    QStringList names() const { return m_ready ? m_names : QStringList{}; }
    uint active() const { return m_active; }
    Q_INVOKABLE void switchLayout(uint index);
    void setPanelVisible(bool visible);
    bool panelRequested() const { return m_panelRequested; }
    QString displayName() const { return m_displayName; }
    bool loginSession() const { return m_loginSession; }
    bool enabled() const { return m_loginSession || m_locked; }
    Q_INVOKABLE QJsonObject layoutConfig() const;
    bool ready() const { return m_ready; }
    uint revision() const { return m_revision; }
    QString activeLayout() const { return m_layoutIds.value(int(m_active)); }
    QString activeName() const { return m_names.value(int(m_active)); }
    Q_INVOKABLE int keycode(const QString &name) const;
    Q_INVOKABLE QString label(const QString &name, bool shift);
    Q_INVOKABLE QString typeKey(int code, bool shift);
    Q_INVOKABLE bool cancelCompose();
public Q_SLOTS:
    bool SetDisplay(const QString &name);
    bool SetPanelRequested(bool requested);
    bool SetProfile(uint serial, const QString &profile, uint active, bool ready);
Q_SIGNALS:
    void lockedChanged();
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
    QElapsedTimer m_activityTimer;
    void modifiers(bool shift);
    bool m_loginSession, m_locked = false, m_ready = false, m_panelVisible = false, m_panelRequested = false;
    uint m_serial = 0, m_active = 0, m_revision = 0;
    QString m_profile, m_sender, m_displayName;
    QStringList m_names, m_emojiGroups, m_layoutIds;
    xkb_context *m_context = nullptr;
    xkb_keymap *m_keymap = nullptr;
    xkb_state *m_state = nullptr;
    xkb_compose_table *m_table = nullptr;
    xkb_compose_state *m_compose = nullptr;
};
