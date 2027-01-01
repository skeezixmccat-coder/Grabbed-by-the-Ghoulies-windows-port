// Copyright (C) 2026 skeezixmccat-coder. SPDX-License-Identifier: GPL-2.0-only
// Effect preparation. The binary cache only helps on the same driver, and even a
// cached program costs time when it first appears, so a room that brings in
// ninety at once still hitched. Every program the game has ever used here is
// also remembered as its generated GLSL ("recipe"), which no driver update
// invalidates. At start-up all of them are loaded, or compiled in parallel when
// the driver has changed, before the title runs.
// The recipes are derived from the player's own game: they stay on this PC.
// GH_NO_PREPARE=1 turns this off; deleting shader-recipes.bin starts afresh.
#include <unordered_set>
typedef void (APIENTRY* MaxCompilerThreadsFn)(GLuint);
static const char kPointScale[] = "  gl_PointSize *= ";
static FILE* g_recipe_file = nullptr;
static std::unordered_set<uint64_t> g_recipe_known;
static std::atomic<int> g_prepare_total{0}, g_prepare_done{0};   // progress window
static std::atomic<bool> g_preparing{false};
extern "C" bool Nv2aPrepareProgress(int* done, int* total) { *done = g_prepare_done; *total = g_prepare_total; return g_preparing; }

static uint64_t RecipeHash(const std::string& t) {
    uint64_t a = 1469598103934665603ull; for (unsigned char c : t) a = (a ^ c) * 1099511628211ull; return a;
}
// The render scale is the only setting written into the text; "@" stands for it.
static std::string RecipeScale(const std::string& t, const std::string& scale) {
    const size_t at = t.find(kPointScale); if (at == std::string::npos) return t;
    const size_t from = at + sizeof kPointScale - 1, to = t.find(".0;", from);
    return to == std::string::npos ? t : t.substr(0, from) + scale + t.substr(to);
}
static bool RecipesOn() { static const bool on = !getenv("GH_NO_PREPARE") && ShaderCacheDir(); return on; }
static void RecipePath(wchar_t* out, size_t cap) { swprintf(out, cap, L"%s\\..\\shader-recipes.bin", ShaderCacheDir()); }
static bool RecipeWrite(FILE* f, const std::string& text) {
    const uint64_t h = RecipeHash(text); const uint32_t head[4] = {0x31525347u /* GSR1 */, uint32_t(text.size()), uint32_t(h), uint32_t(h >> 32)};
    return fwrite(head, 1, sizeof head, f) == sizeof head && fwrite(text.data(), 1, text.size(), f) == text.size() && !fflush(f);
}
static void RecipeRemember(const std::string& key) {
    if (!RecipesOn()) return;
    const std::string text = RecipeScale(key, "@");
    if (!g_recipe_known.insert(RecipeHash(text)).second) return;
    if (!g_recipe_file) { wchar_t p[MAX_PATH + 64]; RecipePath(p, _countof(p)); g_recipe_file = _wfsopen(p, L"ab", _SH_DENYWR); if (!g_recipe_file) return; }
    RecipeWrite(g_recipe_file, text);
}
static std::vector<std::string> RecipeRead() {
    std::vector<std::string> out; wchar_t p[MAX_PATH + 64]; RecipePath(p, _countof(p));
    FILE* f = nullptr; if (_wfopen_s(&f, p, L"rb") || !f) return out;
    bool damaged = false;
    for (;;) {
        uint32_t head[4]; const size_t got = fread(head, 1, sizeof head, f);
        if (!got) break;
        std::string text;
        if (got != sizeof head || head[0] != 0x31525347u || !head[1] || head[1] > (4u << 20)) { damaged = true; break; }
        text.resize(head[1]);
        const bool whole = fread(text.data(), 1, text.size(), f) == text.size();
        const uint64_t h = RecipeHash(text);
        if (!whole || uint32_t(h) != head[2] || uint32_t(h >> 32) != head[3]) { damaged = true; break; }
        if (g_recipe_known.insert(h).second) out.push_back(std::move(text));
    }
    fclose(f);
    if (damaged) {   // a game killed mid-write: keep the good records
        wchar_t tmp[MAX_PATH + 80]; swprintf(tmp, _countof(tmp), L"%s.tmp", p);
        FILE* w = nullptr; if (_wfopen_s(&w, tmp, L"wb") || !w) return out;
        bool ok = true; for (const auto& t : out) ok = ok && RecipeWrite(w, t);
        ok = fclose(w) == 0 && ok;
        if (!ok || !MoveFileExW(tmp, p, MOVEFILE_REPLACE_EXISTING)) DeleteFileW(tmp);
        Nv2aGlLog("effects: recipe file was damaged; kept %zu good entries", out.size());
    }
    return out;
}
static GLuint RecipeStart(const std::string& key) {   // compile and link without waiting
    const size_t a = key.find('\x01'), b = key.find('\x01', a + 1);
    if (a == std::string::npos || b == std::string::npos) return 0;
    std::string part[3] = {key.substr(0, a), key.substr(a + 1, b - a - 1), key.substr(b + 1)};
    if (part[0].empty() && gh_rt::enabled())
        part[1]=gh_rt::withMaterial(part[1],part[2]);
    if (const size_t at = part[1].find(kPointScale), end = at == std::string::npos ? at : part[1].find(".0;", at), top = part[1].find("void main()"); end != std::string::npos && top < at) {
        part[1].replace(at, end + 2 - at, std::string(kPointScale) + "ghPointScale"); part[1].insert(top, "uniform float ghPointScale;\n");
    }
    const GLenum type[3] = {GL_GEOMETRY_SHADER, GL_VERTEX_SHADER, GL_FRAGMENT_SHADER};
    GLuint program = glCreateProgram();
    for (int i = 0; i < 3; ++i) if (!part[i].empty()) {
        GLuint s = glCreateShader(type[i]); EffectSourceText(s, type[i], part[i].c_str(), Nv2aTestSalt());
        glCompileShader(s); glAttachShader(program, s); glDeleteShader(s);
    }
    for (int i = 0; i < NV2A_VERTEXSHADER_ATTRIBUTES; i++) { char n[16]; snprintf(n, sizeof n, "v%d", i); glBindAttribLocation(program, i, n); }
    glProgramParameteri(program, GL_PROGRAM_BINARY_RETRIEVABLE_HINT, GL_TRUE);
    if (part[0].empty() && gh_rt::enabled()) gh_rt::feedbackLayout(program);
    glLinkProgram(program);
    return program;
}
static bool CompilerThreads() {   // also for effects first met in play
    static const bool on = [] { const auto set = reinterpret_cast<MaxCompilerThreadsFn>(wglGetProcAddress("glMaxShaderCompilerThreadsKHR")); if (set) set(std::max(1u, std::min(12u, std::thread::hardware_concurrency() * 3 / 4))); return set != nullptr; }();
    return on;
}
// Loads or compiles every text not yet known. Leaves each program ready in by_source.
static void PrepareTexts(std::vector<std::string>& texts, const char* what) {
    LARGE_INTEGER t0, t1, fq; QueryPerformanceCounter(&t0); QueryPerformanceFrequency(&fq);
    const bool threads = CompilerThreads();
    const std::string scale = std::to_string(Nv2aGlRenderScale());
    std::vector<std::string> missing; unsigned loaded = 0, built = 0, failed = 0;
    for (auto& r : texts) {
        std::string key = RecipeScale(r, scale);
        if (g_shaders_by_source.count(key)) continue;
        if (ShaderBinding* b = ShaderCacheLoad(key, GL_INVALID_ENUM)) { g_shaders_by_source[std::move(key)].push_back(b); ++loaded; }
        else missing.push_back(std::move(key));
        std::string().swap(r);
    }
    if (!missing.empty()) {
        g_prepare_total = int(missing.size()); g_prepare_done = 0; g_preparing = true;
        const size_t window = threads ? 48 : 1;   // bounded: this is a 32-bit process
        // A program built here keeps the compiler's working memory; one loaded from its stored
        // form does not. After a large round everything is therefore dropped and loaded again.
        const bool again = missing.size() > 200; std::vector<std::string> later;
        for (size_t at = 0; at < missing.size(); at += window) {
            const size_t end = std::min(missing.size(), at + window);
            std::vector<GLuint> programs;
            for (size_t i = at; i < end; ++i) programs.push_back(RecipeStart(missing[i]));
            for (size_t i = at; i < end; ++i) {
                GLuint p = programs[i - at]; GLint ok = 0; if (p) glGetProgramiv(p, GL_LINK_STATUS, &ok);
                if (ok) { ShaderCacheStore(missing[i], p); if (again) { glDeleteProgram(p); later.push_back(std::move(missing[i])); } else g_shaders_by_source[std::move(missing[i])].push_back(finish_shader_binding(p, GL_INVALID_ENUM, false)); ++built; }
                else { if (p) glDeleteProgram(p); ++failed; }
                ++g_prepare_done;
            }
        }
        for (auto& key : later) {
            ShaderBinding* b = ShaderCacheLoad(key, GL_INVALID_ENUM);
            if (!b) { GLuint p = RecipeStart(key); GLint ok = 0; if (p) glGetProgramiv(p, GL_LINK_STATUS, &ok); if (ok) b = finish_shader_binding(p, GL_INVALID_ENUM, false); else { if (p) glDeleteProgram(p); ++failed; continue; } }
            g_shaders_by_source[std::move(key)].push_back(b);
        }
        g_preparing = false;
    }
    glUseProgram(0); while (glGetError() != GL_NO_ERROR) {}
    QueryPerformanceCounter(&t1);
    size_t room = 0, largest = 0; MEMORY_BASIC_INFORMATION mbi;
    for (uintptr_t a = 0x10000; a < 0xffff0000u && VirtualQuery((void*)a, &mbi, sizeof mbi); a = uintptr_t(mbi.BaseAddress) + mbi.RegionSize) if (mbi.State == MEM_FREE) { room += mbi.RegionSize; largest = std::max<size_t>(largest, mbi.RegionSize); }
    Nv2aGlLog("effects (%s): %u loaded, %u built, %u failed before start in %.0f ms; %zu MiB of addresses free (largest %zu)", what, loaded, built, failed, 1000.0 * (t1.QuadPart - t0.QuadPart) / fq.QuadPart, room >> 20, largest >> 20);
}
#include "shader_first_start.inc"
