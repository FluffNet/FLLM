// SPDX-FileCopyrightText: 2026 FluffNet LLC
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "core.h"
struct FllmXAuth;
extern "C" {
FllmXAuth *fllm_xauth_new(FllmBytes);
void fllm_xauth_free(FllmXAuth *);
bool fllm_xauth_directory(FllmXAuth *,FllmBytes);
FllmBytes fllm_xauth_field(const FllmXAuth *,uint32_t);
bool fllm_xauth_setup(FllmXAuth *);
bool fllm_xauth_add(FllmXAuth *,FllmBytes);
bool fllm_xauth_write(FllmBytes,FllmBytes,FllmBytes);
}

struct FllmX11;
struct FllmX11Configuration {
    FllmBytes directory,seat,vt;
    const FllmBytes *server; size_t server_len;
    const FllmBytes *client; size_t client_len;
    FllmBytes setup,stop;
};
extern "C" {
FllmX11 *fllm_x11_new(const FllmX11Configuration *);
bool fllm_x11_start(FllmX11 *);
int fllm_x11_tick(FllmX11 *);
void fllm_x11_stop(FllmX11 *);
FllmBytes fllm_x11_error(const FllmX11 *);
void fllm_x11_free(FllmX11 *);
}
