// ---- Soft shadows (locally authored) ----
// GH_SOFT_SHADOWS=1..100 is the size of the light; unset or 0 is off and
// changes nothing. The title draws each character once from its light into a
// 256x256 picture and lays that silhouette over the room in black. On the
// console the picture was coarse, so its edge was a little soft; at a high
// render scale it is a razor-sharp cut-out from the feet to the head.
//
// A real edge is sharp where the thing touches the floor and widens with the
// distance between the two (Fernando 2005, percentage-closer soft shadows).
// Both distances are here: the overlay's texture coordinate carries the
// receiver's distance from the light, and the silhouette's own colour is free
// to carry the character's, because the overlay multiplies it by black.
// A silhouette is averaged into a chain of smaller sizes once, so each pixel
// needs few samples and shows no grain.
//
// Anything that does not fit this description turns the feature off for the
// rest of the session, with a line in the report.
struct SoftShadowState {
    uint32_t addr = 0;              // guest address of the silhouette
    unsigned long long serial = 0;  // counts changes of its picture
    unsigned long long built = ~0ull;
    bool coded = false;             // it holds distances
    bool plain = false;             // part of it was drawn without them
    int role = 0;                   // this draw: 0 neither, 1 silhouette, 2 overlay
    GLuint tex = 0; unsigned size = 0;
    bool see_through = false;       // this silhouette draw is blended (hair, feathers, something fading)
    unsigned long long masks = 0, blended = 0, overlays = 0, builds = 0, plains = 0;
    bool failed = false;
};
static SoftShadowState g_soft;
static const unsigned kSoftSize = 512;
static float Nv2aSoftLight() {
    static const auto usable = [] { return __glewDispatchCompute && __glewBindImageTexture && __glewMemoryBarrier && __glewTexStorage2D && __glewGenerateTextureMipmap; };
    static const float start = [] {
        char v[16] = {}; const DWORD n = GetEnvironmentVariableA("GH_SOFT_SHADOWS", v, sizeof v);
        if (!n) return 0.0f;
        char* end = nullptr; const long x = n < sizeof v ? strtol(v, &end, 10) : -1;
        if (n >= sizeof v || end == v || *end || x < 0 || x > 100) Nv2aGlUnknown("GH_SOFT_SHADOWS must be 0-100");
        if (x && !usable()) {
            Nv2aGlLog("soft shadows: compute shaders unavailable; off"); return 0.0f; }
        if (x) Nv2aGlLog("soft shadows: %ld%%", x);
        return float(x) * 0.08f;   // light diameter in world units (Cooper is about 45 tall)
    }();
    if (!live::touched.load(std::memory_order_relaxed)) return start;
    static unsigned long long seen = ~0ull; static float light = 0;   // F10 menu: taken over between frames
    if (seen != g_nv2a_present_epoch) { seen = g_nv2a_present_epoch; light = usable() ? live::Now(live::Soft, int(start / 0.08f + 0.5f)) * 0.08f : 0.0f; }
    return light;
}
// GH_SOFT_AB=1: frames take turns with 0, 30 and 60%, then the distance
// from the blocker to the floor in place of the shadow, for pictures of one moment.
// GH_SOFT_AB=2: 240 frames off, 240 frames at the chosen size, to compare the cost.
// GH_SOFT_AB=3: the same turns, for keeping silhouette copies (240 frames) or not.
static int SoftTurns() {
    static const int turns = [] { char v[2] = {}; return GetEnvironmentVariableA("GH_SOFT_AB", v, sizeof v) == 1 ? v[0] - '0' : 0; }();
    return turns;
}
static float SoftLightNow() {
    static const float share[4] = {0.0f, 2.4f, 4.8f, 4.8f};
    if (SoftTurns() == 2) return g_nv2a_present_epoch / 240 % 2 ? Nv2aSoftLight() : 0.0f;
    return SoftTurns() == 1 ? share[g_nv2a_present_epoch & 3] : Nv2aSoftLight();
}
static bool SoftOn() { return Nv2aSoftLight() > 0 && !g_soft.failed; }
static void SoftFail(PGRAPHState* pg, const char* why) {
    g_soft.failed = true; g_soft.coded = false; g_soft.role = 0;
    const float* c = (const float*)pg->vsh_constants[100];
    Nv2aGlLog("soft shadows: off for this session, %s (frame %llu, stages %08x, blend %08x, colour %g %g %g %g)", why, g_nv2a_present_epoch,
        pg->regs[NV_PGRAPH_SHADERPROG], pg->regs[NV_PGRAPH_BLEND], c[0], c[1], c[2], c[3]);
}
// The title's usual way to draw something see-through over what is there. Its darkness is kept to the
// letter; only the distance, which nobody sees, is written as it is instead of being mixed.
static bool SoftBlendKnown(uint32_t blend) {
    return GET_MASK(blend, NV_PGRAPH_BLEND_SFACTOR) == 4 && GET_MASK(blend, NV_PGRAPH_BLEND_DFACTOR) == 5 &&
        pgraph_blend_equation_map[GET_MASK(blend, NV_PGRAPH_BLEND_EQN)] == GL_FUNC_ADD && __glewBlendFuncSeparate;
}
static bool SoftSurface(PGRAPHState* pg) {
    return pg->surface_type == NV097_SET_SURFACE_FORMAT_TYPE_SWIZZLE && pg->surface_shape.log_width == 8 && pg->surface_shape.log_height == 8 &&
        pg->surface_shape.color_format == NV097_SET_SURFACE_FORMAT_COLOR_LE_A8R8G8B8;
}
// The silhouette picture's changes are counted whether or not the shadows are soft.
static void SoftBeforeDraw(PGRAPHState* pg) {
    g_soft.role = 0; g_soft.see_through = false;
    const bool silhouette = SoftSurface(pg);
    if (silhouette && g_soft.addr != pg->surface_color.offset) { g_soft.addr = pg->surface_color.offset; g_soft.coded = g_soft.plain = false; }
    if (g_soft.addr == pg->surface_color.offset) ++g_soft.serial;
    if (!SoftOn()) { g_soft.coded = g_soft.plain = false; return; }
    const uint32_t c0 = pg->regs[NV_PGRAPH_CONTROL_0], blend = pg->regs[NV_PGRAPH_BLEND];
    const bool program = GET_MASK(pg->regs[NV_PGRAPH_CSV0_D], NV_PGRAPH_CSV0_D_MODE) == 2;
    if (silhouette) {
        if (program && !(c0 & NV_PGRAPH_CONTROL_0_ZENABLE) && (!(blend & NV_PGRAPH_BLEND_EN) || SoftBlendKnown(blend)) && !g_soft.plain) {
            g_soft.role = 1; g_soft.coded = true; ++g_soft.masks; g_soft.see_through = (blend & NV_PGRAPH_BLEND_EN) != 0;
            if (g_soft.see_through && ++g_soft.blended == 1) Nv2aGlLog("soft shadows: first silhouette with a see-through part (frame %llu)", g_nv2a_present_epoch);
        }
        else {   // drawn some other way: the title's own look until the picture is cleared (black hides the distances)
            if (!g_soft.plain && ++g_soft.plains <= 5) Nv2aGlLog("soft shadows: a silhouette without distances (frame %llu, control %08x, blend %08x)", g_nv2a_present_epoch, c0, blend);
            g_soft.plain = true; g_soft.coded = false;
        }
        return;
    }
    if (!g_soft.coded || SoftLightNow() <= 0) return;
    const uint32_t stages = pg->regs[NV_PGRAPH_SHADERPROG];
    for (int i = 0; i < 4; ++i) {
        if (!(pg->regs[NV_PGRAPH_TEXCTL0_0 + i * 4] & NV_PGRAPH_TEXCTL0_0_ENABLE) || !pgraph_texture_shader_fetches(stages, i) ||
            pg->regs[NV_PGRAPH_TEXOFFSET0 + i * 4] != g_soft.addr) continue;
        const float* tint = (const float*)pg->vsh_constants[100]; const float* axis = (const float*)pg->vsh_constants[105];
        const float length = sqrtf(axis[0] * axis[0] + axis[1] * axis[1] + axis[2] * axis[2]);
        if (i || (stages & 31) != 1 || !program || !(blend & NV_PGRAPH_BLEND_EN) || GET_MASK(blend, NV_PGRAPH_BLEND_SFACTOR) != 4 || GET_MASK(blend, NV_PGRAPH_BLEND_DFACTOR) != 5)
            { SoftFail(pg, "a silhouette is read in an unknown way"); return; }
        if (tint[0] != 0 || tint[1] != 0 || tint[2] != 0) { SoftFail(pg, "a shadow is not black"); return; }
        if (!(length > 0.1f && length < 10.0f)) { SoftFail(pg, "a shadow has no light distance"); return; }
        static const bool light_trace = getenv("GH_LIGHT_TRACE") != nullptr;   // where each silhouette's light is, once per silhouette
        if (light_trace) { static unsigned long long was = ~0ull; static unsigned told = 0;
            if (was != g_soft.serial && told < 60000) { was = g_soft.serial; ++told; char line[512]; int n = snprintf(line, sizeof line, "light trace: frame %llu", g_nv2a_present_epoch);
                for (int r = 100; r < 106; ++r) { const float* v = (const float*)pg->vsh_constants[r]; n += snprintf(line + n, sizeof line - n, " | %.4f %.4f %.4f %.4f", v[0], v[1], v[2], v[3]); }
                Nv2aGlLog("%s", line); } }
        g_soft.role = 2; ++g_soft.overlays;
    }
}
static void SoftBeforeClear(PGRAPHState* pg, bool colour) {
    if (colour && pg->surface_color.offset == g_soft.addr) { ++g_soft.serial; g_soft.coded = g_soft.plain = false; }
}
// The title lays one silhouette over the room in many pieces, and each piece
// used to copy the whole picture (1536x1536 at 6x) from the surface again. The
// copy is still good while nothing was drawn or cleared there since, within the
// same frame. GH_RC3_SHADOW_COPIES=1 restores; GH_SHADOW_COPY_AUDIT=1 makes the
// copy anyway and compares it with what would have been kept.
static unsigned long long g_shadow_copies_kept = 0;
static bool SoftCopyKept(GLuint source, GLuint copy, uint32_t addr, unsigned size, unsigned width, unsigned height) {
    static const bool legacy = Nv2aRc3Flag("GH_RC3_SHADOW_COPIES"), audit = Nv2aRc3Flag("GH_SHADOW_COPY_AUDIT");
    static struct { GLuint source, copy; unsigned long long serial, epoch; } last = {};
    if (addr != g_soft.addr || width != 256 || height != 256) return false;
    const bool same = last.copy == copy && last.source == source && last.serial == g_soft.serial && last.epoch == g_nv2a_present_epoch;
    last = {source, copy, g_soft.serial, g_nv2a_present_epoch};
    if (!same || legacy || (SoftTurns() == 3 && g_nv2a_present_epoch / 240 % 2)) return false;
    ++g_shadow_copies_kept;
    if (audit) {
        static std::vector<uint32_t> a, b; static unsigned long long checked = 0, wrong = 0;
        const unsigned n = width * size; a.resize(size_t(n) * n); b.resize(a.size());
        glGetTextureSubImage(copy, 0, 0, 0, 0, n, n, 1, GL_BGRA, GL_UNSIGNED_BYTE, GLsizei(a.size() * 4), a.data());
        Nv2aOwnedCopyFlipped(source, copy, width, height);
        glGetTextureSubImage(copy, 0, 0, 0, 0, n, n, 1, GL_BGRA, GL_UNSIGNED_BYTE, GLsizei(b.size() * 4), b.data());
        ++checked; if (a != b) ++wrong;
        if (checked % 2000 == 0 || (a != b && wrong <= 10)) Nv2aGlLog("shadow copy audit: %llu kept copies compared, %llu different", checked, wrong);
    }
    return true;
}
// Coverage and coverage times distance, then their averages at every size.
static void SoftBuild(GLuint source, unsigned width) {
    static GLuint program = 0;
    if (!program) {
        const char* code = R"GLSL(#version 430
layout(local_size_x = 8, local_size_y = 8) in;
layout(binding = 4) uniform sampler2D maskTex;
layout(binding = 0, rg16f) writeonly uniform image2D outMask;
layout(location = 0) uniform vec4 u_size;   // source, result
void main() {
    ivec2 p = ivec2(gl_GlobalInvocationID.xy);
    if (any(greaterThanEqual(p, ivec2(int(u_size.y))))) return;
    int n = min(int(ceil(u_size.x / u_size.y)), 4);
    vec2 sum = vec2(0.0);
    for (int y = 0; y < n; ++y) for (int x = 0; x < n; ++x) {
        ivec2 q = ivec2((vec2(p) + (vec2(x, y) + 0.5) / float(n)) * u_size.x / u_size.y);
        vec4 t = texelFetch(maskTex, q, 0);
        uvec3 b = uvec3(t.rgb * 255.0 + 0.5);
        sum += t.a * vec2(1.0, float((b.r << 16) | (b.g << 8) | b.b) / 16384.0);
    }
    imageStore(outMask, p, vec4(sum / float(n * n), 0.0, 0.0));
})GLSL";
        GLuint s = glCreateShader(GL_COMPUTE_SHADER); glShaderSource(s, 1, &code, nullptr); glCompileShader(s);
        GLint ok = 0; glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
        if (!ok) { char log[2048] = {}; glGetShaderInfoLog(s, sizeof log, nullptr, log); Nv2aGlUnknown("soft shadow shader: %s", log); }
        program = glCreateProgram(); glAttachShader(program, s); glLinkProgram(program); glDeleteShader(s);
        glGetProgramiv(program, GL_LINK_STATUS, &ok);
        if (!ok) { char log[2048] = {}; glGetProgramInfoLog(program, sizeof log, nullptr, log); Nv2aGlUnknown("soft shadow program: %s", log); }
    }
    const unsigned size = std::min(width, kSoftSize);
    if (!g_soft.tex || g_soft.size != size) {
        if (g_soft.tex) Nv2aForeignDeleteTextures(1, &g_soft.tex);
        int levels = 1; while ((size >> levels) > 0) ++levels;
        glGenTextures(1, &g_soft.tex); Nv2aForeignBindTexture(GL_TEXTURE_2D, g_soft.tex);
        glTexStorage2D(GL_TEXTURE_2D, levels, GL_RG16F, size, size);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_BORDER); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_BORDER);
        g_soft.size = size;
    }
    Nv2aForeignActiveTexture(GL_TEXTURE4); glBindTexture(GL_TEXTURE_2D, source); glBindSampler(4, 0);
    glUseProgram(program); glUniform4f(0, float(width), float(size), 0.0f, 0.0f);
    glBindImageTexture(0, g_soft.tex, 0, GL_FALSE, 0, GL_WRITE_ONLY, GL_RG16F);
    glDispatchCompute((size + 7) / 8, (size + 7) / 8, 1);
    glMemoryBarrier(GL_TEXTURE_FETCH_BARRIER_BIT | GL_FRAMEBUFFER_BARRIER_BIT | GL_TEXTURE_UPDATE_BARRIER_BIT);
    glGenerateTextureMipmap(g_soft.tex);
    glBindTexture(GL_TEXTURE_2D, 0); Nv2aForeignActiveTexture(GL_TEXTURE0);
    ++g_soft.builds;
}
// After the draw's program and textures are bound.
static void SoftBindOverlay(PGRAPHState* pg) {
    if (g_soft.role != 2 || !pg->texture_binding[0]) return;
    if (g_soft.built != g_soft.serial) {
        SoftBuild(pg->texture_binding[0]->gl_texture, 256 * pg->texture_binding[0]->scale);
        glUseProgram(pg->shader_binding->gl_program);
        g_soft.built = g_soft.serial;
    }
    Nv2aBindTextureUnit(0, GL_TEXTURE_2D, g_soft.tex);
    // The overlay's texture coordinate is 0.5 * scale * side + 0.5 * axis.
    const float* s = (const float*)pg->vsh_constants[102]; const float* a = (const float*)pg->vsh_constants[105];
    float side = 0, axis = 0;
    for (int k = 0; k < 3; ++k) { axis += a[k] * a[k]; const float v = s[k] - 0.5f * a[k]; side += v * v; }
    axis = sqrtf(axis); const float scale = 2.0f * sqrtf(side) / axis;
    static unsigned told = 0;
    if (told < 6) { ++told; Nv2aGlLog("soft shadows: frame %llu light scale %.3f axis %.4f strength %.3f", g_nv2a_present_epoch, scale, axis, ((const float*)pg->vsh_constants[100])[3]); }
    if (g_soft.builds % 20000 == 0) Nv2aGlLog("soft shadows: %llu silhouettes, %llu overlay draws", g_soft.builds, g_soft.overlays);
    if (pg->shader_binding->soft_light_loc >= 0) {
        const float v[4] = {SoftLightNow() * scale * 0.25f, 1.0f / axis, SoftTurns() == 1 && (g_nv2a_present_epoch & 3) == 3 ? 1.0f : 0.0f, 0.0f};
        Nv2aUniform4fv(pg->shader_binding, 82, pg->shader_binding->soft_light_loc, v);
    }
}
