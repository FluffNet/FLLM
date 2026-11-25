// SPDX-FileCopyrightText: 2021 Pier Luigi Fiorini <pierluigi.fiorini@gmail.com>
// SPDX-FileCopyrightText: 2026 FluffNet LLC
// SPDX-License-Identifier: GPL-2.0-or-later
#include "xorguserhelper.h"
#include "Constants.h"
#include "MainConfigLoader.h"
#include <QDebug>
#include <QFile>
#include <QProcess>
#include <vector>
namespace PLASMALOGIN {
static FllmBytes bytes(const QByteArray &value) {
    return {reinterpret_cast<const unsigned char *>(value.constData()),size_t(value.size())};
}
struct Arguments {
    std::vector<QByteArray> storage;
    std::vector<FllmBytes> values;
    explicit Arguments(const QStringList &list) {
        for (const auto &value:list) storage.push_back(QFile::encodeName(value));
        for (const auto &value:storage) values.push_back(bytes(value));
    }
};
XOrgUserHelper::XOrgUserHelper(QObject *parent):QObject(parent) {
    m_timer.setInterval(20);
    connect(&m_timer,&QTimer::timeout,this,[this] {
        const int result=fllm_x11_tick(m_state.get());
        if (!result) return;
        m_timer.stop();
        if (result<0) {
            const auto error=fllm_x11_error(m_state.get());
            qCritical().noquote()<<QString::fromUtf8(reinterpret_cast<const char *>(error.data),qsizetype(error.len));
        }
        Q_EMIT finished(result<0?1:0);
    });
}
void XOrgUserHelper::start(const QString &sessionCommand) {
    if (m_state) return;
    const QByteArray directory=qgetenv("XDG_RUNTIME_DIR"),seat=qgetenv("XDG_SEAT"),vt=qgetenv("XDG_VTNR");
    const QByteArray setup=DATA_INSTALL_DIR "/scripts/Xsetup",stop=DATA_INSTALL_DIR "/scripts/Xstop";
    const Arguments server(QStringList{PlasmaLogin::config()->x11ServerPath()}+
        PlasmaLogin::config()->x11ServerArguments().split(QLatin1Char(' '),Qt::SkipEmptyParts));
    const Arguments client(QProcess::splitCommand(sessionCommand));
    const FllmX11Configuration configuration{bytes(directory),bytes(seat),bytes(vt),
        server.values.data(),server.values.size(),client.values.data(),client.values.size(),bytes(setup),bytes(stop)};
    m_state.reset(fllm_x11_new(&configuration));
    if (!m_state) {
        qCritical()<<"The rootless X11 helper cannot run as root";
        QTimer::singleShot(0,this,[this] { Q_EMIT finished(1); });
        return;
    }
    fllm_x11_start(m_state.get());
    m_timer.start();
}
void XOrgUserHelper::stop() {
    if (m_state) fllm_x11_stop(m_state.get());
}
}
#include "moc_xorguserhelper.cpp"
