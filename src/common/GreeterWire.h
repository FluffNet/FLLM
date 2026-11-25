// SPDX-FileCopyrightText: 2026 FluffNet LLC
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "core.h"
#include <QLocalSocket>
#include <QPointer>
#include <memory>
// Qt transport only. Rust owns bounded partial input and decoded message state.
class GreeterWire : public QObject {
public:
    GreeterWire(QLocalSocket *socket,bool fromDaemon):QObject(socket),m_socket(socket),
        m_state(fllm_greeter_wire_new(fromDaemon),fllm_greeter_wire_free) {
        socket->setReadBufferSize(65536);
    }
    int next() {
        while(m_socket&&m_socket->state()==QLocalSocket::ConnectedState) {
            const int result=fllm_greeter_wire_next(m_state.get());
            if(result)return result;
            if(!m_socket->bytesAvailable())return 0;
            const auto room=fllm_greeter_wire_room(m_state.get());
            if(!room)return -1;
            auto chunk=m_socket->read(qint64(std::min(size_t(16384),room)));
            if(chunk.isEmpty())return 0;
            const bool accepted=fllm_greeter_wire_feed(m_state.get(),
                {reinterpret_cast<const unsigned char *>(chunk.constData()),size_t(chunk.size())});
            chunk.fill('\0');
            if(!accepted)return -1;
        }
        return 0;
    }
    QString text(size_t field) const{return qtText(fllm_greeter_wire_text(m_state.get(),field));}
    qint64 number(uint32_t field) const{return fllm_greeter_wire_number(m_state.get(),field);}
private:
    QPointer<QLocalSocket> m_socket;
    std::unique_ptr<FllmGreeterWire,decltype(&fllm_greeter_wire_free)> m_state;
};
