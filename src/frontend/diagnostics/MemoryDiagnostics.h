// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <QObject>
#include <QTimer>
#include <QtGlobal>
extern "C" void fllm_memory_count(unsigned kind, bool add);
extern "C" void fllm_memory_event(unsigned phase, quint64 output, int controls, int screenOff);
namespace MemoryDiagnostics {
// QObject lifetime observation only. No object ownership or strong references.
inline void track(QObject *object, unsigned kind) {
    if (!object) return;
    fllm_memory_count(kind, true);
    QObject::connect(object, &QObject::destroyed, [kind] { fllm_memory_count(kind, false); });
}
inline quint64 nextOutput() { static quint64 id = 0; return ++id; }
inline void timer(QObject *owner) {
    auto *timer = new QTimer(owner);
    QObject::connect(timer, &QTimer::timeout, owner, [] { fllm_memory_event(4, 0, -1, -1); });
    timer->start(60000);
}
}
extern "C" size_t fllm_pending_incident(unsigned char *, size_t);
extern "C" void fllm_dismiss_incident(const unsigned char *, size_t);
extern "C" bool fllm_plain_wallpaper();
extern "C" bool fllm_plain_greeter();
