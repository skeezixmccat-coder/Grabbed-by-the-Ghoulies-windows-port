// Copyright (C) 2026 skeezixmccat-coder. SPDX-License-Identifier: GPL-2.0-only
// First start: effects this PC has never met are worked out from the player's own
// disc (../effect_disc.inc) and compiled before the title runs, so a new player does
// not meet a compile pause in play. The texts come from the same generators as in play.
// Finished effects stay on disk; shader_scene.inc loads those a scene needs.
// The list is kept in shader-disc.bin and made again only for another disc or build.
// GH_NO_DISC_EFFECTS=1 turns this off.
#include <array>
#include <map>
#include <memory>
#include <set>
#include <string_view>
#include "effect_source.h"
extern "C" const char* GhEffectsFromDisc(EffectSink sink, void* user);
extern "C" uint64_t GhDiscStamp();
extern "C" const char* GhEffectFileName(uint32_t i);

struct DiscTexts {   // whole programs as part numbers: the same halves come back many times
    std::unordered_map<std::string, uint32_t> index; std::vector<const std::string*> parts;
    struct In { std::vector<uint16_t> files; uint8_t kind = 0xff; };
    std::map<std::array<uint32_t, 3>, In> programs;   // the disc files each belongs to, and what kind of use it is for
    uint8_t kind = 0;
    std::vector<uint16_t> files;   // those of the material being worked out
    uint32_t part(QString* q) {
        std::string t = q ? qstring_get_str(q) : ""; if (q) qobject_unref(q);
        const auto [it, fresh] = index.emplace(std::move(t), uint32_t(parts.size())); if (fresh) parts.push_back(&it->first);
        return it->second;
    }
    std::string text(const std::array<uint32_t, 3>& p) const { return *parts[p[0]] + '\x01' + *parts[p[1]] + '\x01' + *parts[p[2]]; }
};
static void EffectState(ShaderState& s, const EffectSource& e, bool fog) {
    memset(&s, 0, sizeof s);
    s.psh.combiner_control = e.control; s.psh.shader_stage_program = e.stages; s.psh.other_stage_input = e.other;
    // With no final combiner named, the title's Direct3D sets one that depends on fog alone.
    const bool plain = !e.final0 && !e.final1;
    s.psh.final_inputs_0 = plain ? (fog ? 0x130c0300u : 0xcu) : e.final0; s.psh.final_inputs_1 = plain ? 0x1c80u : e.final1;
    memcpy(s.psh.rgb_inputs, e.ri, 32); memcpy(s.psh.rgb_outputs, e.ro, 32); memcpy(s.psh.alpha_inputs, e.ai, 32); memcpy(s.psh.alpha_outputs, e.ao, 32);
    s.psh.alpha_test = e.alpha_test; s.psh.alpha_func = (enum PshAlphaFunc)4; s.psh.window_clip_count = 1;
    s.vertex_program = e.count != 0; s.fixed_function = !e.count; s.fog_enable = fog;
    s.primitive_mode = (enum ShaderPrimitiveMode)6;
    if (e.count) { memcpy(s.program_data, e.program, e.count * 16u); s.program_length = int(e.count); }
}
static void EffectTexts(DiscTexts& out, const ShaderState& s) {
    QStringScope strings; GLenum prim = 0; QString* g = generate_geometry_shader(s.polygon_front_mode, s.polygon_back_mode, s.primitive_mode, &prim, s.wide_lines);
    QString* v = generate_vertex_shader(s, g ? 'v' : 'g');
    const uint32_t a = out.part(g), b = out.part(v), c = out.part(psh_translate(s.psh)); auto& to = out.programs[{a, b, c}]; to.kind = std::min(to.kind, out.kind); auto& in = to.files; for (uint16_t x : out.files) if (std::find(in.begin(), in.end(), x) == in.end()) in.push_back(x);
}
// As the title's 0xf7420: one more combiner stage mixes in a tint and scales the alpha, when there is room.
static bool EffectTint(EffectSource& e) {
    const uint32_t n = e.control & 0xff; if (n >= 7) return false;
    e.ri[n] = 0xcc22c1c2u; e.ro[n] = 0xc00; e.ai[n] = 0xdc111010u; e.ao[n] = 0xc0; e.control = (e.control & ~0xffu) | (n + 1); return true;
}
static void EffectFromDisc(void* user, const EffectSource* source) {
    DiscTexts& out = *static_cast<DiscTexts*>(user); out.files.assign(source->files, source->files + source->file_count); auto s = std::make_unique<ShaderState>();
    for (int tint = 0; tint < (source->tint ? 2 : 1); ++tint) {
        EffectSource e = *source; if (tint && !EffectTint(e)) continue;
        for (int fog = 0; fog < (e.fog && !tint ? 2 : 1); ++fog) for (int soft = 0; soft < (e.silhouette && !(tint && e.lamp) ? 2 : 1); ++soft) {
            const uint8_t kind = uint8_t(e.light | tint << 2 | soft << 3 | fog << 4); out.kind = kind;
            EffectState(*s, e, fog != 0); s->psh.soft_shadow = uint8_t(soft); EffectTexts(out, *s);
            uint32_t used = 0; for (int i = 0; i < 4; ++i) if (e.stages >> (5 * i) & 31) used |= 1u << i;
            if (e.special) {   // the picture for this stage may not exist yet
                for (int i = 0; i < 4; ++i) if (e.special >> i & 1) s->psh.shader_stage_program &= ~(31u << (5 * i));
                out.kind = kind | 0x20; EffectTexts(out, *s); s->psh.shader_stage_program = e.stages;
            }
            // Alpha test is sometimes still on from the draw before; met only with a single lamp.
            if (source->lamp_one && !tint && !fog && !soft && !e.alpha_test) { out.kind = kind | 0x40; s->psh.alpha_test = true; EffectTexts(out, *s); s->psh.alpha_test = false; }
            // Pictures kept as plain rows: what the title draws itself, television screens, book pages.
            for (const uint32_t rows : {1u, 2u, 4u, 8u, 12u}) if ((rows & used) == rows && (rows == e.special || (rows == 1 && used == 1) || (e.book && !tint))) {
                for (int i = 0; i < 4; ++i) s->psh.rect_tex[i] = rows >> i & 1; out.kind = kind | 0x80; EffectTexts(out, *s);
            }
        }
    }
}
#include "shader_scene.inc"
static uint64_t DiscListStamp() {   // this build and this disc
    HMODULE m = nullptr; GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCWSTR)&DiscListStamp, &m);
    const auto* base = reinterpret_cast<const uint8_t*>(m); const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(base + reinterpret_cast<const IMAGE_DOS_HEADER*>(base)->e_lfanew);
    return GhDiscStamp() * 1099511628211ull ^ (uint64_t(nt->FileHeader.TimeDateStamp) << 32 | nt->OptionalHeader.SizeOfImage);
}
static void DiscListPath(wchar_t* out, size_t cap, const wchar_t* tail) { swprintf(out, cap, L"%s\\..\\shader-disc.bin%s", ShaderCacheDir(), tail); }
static bool DiscListRead(uint64_t stamp) {
    wchar_t p[MAX_PATH + 64]; DiscListPath(p, _countof(p), L""); FILE* f = nullptr; if (_wfopen_s(&f, p, L"rb") || !f) return false;
    std::string all; { fseek(f, 0, SEEK_END); const long n = ftell(f); fseek(f, 0, SEEK_SET); if (n > 32 && n < (256 << 20)) { all.resize(size_t(n)); if (fread(all.data(), 1, all.size(), f) != all.size()) all.clear(); } } fclose(f);
    if (all.empty()) return false;
    uint64_t sum; memcpy(&sum, all.data() + all.size() - 8, 8); all.resize(all.size() - 8); if (RecipeHash(all) != sum) { Nv2aGlLog("effects: the list from the disc was damaged; making it again"); return false; }
    size_t at = 0; const auto get = [&](void* v, size_t n) { if (at + n > all.size()) return false; memcpy(v, all.data() + at, n); at += n; return true; };
    uint32_t magic = 0, parts = 0, programs = 0; uint64_t was = 0; if (!get(&magic, 4) || magic != 0x32445347u /* GSD2 */ || !get(&was, 8) || was != stamp || !get(&parts, 4) || !get(&programs, 4)) return false;
    std::vector<std::string> part; std::vector<DiscProgram> list; std::vector<std::string> names;
    for (uint32_t i = 0; i < parts; ++i) { uint32_t n; if (!get(&n, 4) || n > all.size() - at) return false; part.emplace_back(all, at, n); at += n; }
    for (uint32_t i = 0; i < programs; ++i) {
        DiscProgram d; uint32_t n; if (!get(d.part, 12) || !get(&n, 4) || (n & 0xffffff) > 0xffff || d.part[0] >= parts || d.part[1] >= parts || d.part[2] >= parts) return false;
        d.kind = uint8_t(n >> 24); n &= 0xffff; d.files.resize(n); if (!get(d.files.data(), n * 2)) return false; list.push_back(std::move(d));
    }
    while (at < all.size()) { uint32_t n; if (!get(&n, 4) || n > all.size() - at) return false; names.emplace_back(all, at, n); at += n; }
    for (const auto& d : list) for (uint16_t f : d.files) if (f >= names.size()) return false;
    g_disc_parts = std::move(part); g_disc_list = std::move(list); g_disc_files = std::move(names); return true;
}
static void DiscListWrite(uint64_t stamp, const DiscTexts& d) {
    std::string all; const auto put = [&](const void* v, size_t n) { all.append(static_cast<const char*>(v), n); };
    const uint32_t magic = 0x32445347u, parts = uint32_t(d.parts.size()), programs = uint32_t(d.programs.size()); put(&magic, 4); put(&stamp, 8); put(&parts, 4); put(&programs, 4);
    for (const auto* t : d.parts) { const std::string s = RecipeScale(*t, "@"); const uint32_t n = uint32_t(s.size()); put(&n, 4); put(s.data(), n); }
    for (const auto& [t, in] : d.programs) { put(t.data(), 12); const uint32_t n = uint32_t(in.files.size()) | uint32_t(in.kind) << 24; put(&n, 4); put(in.files.data(), in.files.size() * 2); }
    for (uint32_t i = 0; const char* name = GhEffectFileName(i); ++i) { const uint32_t n = uint32_t(strlen(name)); put(&n, 4); put(name, n); }
    const uint64_t sum = RecipeHash(all); put(&sum, 8);
    wchar_t p[MAX_PATH + 64], tmp[MAX_PATH + 64]; DiscListPath(p, _countof(p), L""); DiscListPath(tmp, _countof(tmp), L".tmp"); FILE* f = nullptr;
    if (_wfopen_s(&f, tmp, L"wb") || !f) return;
    bool ok = fwrite(all.data(), 1, all.size(), f) == all.size(); ok = fclose(f) == 0 && ok;
    if (!ok || !MoveFileExW(tmp, p, MOVEFILE_REPLACE_EXISTING)) DeleteFileW(tmp);
}
// GPU thread, once the title is in memory but not started.
extern "C" void Nv2aPrepareDiscEffects() {
    if (!RecipesOn()) return;
    if (!getenv("GH_NO_DISC_EFFECTS")) {
        const uint64_t stamp = DiscListStamp();
        if (!DiscListRead(stamp)) {
            g_prepare_total = g_prepare_done = 0; g_preparing = true;   // the note says the disc is being read
            LARGE_INTEGER t0, t1, fq; QueryPerformanceCounter(&t0); QueryPerformanceFrequency(&fq);
            DiscTexts made; const char* why = GhEffectsFromDisc(EffectFromDisc, &made);
            g_preparing = false;
            QueryPerformanceCounter(&t1);
            if (why) Nv2aGlLog("effects: NOT prepared from the disc: %s. Each one is made when first met.", why);
            else {
                Nv2aGlLog("effects: %zu worked out from the disc (%zu halves) in %.0f ms", made.programs.size(), made.parts.size(), 1000.0 * (t1.QuadPart - t0.QuadPart) / fq.QuadPart);
                DiscListWrite(stamp, made); DiscListTake(made);
            }
        }
        if (!g_disc_list.empty()) SceneEffectsStart();
    }
    auto recipes = RecipeRead(); if (!recipes.empty()) PrepareTexts(recipes, "met before");   // only those the disc does not give
}
#include "shader_built_in.inc"
