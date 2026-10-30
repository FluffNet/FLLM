// Modified by FluffNet LLC, 2026-10-30.
/*
    SPDX-FileCopyrightText: 2025 Devin Lin <devin@kde.org>
    SPDX-FileCopyrightText: 2026 Kristen McWilliam <kristen@kde.org>

    SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
*/

#include "inputpanelwindow.h"

#include "inputpanelintegration.h"

#include <KSandbox>
#include <QDesktopServices>
#include <QProcess>
#include <QGuiApplication>
#include <QScreen>
#include <qnamespace.h>

InputPanelWindow::InputPanelWindow(QWindow *parent)
    : QQuickWindow{parent}
{
    setFlag(Qt::FramelessWindowHint);
    if (qEnvironmentVariableIntValue("FLLM_GREETER_KEYBOARD") == 1) {
        setMask(QRegion(-2, -2, 1, 1));
        connect(this, &QWindow::screenChanged, this, &InputPanelWindow::updateGreeterDisplay);
        connect(qGuiApp, &QGuiApplication::screenAdded, this, &InputPanelWindow::updateGreeterDisplay);
        connect(qGuiApp, &QGuiApplication::screenRemoved, this, &InputPanelWindow::updateGreeterDisplay);
    }
}

void InputPanelWindow::setGreeterDisplay(const QString &name)
{
    if (m_greeterDisplay == name) return;
    m_greeterDisplay = name;
    updateGreeterDisplay();
    emit greeterDisplayChanged();
}

void InputPanelWindow::updateGreeterDisplay()
{
    if (qEnvironmentVariableIntValue("FLLM_GREETER_KEYBOARD") != 1 || m_greeterDisplay.isEmpty()) return;
    for (auto *output : qGuiApp->screens()) {
        if (output->name() != m_greeterDisplay) continue;
        if (screen() != output) setScreen(output);
        setGeometry(output->geometry());
        return;
    }
}

QRect InputPanelWindow::interactiveRegion() const
{
    return m_interactiveRegion;
}

void InputPanelWindow::setInteractiveRegion(QRect interactiveRegion)
{
    if (interactiveRegion == m_interactiveRegion) {
        return;
    }
    m_interactiveRegion = interactiveRegion;
    Q_EMIT interactiveRegionChanged();

    // Set only a part of the window to be interactive
    // An empty QWindow mask means unrestricted input. Use an off-surface
    // region while the greeter overlay is hidden so clicks pass through.
    setMask(m_interactiveRegion.isEmpty() && qEnvironmentVariableIntValue("FLLM_GREETER_KEYBOARD") == 1
                ? QRegion(-2, -2, 1, 1) : QRegion(m_interactiveRegion));
}

void InputPanelWindow::showSettings()
{
    if (KSandbox::isInside()) {
        QProcess::startDetached(QStringLiteral("kcmshell6"), {QStringLiteral("kcm_plasmakeyboard")});
    } else {
        QDesktopServices::openUrl(QUrl(QStringLiteral("systemsettings:kcm_plasmakeyboard")));
    }
}

bool InputPanelWindow::initInputPanel(InputPanelRole::Role role)
{
    return initInputPanelIntegration(this, role);
}

#include "moc_inputpanelwindow.cpp"
