// Modified by FluffNet LLC, 2026-10-30.
/*
 * Copyright (c) 2017 Jan Arne Petersen
 * SPDX-FileCopyrightText: 2026 Kristen McWilliam <kristen@kde.org>
 *
 * SPDX-License-Identifier: LGPL-2.1-only
 */

#include "inputpanelrole.h"
#include "qwaylandinputpanelsurface_p.h"

#include <QtWaylandClient/private/qwaylandscreen_p.h>
#include <QtWaylandClient/private/qwaylandwindow_p.h>

QT_BEGIN_NAMESPACE

Q_LOGGING_CATEGORY(qLcQpaShellIntegration, "qt.qpa.wayland.shell")

QWaylandInputPanelSurface::QWaylandInputPanelSurface(struct ::zwp_input_panel_surface_v1 *object, QtWaylandClient::QWaylandWindow *window)
    : QWaylandShellSurface(window)
    , QtWayland::zwp_input_panel_surface_v1(object)
{
    qCDebug(qLcQpaShellIntegration) << Q_FUNC_INFO;
    window->applyConfigureWhenPossible();
}

QWaylandInputPanelSurface::~QWaylandInputPanelSurface()
{
    qCDebug(qLcQpaShellIntegration) << Q_FUNC_INFO;
    zwp_input_panel_surface_v1_destroy(object());
}

void QWaylandInputPanelSurface::applyConfigure()
{
    const QVariant roleVariant = window()->window()->property("plasmaKeyboardInputPanelRole");
    const int role = roleVariant.isValid() ? roleVariant.toInt() : -1;

    switch (role) {
    case InputPanelRole::OverlayPanel:
        set_overlay_panel();
        break;
    case InputPanelRole::Keyboard:
    default: {
        // KWin ignores set_toplevel's output and follows the pointer-active
        // output. A full-display overlay is placed on the focused text input
        // instead, keeping FLLM's keyboard on its designated login display.
        if (qEnvironmentVariableIntValue("FLLM_GREETER_KEYBOARD") == 1) {
            set_overlay_panel();
            break;
        }
        QtWaylandClient::QWaylandScreen *screen = window()->waylandScreen();
        if (!screen) {
            qCWarning(qLcQpaShellIntegration) << "No Wayland screen available, cannot configure input panel surface";
            return;
        }

        set_toplevel(screen->output(), position_center_bottom);
        break;
    }
    }

    window()->display()->handleWindowActivated(window());
}

QT_END_NAMESPACE
