// SPDX-FileCopyrightText: 2021 Pier Luigi Fiorini <pierluigi.fiorini@gmail.com>
// SPDX-FileCopyrightText: 2026 FluffNet LLC
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QObject>
#include <QTimer>
#include <memory>
#include "rust/x11.h"
namespace PLASMALOGIN {
class XOrgUserHelper : public QObject {
    Q_OBJECT
public:
    explicit XOrgUserHelper(QObject *parent=nullptr);
    void start(const QString &sessionCommand);
    void stop();
Q_SIGNALS:
    void finished(int status);
private:
    QTimer m_timer;
    std::unique_ptr<FllmX11,decltype(&fllm_x11_free)> m_state{nullptr,fllm_x11_free};
};
}
