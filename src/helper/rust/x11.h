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
