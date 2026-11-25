// SPDX-FileCopyrightText: 2026 FluffNet LLC
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "core.h"
#include <QBuffer>
#include <QTextStream>
namespace FllmFileText {
// Bounded original file reads are Rust-owned. Keep Qt's existing BOM/newline
// decoding for KConfig/KAuth QString transport rather than changing formats.
inline QString text(const FllmSettingsContent *content) {
    const auto value=fllm_settings_content_bytes(content);
    QByteArray bytes(reinterpret_cast<const char *>(value.data),qsizetype(value.len));
    QBuffer buffer(&bytes);buffer.open(QIODevice::ReadOnly|QIODevice::Text);
    QTextStream stream(&buffer);return stream.readAll();
}
}
