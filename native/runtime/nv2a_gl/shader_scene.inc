// Copyright (C) 2026 skeezixmccat-coder. SPDX-License-Identifier: GPL-2.0-only
// Effects for the scene at hand. Every effect of the disc is finished on the first start,
// but thousands of loaded programs slow each frame down (about 0.6 ms with 4,800) and take
// addresses. So they stay on disk, and when the title opens a bundle, the effects of that
// bundle are read by a thread and taken in by the GPU thread while it is idle, or a little
// in each frame. Only effects never drawn are dropped again (two scenes later): nothing else refers to them.
// One that is needed before it arrived is loaded on the spot (generate_shaders_dedup).
#include <deque>
#include <mutex>
extern "C" void Nv2aWakeGpuThread();
struct DiscProgram { uint32_t part[3]; std::vector<uint16_t> files; uint8_t kind; };
enum : uint8_t { kAway, kComing, kReady, kUsed };
static std::vector<std::string> g_disc_parts, g_disc_files; static std::vector<DiscProgram> g_disc_list;
static std::vector<std::vector<uint32_t>> g_file_effects; static std::unordered_map<std::string, uint32_t> g_file_index;
static std::unique_ptr<std::atomic<uint8_t>[]> g_scene_state; static std::unique_ptr<std::atomic<uint32_t>[]> g_file_scene;
static std::unordered_map<uint64_t, uint32_t> g_disc_by_hash;
struct SceneBinary { uint32_t effect; std::vector<char> data; };   // empty: could not be read
static std::mutex g_scene_lock; static std::deque<uint32_t> g_scene_opened; static std::deque<SceneBinary> g_scene_read;
static std::atomic<uint32_t> g_scene{1}, g_scene_swept{1}, g_scene_waiting{0}; static HANDLE g_scene_wake = nullptr; static std::atomic<bool> g_scene_on{false};
static std::atomic<long long> g_scene_at{0}; static std::vector<uint32_t> g_scene_taken; static std::atomic<int> g_scene_files{0}; static uint32_t g_scene_drawn = 0, g_scene_filled = 0;
static double SceneSince() { LARGE_INTEGER a, f; QueryPerformanceCounter(&a); QueryPerformanceFrequency(&f); return 1000.0 * (a.QuadPart - g_scene_at) / f.QuadPart; }
static double g_scene_worst = 0; static unsigned g_scene_slow = 0;
static unsigned g_scene_live = 0, g_scene_most = 0, g_scene_dropped = 0, g_scene_late = 0;

static std::string DiscText(uint32_t i, const std::string& scale) {
    const DiscProgram& d = g_disc_list[i]; std::string t; t.reserve(g_disc_parts[d.part[0]].size() + g_disc_parts[d.part[1]].size() + g_disc_parts[d.part[2]].size() + 2);
    t.append(g_disc_parts[d.part[0]]).append(1, '\x01').append(g_disc_parts[d.part[1]]).append(1, '\x01').append(g_disc_parts[d.part[2]]);
    return RecipeScale(t, scale);
}
static void DiscListTake(const DiscTexts& made) {
    g_disc_parts.clear(); g_disc_list.clear(); g_disc_files.clear();
    for (const auto* t : made.parts) g_disc_parts.push_back(RecipeScale(*t, "@"));
    for (const auto& [t, in] : made.programs) { DiscProgram d; memcpy(d.part, t.data(), 12); d.files = in.files; d.kind = in.kind; g_disc_list.push_back(std::move(d)); }
    for (uint32_t i = 0; const char* n = GhEffectFileName(i); ++i) g_disc_files.push_back(n);
}
// Order of loading, from how often each kind turned up in full play sessions (lab/tools/kinds.py):
// the plain ones 62-12 %, others 9-1 %, some never. Loading one in play can wait 10-35 ms for a
// busy graphics card, so every kind ever seen is loaded with its scene. Kind: moving lights 0-3, 4 tinted, 8 shadow shape,
// 0x10 fog, 0x20 picture not there yet, 0x40 alpha test left on, 0x80 plain-row picture.
constexpr unsigned kRare = 9;
static unsigned SceneRank(uint8_t k) {
    const unsigned light = k & 3; const bool tint = k & 4, soft = k & 8;
    const bool fog = k & 0x10, away = k & 0x20, rows = k & 0x80;
    if ((rows && (tint || (fog && !light && !soft))) || (soft && light && fog) || (away && ((tint && (light || soft)) || (soft && light)))) return kRare;   // never seen
    if (k & 0xc0 || (tint && (soft || !light)) || (soft && (light || away))) return tint && !soft ? 5 : 6;
    return tint ? (light == 1 ? 2 : 4) : soft ? 1 : light > 1 ? 3 : 0;
}
static DWORD WINAPI SceneReader(void*) {
    const std::string scale = std::to_string(Nv2aGlRenderScale()); std::vector<bool> seen(g_disc_list.size());
    for (;;) {
        WaitForSingleObject(g_scene_wake, INFINITE);
        for (;;) {
            uint32_t file; { std::lock_guard<std::mutex> hold(g_scene_lock); if (g_scene_opened.empty()) break; file = g_scene_opened.front(); g_scene_opened.pop_front(); }
            for (const uint32_t e : g_file_effects[file]) {
                const bool rare = SceneRank(g_disc_list[e].kind) == kRare;   // only read, so that Windows has it at hand
                uint8_t was = kAway; if (rare ? g_scene_state[e] != kAway || seen[e] : !g_scene_state[e].compare_exchange_strong(was, kComing)) continue;
                seen[e] = true;
                SceneBinary b{e}; wchar_t name[MAX_PATH + 64]; ShaderCacheName(DiscText(e, scale), name, _countof(name));
                FILE* f = nullptr; if (!_wfopen_s(&f, name, L"rb") && f) { fseek(f, 0, SEEK_END); const long n = ftell(f); fseek(f, 0, SEEK_SET); if (n > 12 && n < (64 << 20)) { b.data.resize(size_t(n)); if (fread(b.data.data(), 1, b.data.size(), f) != b.data.size()) b.data.clear(); } fclose(f); }
                if (rare) continue;
                { std::lock_guard<std::mutex> hold(g_scene_lock); g_scene_read.push_back(std::move(b)); } ++g_scene_waiting;
            }
            --g_scene_files; Nv2aWakeGpuThread();
        }
    }
}
// Any thread of the title.
extern "C" void Nv2aEffectFileOpened(const char* path) {
    if (!g_scene_on) return;
    std::string p = path; for (char& c : p) c = char(toupper(uint8_t(c)));
    const auto it = g_file_index.find(p.substr(p.rfind('\\') + 1)); if (it == g_file_index.end()) return;
    if (p.find("\\AID_SCRIPT\\") != std::string::npos && g_file_scene[it->second] != g_scene) {   // another scene begins
        LARGE_INTEGER a; QueryPerformanceCounter(&a); g_scene_at = a.QuadPart; ++g_scene;
    }
    g_file_scene[it->second] = g_scene.load();
    { std::lock_guard<std::mutex> hold(g_scene_lock); g_scene_opened.push_back(it->second); ++g_scene_files; } SetEvent(g_scene_wake);
}
static void SceneMarkUsed(ShaderBinding* b) {   // it was drawn: from now on it stays
    if (!b->ahead) return;
    if (g_scene_drawn != g_scene) if (g_scene_taken[b->ahead - 1] == g_scene) { g_scene_drawn = g_scene; Nv2aGlLog("effects: scene %u first drawn %.0f ms after its file was opened, %u still waiting", g_scene_drawn, SceneSince(), g_scene_waiting.load()); }
    { g_scene_state[b->ahead - 1] = kUsed; b->ahead = 0; }
}
static void SceneLate(uint32_t e, bool stored, long long from) {   // needed before it was there
    const uint8_t was = g_scene_state[e].exchange(kUsed); ++g_scene_late; LARGE_INTEGER now, fq; QueryPerformanceCounter(&now); QueryPerformanceFrequency(&fq);
    if (g_scene_late <= 300) Nv2aGlLog("effect late: %u, %s, %.1f ms (%.1f %.1f %.1f), kind %02x, state %u, scene %u, file %s (scene %u)", e, stored ? "loaded" : "not on disk", 1000.0 * (now.QuadPart - from) / fq.QuadPart, 1000.0 * g_binary_ticks[0] / fq.QuadPart, 1000.0 * g_binary_ticks[1] / fq.QuadPart, 1000.0 * g_binary_ticks[2] / fq.QuadPart, g_disc_list[e].kind, was, g_scene.load(), g_disc_files[g_disc_list[e].files[0]].c_str(), g_file_scene[g_disc_list[e].files[0]].load());
}
// Files the title opens in the middle of play have no loading screen: theirs are there from the start. They have a number for a name.
static bool SceneDemand(const std::string& n) { return n.size() == 8 && n.find_first_not_of("0123456789ABCDEF") == std::string::npos; }
static bool SceneWanted(uint32_t e) {   // this scene, the one before it, and what is always there
    for (const uint16_t f : g_disc_list[e].files) { const uint32_t s = g_file_scene[f]; if (s && (s + 1 >= g_scene || SceneDemand(g_disc_files[f]) || g_disc_files[f].rfind("COMMON", 0) == 0 || g_disc_files[f].find("_PLAYER_") != std::string::npos)) return true; }
    return false;
}
// GPU thread. One step: take in an effect, or drop one that is not wanted any more. False when nothing waits.
extern "C" bool Nv2aSceneEffect() {
    if (!g_scene_on) return false;
    static const std::string scale = std::to_string(Nv2aGlRenderScale());
    if (g_scene_waiting) {
        SceneBinary b; { std::lock_guard<std::mutex> hold(g_scene_lock); b = std::move(g_scene_read.front()); g_scene_read.pop_front(); } --g_scene_waiting;
        std::string key = DiscText(b.effect, scale);
        if (g_shaders_by_source.count(key)) { g_scene_state[b.effect] = kUsed; return true; }
        GLint before = 0; glGetIntegerv(GL_CURRENT_PROGRAM, &before);
        LARGE_INTEGER t0, t1, fq; QueryPerformanceFrequency(&fq); QueryPerformanceCounter(&t0);
        ShaderBinding* s = b.data.empty() ? nullptr : ShaderFromBinary(b.data.data(), b.data.size(), GL_INVALID_ENUM);
        glUseProgram(GLuint(before)); QueryPerformanceCounter(&t1);
        const double ms = 1000.0 * (t1.QuadPart - t0.QuadPart) / fq.QuadPart; g_scene_worst = std::max(g_scene_worst, ms); g_scene_slow += ms > 3;
        if (!s) { g_scene_state[b.effect] = kAway; return true; }   // built when first met, and stored again
        s->ahead = b.effect + 1; g_shaders_by_source[std::move(key)].push_back(s); g_scene_state[b.effect] = kReady; g_scene_taken[b.effect] = g_scene;
        g_scene_most = std::max(g_scene_most, ++g_scene_live);
        return true;
    }
    if (g_scene_filled != g_scene && g_scene_live) { g_scene_filled = g_scene; Nv2aGlLog("effects: scene %u nothing waiting %.0f ms after its file was opened", g_scene_filled, SceneSince()); }
    static uint32_t at = 0, sweeping = 1; static unsigned dropped = 0;
    if (g_scene_swept == g_scene) return false;
    if (sweeping != g_scene) { sweeping = g_scene; at = 0; }
    for (; at < g_disc_list.size(); ++at) {
        if (g_scene_state[at] != kReady || SceneWanted(at)) continue;
        const auto it = g_shaders_by_source.find(DiscText(at, scale));
        if (it != g_shaders_by_source.end() && it->second.size() == 1 && it->second.front()->ahead == at + 1) {
            ShaderBinding* s = it->second.front(); glDeleteProgram(s->gl_program); delete s->uniform_cache; free(s); g_shaders_by_source.erase(it);
            g_scene_state[at] = kAway; --g_scene_live; ++g_scene_dropped; ++dropped; ++at; return true;
        }
    }
    g_scene_swept = sweeping;
    Nv2aGlLog("effects: scene %u: %u loaded ahead (most %u), %u dropped, %u late so far; taking in: longest %.1f ms, %u over 3 ms", sweeping, g_scene_live, g_scene_most, dropped, g_scene_late, g_scene_worst, g_scene_slow); dropped = 0; g_scene_worst = 0; g_scene_slow = 0;
    return false;
}
// GPU thread, once a frame: a busy scene still gets its effects.
extern "C" void Nv2aSceneEffectsFrame() {
    if (!g_scene_on || (!g_scene_waiting && g_scene_swept == g_scene)) return;
    // Behind the loading screen it goes on for longer: the first one may wait for the graphics card to
    // finish its queue, those after it are then cheap. In play only a little, and never after a wait.
    LARGE_INTEGER a, b, fq; QueryPerformanceFrequency(&fq); if (!Nv2aSceneEffect()) return;
    const bool loading = g_scene_drawn != g_scene; QueryPerformanceCounter(&a);
    do { if (!Nv2aSceneEffect()) break; QueryPerformanceCounter(&b); } while ((b.QuadPart - a.QuadPart) * 1000 < fq.QuadPart * (loading ? 25 : 1));
}
// Finishes what is not on disk yet, without keeping it loaded.
static void SceneEffectsStart() {
    LARGE_INTEGER t0, t1, fq; QueryPerformanceCounter(&t0); QueryPerformanceFrequency(&fq);
    const uint32_t count = uint32_t(g_disc_list.size()); const std::string scale = std::to_string(Nv2aGlRenderScale());
    g_scene_state = std::make_unique<std::atomic<uint8_t>[]>(count); g_file_scene = std::make_unique<std::atomic<uint32_t>[]>(g_disc_files.size());
    for (uint32_t i = 0; i < g_disc_files.size(); ++i) g_file_index.emplace(g_disc_files[i], i);
    g_file_effects.resize(g_disc_files.size()); g_scene_taken.assign(count, 0);
    std::unordered_set<std::wstring> stored; { WIN32_FIND_DATAW d; wchar_t all[MAX_PATH + 64]; swprintf(all, _countof(all), L"%s\\*.bin", ShaderCacheDir()); const HANDLE h = FindFirstFileW(all, &d); if (h != INVALID_HANDLE_VALUE) { do if (d.nFileSizeLow > 12) stored.insert(d.cFileName); while (FindNextFileW(h, &d)); FindClose(h); } }
    std::vector<uint32_t> missing; unsigned tried = 0; bool refused = false;
    for (uint32_t i = 0; i < count; ++i) {
        for (const uint16_t f : g_disc_list[i].files) g_file_effects[f].push_back(i);
        const std::string key = DiscText(i, scale); const uint64_t h = RecipeHash(RecipeScale(key, "@")); g_recipe_known.insert(h); g_disc_by_hash[h] = i;   // play need not list them again
        wchar_t name[MAX_PATH + 64]; ShaderCacheName(key, name, _countof(name)); bool have = stored.count(wcsrchr(name, L'\\') + 1) != 0;
        if (have && tried < 3) {   // a driver may refuse what it stored earlier; then all are made again
            ++tried; if (ShaderBinding* b = ShaderCacheLoad(key, GL_INVALID_ENUM)) { glUseProgram(0); glDeleteProgram(b->gl_program); delete b->uniform_cache; free(b); } else refused = true;
        }
        if (!have) missing.push_back(i);
    }
    size_t widest = 0; for (auto& f : g_file_effects) {
        std::stable_sort(f.begin(), f.end(), [](uint32_t a, uint32_t b) { return SceneRank(g_disc_list[a].kind) < SceneRank(g_disc_list[b].kind); });
        widest = std::max(widest, size_t(std::count_if(f.begin(), f.end(), [](uint32_t e) { return SceneRank(g_disc_list[e].kind) != kRare; })));
    }
    if (refused) { missing.resize(count); for (uint32_t i = 0; i < count; ++i) missing[i] = i; }
    unsigned failed = 0; if (!missing.empty()) {
        g_prepare_total = int(missing.size()); g_prepare_done = 0; g_preparing = true; const size_t window = CompilerThreads() ? 48 : 1;   // bounded: this is a 32-bit process
        for (size_t at = 0; at < missing.size(); at += window) {
            const size_t end = std::min(missing.size(), at + window); std::vector<std::pair<std::string, GLuint>> now;
            for (size_t i = at; i < end; ++i) { std::string key = DiscText(missing[i], scale); const GLuint p = RecipeStart(key); now.emplace_back(std::move(key), p); }
            for (const auto& [key, p] : now) { GLint ok = 0; if (p) glGetProgramiv(p, GL_LINK_STATUS, &ok); if (ok) ShaderCacheStore(key, p); else ++failed; if (p) glDeleteProgram(p); ++g_prepare_done; }
        }
        g_preparing = false;
    }
    glUseProgram(0); while (glGetError() != GL_NO_ERROR) {}
    g_scene_wake = CreateEventW(nullptr, FALSE, FALSE, nullptr); const HANDLE t = CreateThread(nullptr, 0x40000, SceneReader, nullptr, STACK_SIZE_PARAM_IS_A_RESERVATION, nullptr);
    if (t) { CloseHandle(t); g_scene_on = true;
        // The opening always comes first and starts at once: its effects need not wait for the title to ask.
        std::vector<std::string> first = {"COMMON.BNL", "GHOULIES_ATTRACTSEQUENCE_FINAL1.BNL", "GHOULIES_ATTRACTSEQUENCE_FINAL2.BNL"}; for (const auto& n : g_disc_files) if (SceneDemand(n)) first.push_back(n);
        for (const auto& n : first) if (const auto it = g_file_index.find(n); it != g_file_index.end()) { g_file_scene[it->second] = 1; std::lock_guard<std::mutex> hold(g_scene_lock); g_scene_opened.push_back(it->second); ++g_scene_files; }
        SetEvent(g_scene_wake); g_scene_at = t0.QuadPart;
        for (const ULONGLONG from = GetTickCount64(); (g_scene_files || g_scene_waiting) && GetTickCount64() - from < 5000;) if (!g_scene_waiting) Sleep(1); else Nv2aSceneEffect();
    }
    QueryPerformanceCounter(&t1);
    Nv2aGlLog("effects (from the disc): %u on disk, %zu built, %u failed before start in %.0f ms; at most %zu in one file%s", count - unsigned(missing.size()), missing.size() - failed, failed, 1000.0 * (t1.QuadPart - t0.QuadPart) / fq.QuadPart, widest, refused ? "; the driver refused the stored ones" : "");
}
