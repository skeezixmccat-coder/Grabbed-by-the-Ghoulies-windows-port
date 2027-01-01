// Copyright (C) 2026 skeezixmccat-coder. SPDX-License-Identifier: GPL-2.0-only
// The title's own 24 vertex and 20 colour programs and Direct3D's screen program, collected right after it makes them.
struct BuiltInUse { uint8_t vertex, colour, fog, alpha, soft, two_sided, rect, primitive, wide, clear; };   // 255: none, fixed function
static const uint8_t kPlainColour = 40;   // 40..: Direct3D's own settings when no colour program is set
#include "built_in_uses.inc"
// {vertex colour}, {picture}, {picture x vertex colour} twice, {picture, alpha x vertex alpha}
static void PlainColour(int which, EffectSource& e) {
    static const uint32_t in[5][2] = {{0x04200000, 0x14200000}, {0x04080000, 0x14180000}, {0x04080420, 0x14181420}, {0x04200408, 0x14201418}, {0x08200000, 0x18140000}};
    e.control = 1; e.stages = which ? 1 : 0; e.other = 0x210000; e.ri[0] = in[which][0]; e.ai[0] = in[which][1]; e.ro[0] = e.ao[0] = 0xc00;
}
static void BuiltInTexts(DiscTexts& out, const EffectSource& c, const BuiltInUse& u) {
    auto s = std::make_unique<ShaderState>(); EffectSource e = c; e.alpha_test = u.alpha != 0; EffectState(*s, e, u.fog != 0);
    s->psh.soft_shadow = u.soft; s->psh.two_sided_lighting = u.two_sided != 0; for (int i = 0; i < 4; ++i) s->psh.rect_tex[i] = u.rect >> i & 1;
    s->psh.alphakill[0] = u.clear == 1; if (u.clear == 2) s->psh.shader_stage_program &= ~31u;   // no picture bound yet
    s->primitive_mode = (enum ShaderPrimitiveMode)u.primitive; s->wide_lines = u.wide != 0; EffectTexts(out, *s);
}
extern "C" uint32_t GhBuiltInVertex(uint32_t i, const uint32_t** program);
extern "C" bool GhBuiltInColour(uint32_t i, EffectSource* e);
static bool BuiltInSource(EffectSource& e, const BuiltInUse& u) {
    e = {}; if (u.vertex != 255 && !(e.count = GhBuiltInVertex(u.vertex, &e.program))) return false;
    if (u.colour < kPlainColour) return GhBuiltInColour(u.colour, &e) && (e.control & 0xff);
    PlainColour(u.colour - kPlainColour, e); return true;
}
// GPU thread; the title waits, before it has drawn anything.
extern "C" void Nv2aPrepareBuiltIns() {
    if (!RecipesOn() || getenv("GH_NO_DISC_EFFECTS")) return;
    DiscTexts made; unsigned absent = 0;
    for (const BuiltInUse& u : kBuiltInUses) { EffectSource e; if (BuiltInSource(e, u)) BuiltInTexts(made, e, u); else ++absent; }
    if (absent) Nv2aGlLog("effects: %u built-in uses could not be prepared", absent);
    std::vector<std::string> texts; for (const auto& [p, in] : made.programs) { texts.push_back(RecipeScale(made.text(p), "@")); g_recipe_known.insert(RecipeHash(texts.back())); }
    if (const char* n = getenv("GH_EFFECT_DUMP")) {   // tests only: what was really prepared, for lab/tools/rest.py
        if (FILE* f = _fsopen(n, "wb", _SH_DENYWR)) { for (const auto& t : texts) RecipeWrite(f, t); fclose(f); }
    }
    PrepareTexts(texts, "built in");
}
