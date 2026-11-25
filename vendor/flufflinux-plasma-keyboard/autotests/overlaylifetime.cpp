// SPDX-FileCopyrightText: 2026 FluffNet LLC
// SPDX-License-Identifier: GPL-2.0-or-later
#include "overlay/overlaycontroller.h"
#include <QPointer>
#include <QtTest/QTest>

class OverlayLifetimeTest : public QObject
{
    Q_OBJECT
private Q_SLOTS:
    void openingObserverMayDestroyOriginal()
    {
        QPointer<OverlayController> overlay = new OverlayController(nullptr);
        int requested = 0;
        connect(overlay, &OverlayController::overlayRequested, this, [&] { ++requested; });
        connect(overlay, &OverlayController::overlayVisibleChanged, this, [&] { delete overlay.data(); });
        overlay->openOverlay("original", "a", {"à"});
        QVERIFY(!overlay);
        QCOMPARE(requested, 0);
    }
    void cancellationObserverMayDestroyOriginal()
    {
        QPointer<OverlayController> overlay = new OverlayController(nullptr);
        overlay->openOverlay("original", "a", {"à"});
        int pendingNotifications = 0;
        connect(overlay, &OverlayController::pendingTextChanged, this, [&] { ++pendingNotifications; });
        connect(overlay, &OverlayController::overlayVisibleChanged, this, [&] { delete overlay.data(); });
        overlay->cancelOverlay();
        QVERIFY(!overlay);
        QCOMPARE(pendingNotifications, 0);
    }
    void cancelledOpeningCannotPublishRetiredRequest()
    {
        OverlayController overlay(nullptr);
        int requested = 0;
        connect(&overlay, &OverlayController::overlayRequested, this, [&] { ++requested; });
        connect(&overlay, &OverlayController::overlayVisibleChanged, this, [&] {
            if (overlay.overlayVisible()) overlay.cancelOverlay();
        });
        overlay.openOverlay("original", "a", {"à"});
        QVERIFY(!overlay.overlayVisible());
        QVERIFY(overlay.pendingText().isEmpty());
        QCOMPARE(overlay.candidateModel()->rowCount(), 0);
        QCOMPARE(requested, 0);
    }
    void retirementCannotEraseReplacementOpenedByObserver()
    {
        OverlayController overlay(nullptr);
        overlay.openOverlay("original", "a", {"à"});
        int replacementRequests = 0;
        connect(&overlay, &OverlayController::overlayRequested, this, [&] { ++replacementRequests; });
        connect(&overlay, &OverlayController::overlayVisibleChanged, this, [&] {
            if (!overlay.overlayVisible()) overlay.openOverlay("replacement", "b", {"β"});
        });
        overlay.cancelOverlay();
        QVERIFY(overlay.overlayVisible());
        QCOMPARE(overlay.activeTriggerId(), "replacement");
        QCOMPARE(overlay.pendingText(), "b");
        QCOMPARE(overlay.candidateModel()->insertTextAt(0), "β");
        QCOMPARE(replacementRequests, 1);
    }
    void originalResetModelNotificationMayDeleteOwner()
    {
        QPointer<OverlayController> overlay = new OverlayController(nullptr);
        connect(overlay->candidateModel(), &QAbstractItemModel::modelReset, this, [&] { delete overlay.data(); });
        overlay->openOverlay("original", "a", {"à"});
        QVERIFY(!overlay);
    }
};
QTEST_GUILESS_MAIN(OverlayLifetimeTest)
#include "overlaylifetime.moc"
