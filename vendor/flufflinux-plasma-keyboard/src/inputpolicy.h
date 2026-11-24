// SPDX-FileCopyrightText: 2026 FluffNet LLC
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#pragma once
#include "core.h"
#include <QtCore/Qt>
namespace InputPolicy {
inline Qt::InputMethodHints hints(uint32_t hint,uint32_t purpose,bool capitalization) {
    const Qt::InputMethodHint native[]{Qt::ImhNoPredictiveText,Qt::ImhSensitiveData,Qt::ImhNoAutoUppercase,Qt::ImhPreferLowercase,
        Qt::ImhPreferUppercase,Qt::ImhPreferLatin,Qt::ImhMultiLine,Qt::ImhDigitsOnly,Qt::ImhPreferNumbers,
        Qt::ImhDialableCharactersOnly,Qt::ImhUrlCharactersOnly,Qt::ImhEmailCharactersOnly,Qt::ImhDate,Qt::ImhTime};
    const auto flags=fllm_input_hints(hint,purpose,capitalization);Qt::InputMethodHints result;
    for(size_t i=0;i<sizeof(native)/sizeof(native[0]);++i)if(flags&(uint32_t(1)<<i))result|=native[i];
    return result;
}
}
