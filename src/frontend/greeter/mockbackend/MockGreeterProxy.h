// Modified by FluffNet LLC, 2026-11-16.
/*
 * SPDX-FileCopyrightText: David Edmundson
 *
 * SPDX-License-Identifier: LGPL-2.0-or-later
 */
#pragma once
#include <QObject>
#include <QVariantMap>

#include "Messages.h"

// this class needs the same QML interface as GreeterProxy
class MockGreeterProxy : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QString failureDetails MEMBER m_failureDetails NOTIFY failureDetailsChanged)
    Q_PROPERTY(QVariantMap connectionStatuses READ connectionStatuses CONSTANT)
    Q_PROPERTY(bool fingerprintAvailable READ fingerprintAvailable CONSTANT)
public:
    QVariantMap connectionStatuses() const { return {}; }
    bool fingerprintAvailable() const { return false; }
    Q_INVOKABLE void selectFingerprintUser(const QString &) {}
    Q_INVOKABLE void confirmFingerprint(const QString &, PLASMALOGIN::SessionType, const QString &) {}
    QString m_failureDetails;
    Q_INVOKABLE void dismissFailure() { m_failureDetails.clear(); Q_EMIT failureDetailsChanged(); }
    MockGreeterProxy();
public Q_SLOTS:
    void login(const QString &user, const QString &password, const PLASMALOGIN::SessionType sessionType, const QString &sessionFileName) const;

Q_SIGNALS:
    void failureDetailsChanged();
    void fingerprintRetry();
    void fingerprintMatched(const QString &user);
    void informationMessage(const QString &message);

    void socketDisconnected();
    void loginFailed();
    void loginSucceeded();

private:
    static constexpr QLatin1String s_mockPassword = QLatin1String("mypassword");
};
