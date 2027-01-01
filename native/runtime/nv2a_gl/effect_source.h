// Copyright (C) 2026 skeezixmccat-coder. SPDX-License-Identifier: GPL-2.0-only
// One effect described without its text: vertex program and colour settings.
#pragma once
#include <stdint.h>
struct EffectSource {
    const uint32_t* program; uint32_t count;               // four words per instruction
    uint32_t control, stages, other, final0, final1;       // register combiners, as the console stores them
    uint32_t ri[8], ro[8], ai[8], ao[8];
    bool alpha_test, silhouette;                           // silhouette: may also draw a character's shadow shape
    bool tint, fog, book, lamp, lamp_one;                         // may be tinted or faded; seen outdoors; may show a book page; drawn with moving lights
    uint8_t light;                                         // 0 none, or one to three moving lights
    uint8_t special;                                       // stages whose texture is supplied during play
    const uint16_t* files; uint32_t file_count;   // where on the disc it was found (GhEffectFileName)
};
typedef void (*EffectSink)(void* user, const EffectSource*);
