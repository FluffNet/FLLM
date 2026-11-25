// Modified by FluffNet LLC, 2026-10-30.
/*
 *  SPDX-FileCopyrightText: 2026 Oliver Beard <olib141@outlook.com>
 *
 *  SPDX-License-Identifier: LGPL-2.0-or-later
 */

#include <QQuickWindow>
#include <QQuickItem>

namespace KScreen { class Dpms; }

class GreeterEventFilter : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QQuickWindow *window READ window WRITE setWindow NOTIFY windowChanged)

public:
    explicit GreeterEventFilter(QObject *parent = nullptr);

    QQuickWindow *window() const;
    void setWindow(QQuickWindow *window);

    Q_INVOKABLE void turnOffScreens();
    Q_INVOKABLE void centerPointer();
    Q_INVOKABLE void ownDialogButtonVisuals(QQuickItem *content);
    Q_INVOKABLE QString memoryIncident() const;
    Q_INVOKABLE void dismissMemoryIncident(const QString &token);

Q_SIGNALS:
    void windowChanged();

    void interaction();
    void keyPressed();
    void escapeKeyPressed();

protected:
    bool eventFilter(QObject *obj, QEvent *event) override;

private:
    KScreen::Dpms *m_dpms = nullptr;
    QPointer<QQuickWindow> m_window = nullptr;
};
