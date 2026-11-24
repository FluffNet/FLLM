// SPDX-FileCopyrightText: 2026 FluffNet LLC
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstddef>
#include <cstdint>
#include <security/pam_appl.h>
struct FllmPam;
extern "C" {
bool fllm_pam_login_start(FllmPam *, const char *, bool, bool);
bool fllm_pam_login_authenticate(FllmPam *);
bool fllm_pam_login_open(FllmPam *, const char *, const char *, const char *const *, size_t);
bool fllm_pam_login_cleanup(FllmPam *);
uint32_t fllm_pam_login_error_kind(const FllmPam *);
FllmPam *fllm_pam_new(const pam_conv *);
void fllm_pam_free(FllmPam *);
bool fllm_pam_start(FllmPam *,const char *,const char *);
bool fllm_pam_call(FllmPam *,uint32_t,int32_t);
bool fllm_pam_open(const FllmPam *);
void fllm_pam_silent(FllmPam *,bool);
const char *fllm_pam_error(const FllmPam *);
int32_t fllm_pam_result(const FllmPam *);
const void *fllm_pam_item(FllmPam *,int32_t);
bool fllm_pam_set_item(FllmPam *,int32_t,const void *);
bool fllm_pam_putenv(FllmPam *,const char *);
size_t fllm_pam_readenv(FllmPam *);
const char *fllm_pam_env(const FllmPam *,size_t);
void fllm_pam_clearenv(FllmPam *);
}
