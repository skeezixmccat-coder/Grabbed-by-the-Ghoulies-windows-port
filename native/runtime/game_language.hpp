// Copyright (C) 2026 skeezixmccat-coder. SPDX-License-Identifier: GPL-2.0-only
#pragma once
#include <cstdint>
#include <cstring>

namespace game_language {
struct Entry { const char* code; uint32_t xbox_value; const char* meaning; };
// Original Xbox XC_LANGUAGE values; this title's supported disc contains only these five locales.
inline constexpr Entry supported[] = {
    {"en", 1, "XC_LANGUAGE: English"},
    {"fr", 4, "XC_LANGUAGE: French"},
    {"de", 3, "XC_LANGUAGE: German"},
    {"es", 5, "XC_LANGUAGE: Spanish"},
    {"it", 6, "XC_LANGUAGE: Italian"},
};
inline const Entry& Parse(const char* code) {
    if (code) for (const auto& entry : supported)
        if (std::strcmp(code,entry.code)==0) return entry;
    return supported[0];
}
}
