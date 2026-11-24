/*
 * QDataStream implementation for safe socket operation
 * SPDX-FileCopyrightText: 2014 Martin Bříza <mbriza@redhat.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 */

#include "SafeDataStream.h"

#include <QIODevice>
#include <QtCore/QDebug>
#include "core.h"
#include <memory>

namespace PLASMALOGIN
{
SafeDataStream::SafeDataStream(QIODevice *device)
    : QDataStream(&m_data,QIODevice::ReadWrite),m_device(device)
{
}
SafeDataStream::~SafeDataStream()
{
    m_data.fill('\0');
}
void SafeDataStream::send()
{
    unsigned char header[8];
    if (status()!=QDataStream::Ok || !m_device || !m_device->isOpen()
        || !fllm_auth_frame_header(size_t(m_data.size()),header)) {
        setStatus(QDataStream::WriteFailed);
        return;
    }
    const auto write = [this](const char *bytes,qint64 length) {
        qint64 offset=0;
        while(offset<length) {
            const auto written=m_device->write(bytes+offset,length-offset);
            if (written<0 || !m_device->isOpen()) return false;
            offset+=written;
            if (!written && !m_device->waitForBytesWritten(-1)) return false;
        }
        while(m_device->bytesToWrite()>0) {
            if (!m_device->waitForBytesWritten(-1)) return false;
        }
        return true;
    };
    if (!write(reinterpret_cast<const char *>(header),8) || !write(m_data.constData(),m_data.size())) {
        setStatus(QDataStream::WriteFailed);
        qCritical() << "Auth: SafeDataStream: Could not write the complete message";
        return;
    }
    reset();
}
void SafeDataStream::receive()
{
    reset();
    const std::unique_ptr<FllmAuthFrame,decltype(&fllm_auth_frame_free)> frame(fllm_auth_frame_new(),fllm_auth_frame_free);
    while (!fllm_auth_frame_done(frame.get())) {
        if (!m_device || !m_device->isOpen()
            || (!m_device->bytesAvailable() && !m_device->waitForReadyRead(-1))) {
            setStatus(QDataStream::ReadPastEnd);
            return;
        }
        const auto need=fllm_auth_frame_need(frame.get());
        auto bytes=m_device->read(qint64(need));
        if (bytes.isEmpty()) {
            setStatus(QDataStream::ReadPastEnd);
            return;
        }
        const bool accepted=fllm_auth_frame_feed(frame.get(),{reinterpret_cast<const unsigned char *>(bytes.constData()),size_t(bytes.size())});
        bytes.fill('\0');
        if (!accepted) {
            setStatus(QDataStream::ReadCorruptData);
            return;
        }
    }
    const auto bytes=fllm_auth_frame_data(frame.get());
    m_data=QByteArray(reinterpret_cast<const char *>(bytes.data),qsizetype(bytes.len));
}
void SafeDataStream::reset()
{
    m_data.fill('\0');
    m_data.clear();
    device()->reset();
    resetStatus();
}
}
