// ---- Presenter-thread post-processing (locally authored) ----
// Runs on the presenter's own shared GL context after the frame's fence, so
// the renderer's context state is never touched:
//  1. optional SMAA 1x (GH_SMAA=1) at render resolution, using the unmodified
//     upstream SMAA shader and lookup textures (third_party/smaa, MIT);
//  2. an area-filtered downscale to the window's 4:3 display size whenever
//     the render is larger than the window. GDI's COLORONCOLOR stretch only
//     dropped pixels, which threw most of the supersampling away (jaggies
//     even at 4x); this also shrinks the per-frame read-back.
//  3. bloom/contrast; optional FXAA at display size; optional CAS.
//    CPU/movie and 1x scan-outs use their original non-GL fallback.
// GH_NO_PRESENT_DOWNSCALE=1 restores the full-size read-back (A/B only).
#include "third_party/smaa/AreaTex.h"
#include "third_party/smaa/SearchTex.h"
static const char* const kSmaaSource[] = {
#include "third_party/smaa/smaa_shader.inc"
};
// The display rectangle in window pixels, written by the window thread
// (presentation.inc); 0 while unknown (hidden test runs).
extern "C" volatile long g_present_target_w = 0, g_present_target_h = 0;
extern "C" unsigned long long g_present_smaa_frames = 0, g_present_downscaled = 0;

static bool PresentEnvOn(const char* name) {
    char v[8] = {}; DWORD n = GetEnvironmentVariableA(name, v, sizeof v);
    return n && n < sizeof v && v[0] == '1';
}
struct PostTarget { GLuint tex = 0, fbo = 0; unsigned w = 0, h = 0; GLint kind = 0; };
#ifdef NV2A_SYNTHETIC_TEST
static bool g_force_fxaa_target_failure = false;
#endif
static bool PostEnsure(PostTarget& t, unsigned w, unsigned h, GLint internal, GLenum format, bool optional = false) {
    if (t.tex && t.w == w && t.h == h && t.kind == internal) return true;
    if (!t.fbo) glGenFramebuffers(1, &t.fbo);
    if (t.tex) glDeleteTextures(1, &t.tex);
    glGenTextures(1, &t.tex); glBindTexture(GL_TEXTURE_2D, t.tex);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 0);
    glTexImage2D(GL_TEXTURE_2D, 0, internal, w, h, 0, format, GL_UNSIGNED_BYTE, nullptr);
    glBindFramebuffer(GL_FRAMEBUFFER, t.fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, t.tex, 0);
    GLenum state = glCheckFramebufferStatus(GL_FRAMEBUFFER);
    if (optional) {
#ifdef NV2A_SYNTHETIC_TEST
        if (g_force_fxaa_target_failure) state = GL_FRAMEBUFFER_UNSUPPORTED;
#endif
        GLenum error = glGetError();
        if (state != GL_FRAMEBUFFER_COMPLETE || error != GL_NO_ERROR) {
            glBindFramebuffer(GL_FRAMEBUFFER, 0);
            glDeleteFramebuffers(1, &t.fbo); glDeleteTextures(1, &t.tex);
            t = PostTarget{};
            Nv2aGlLog("presenter: FXAA target unavailable (%#x/%#x); disabled for this run", state, error);
            return false;
        }
    } else if (state != GL_FRAMEBUFFER_COMPLETE) Nv2aGlUnknown("presenter post-process target incomplete (%ux%u)", w, h);
    t.w = w; t.h = h; t.kind = internal;
    return true;
}
static GLuint PostCompile(GLenum type, const std::vector<const char*>& parts, const char* what, bool optional) {
    GLuint s = glCreateShader(type);
    glShaderSource(s, GLsizei(parts.size()), parts.data(), nullptr);
    glCompileShader(s);
    GLint ok = 0; glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[2048] = {}; glGetShaderInfoLog(s, sizeof log, nullptr, log);
        if (!optional) Nv2aGlUnknown("presenter shader %s failed to compile: %s", what, log);
        Nv2aGlLog("presenter: optional %s shader compile failed: %s", what, log);
        glDeleteShader(s);
        return 0;
    }
    return s;
}
static GLuint PostProgram(const std::vector<const char*>& vs, const std::vector<const char*>& fs, const char* what, bool optional = false) {
    GLuint p = glCreateProgram(), v = PostCompile(GL_VERTEX_SHADER, vs, what, optional);
    if (!v) { glDeleteProgram(p); return 0; }
    GLuint f = PostCompile(GL_FRAGMENT_SHADER, fs, what, optional);
    if (!f) { glDeleteShader(v); glDeleteProgram(p); return 0; }
    glAttachShader(p, v); glAttachShader(p, f); glLinkProgram(p);
    GLint ok = 0; glGetProgramiv(p, GL_LINK_STATUS, &ok);
    glDeleteShader(v); glDeleteShader(f);
    if (!ok) {
        char log[2048] = {}; glGetProgramInfoLog(p, sizeof log, nullptr, log);
        if (!optional) Nv2aGlUnknown("presenter program %s failed to link: %s", what, log);
        Nv2aGlLog("presenter: optional %s program link failed: %s", what, log);
        glDeleteProgram(p);
        return 0;
    }
    glUseProgram(p);
    for (int i = 0; i < 3; ++i) { char n[4] = {'t', char('0' + i), 0}; GLint l = glGetUniformLocation(p, n); if (l >= 0) glUniform1i(l, i); }
    return p;
}

// SMAA's own text without comments and joined lines: its title drawing ends lines in "\\",
// which GLSL 3.30 does not allow. NVIDIA accepts it, a strict compiler refuses all of it.
static const std::string& SmaaText() {
    static const std::string text = [] {
        std::string all, joined, out; for (const char* c : kSmaaSource) all += c;
        for (size_t i = 0; i < all.size(); ++i) {
            if (all[i] == '\\' && i + 1 < all.size() && all[i + 1] == '\n') { ++i; joined += ' '; } else joined += all[i];
        }
        for (size_t i = 0; i < joined.size(); ++i) {
            if (!joined.compare(i, 2, "//")) { i = joined.find('\n', i); if (i == std::string::npos) break; out += '\n'; }
            else if (!joined.compare(i, 2, "/*")) { i = joined.find("*/", i); if (i == std::string::npos) break; ++i; out += ' '; }
            else out += joined[i];
        }
        return out;
    }();
    return text;
}

struct PresentPost {
    bool init = false, smaa = false, fxaa = false, fxaa_always = false, downscale = true;
    GLuint fxaa_prog = 0;
    GLint fxaa_texel = -1;
    PostTarget fxaa_out;
    unsigned test_tw = 0, test_th = 0;
    GLuint vao = 0, linear = 0, point = 0, area = 0, search = 0;
    GLuint edge_prog = 0, weight_prog = 0, blend_prog = 0, down_prog = 0;
    PostTarget edges, weights, smaa_out, down;
    // Look options (GH_BLOOM / GH_CONTRAST / GH_SHARPEN, 0-100 each).
    float bloom = 0, contrast = 0, sharpen = 0;
    GLuint prefilter_prog = 0, bdown_prog = 0, bup_prog = 0, finish_prog = 0, cas_prog = 0;
    PostTarget bloom_mip[6], finished, sharpened;
    // GH_FINE_IMAGE=1: average the supersamples as light rather than as display
    // values, keep more than 8 bits until the end, and dither the last rounding.
    bool fine = false;
    GLuint dither_prog = 0;
    PostTarget dithered;
    // As started; the F10 menu changes the ones above while the game runs.
    struct { bool smaa, fxaa, fine; int bloom, contrast, sharpen; } start = {};
    bool fxaa_failed = false;
    float bloom_mix = 0;   // fades bloom in/out over a few frames between world and menu frames
};
static PresentPost g_post;

static const char* const kPostVs =
    "#version 330\n"
    "out vec2 v_tex;\n"
    "void main() { vec2 p = vec2(float((gl_VertexID << 1) & 2), float(gl_VertexID & 2)); v_tex = p; gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0); }\n";
static void PresentPostPrograms(PresentPost& p);
static void PresentPostInit() {
    PresentPost& p = g_post; p.init = true;
    p.smaa = PresentEnvOn("GH_SMAA");
    p.fxaa = PresentEnvOn("GH_FXAA");
    p.fxaa_always = PresentEnvOn("GH_RC3_FXAA");
    p.downscale = !PresentEnvOn("GH_NO_PRESENT_DOWNSCALE");
    p.fine = PresentEnvOn("GH_FINE_IMAGE");
    auto level = [](const char* name) -> float {
        char v[8] = {}; DWORD n = GetEnvironmentVariableA(name, v, sizeof v);
        if (!n) return 0.0f;
        int x = atoi(v); if (n >= sizeof v || x < 0 || x > 100) Nv2aGlUnknown("%s must be 0-100", name);
        return x / 100.0f;
    };
    p.bloom = level("GH_BLOOM"); p.contrast = level("GH_CONTRAST"); p.sharpen = level("GH_SHARPEN");
    { char v[32] = {}; DWORD n = GetEnvironmentVariableA("GH_PRESENT_TARGET", v, sizeof v);
      if (n && n < sizeof v && sscanf_s(v, "%ux%u", &p.test_tw, &p.test_th) != 2) Nv2aGlUnknown("GH_PRESENT_TARGET must be WxH"); }
    glGenVertexArrays(1, &p.vao);
    glGenSamplers(1, &p.linear); glGenSamplers(1, &p.point);
    for (GLuint s : {p.linear, p.point}) {
        GLint f = s == p.linear ? GL_LINEAR : GL_NEAREST;
        glSamplerParameteri(s, GL_TEXTURE_MIN_FILTER, f); glSamplerParameteri(s, GL_TEXTURE_MAG_FILTER, f);
        glSamplerParameteri(s, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE); glSamplerParameteri(s, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    }
    static const char* down_fs =
        "#version 330\n"
        "uniform sampler2D t0; uniform vec2 u_src; uniform vec2 u_dst; uniform float u_gamma;\n"
        "out vec4 o;\n"
        "void main() {\n"
        "  vec2 ratio = u_src / u_dst;\n"
        "  ivec2 n = clamp(ivec2(ceil(ratio)), ivec2(1), ivec2(8));\n"
        "  vec2 base = floor(gl_FragCoord.xy) * ratio, step = ratio / vec2(n);\n"
        "  vec4 sum = vec4(0.0);\n"
        "  for (int y = 0; y < n.y; ++y) for (int x = 0; x < n.x; ++x)\n"
        "    { vec4 c = texture(t0, (base + (vec2(x, y) + 0.5) * step) / u_src);\n"
        "      sum += u_gamma == 1.0 ? c : vec4(pow(c.rgb, vec3(u_gamma)), c.a); }\n"
        "  o = sum / float(n.x * n.y);\n"
        "  if (u_gamma != 1.0) o.rgb = pow(o.rgb, vec3(1.0 / u_gamma));\n"
        "}\n";
    p.down_prog = PostProgram({kPostVs}, {down_fs}, "downscale");
    p.start = {p.smaa, p.fxaa, p.fine, int(p.bloom * 100 + 0.5f), int(p.contrast * 100 + 0.5f), int(p.sharpen * 100 + 0.5f)};
    PresentPostPrograms(p);
}
// Builds what the chosen effects need and do not have yet.
static void PresentPostPrograms(PresentPost& p) {
    if (p.fine && !p.dither_prog) {
        // Triangular noise of one 8-bit step, fixed to the screen so still
        // pictures stay still. Exact black and white are left alone.
        static const char* dither_fs =
            "#version 330\nuniform sampler2D t0; out vec4 o;\n"
            "float h(vec2 p) { return fract(52.9829189 * fract(dot(p, vec2(0.06711056, 0.00583715)))); }\n"
            "void main() {\n"
            "  vec3 c = clamp(texelFetch(t0, ivec2(gl_FragCoord.xy), 0).rgb, 0.0, 1.0);\n"
            "  vec2 p = gl_FragCoord.xy;\n"
            "  vec3 n = vec3(h(p) + h(p + 47.0), h(p + 113.0) + h(p + 171.0), h(p + 229.0) + h(p + 293.0)) - 1.0;\n"
            "  vec3 room = clamp(min(c, 1.0 - c) * 255.0, 0.0, 1.0);\n"
            "  o = vec4(c + n * room / 255.0, 1.0);\n"
            "}\n";
        p.dither_prog = PostProgram({kPostVs}, {dither_fs}, "dither");
        Nv2aGlLog("presenter: fine image (linear-light downscale, 16-bit effects, dithered output)");
    }
    if (p.fxaa && !p.fxaa_prog) {
        // Luma is measured on display-referred RGB. Detect edge direction via
        // a diagonal stencil, then clamp the wider subpixel filter to the
        // neighborhood's luma range. Keep the same center alpha.
        static const char* fxaa_fs =
            "#version 330\n"
            "uniform sampler2D t0; uniform vec2 u_texel; in vec2 v_tex; out vec4 o;\n"
            "float luma(vec3 c) { return dot(c, vec3(0.2126, 0.7152, 0.0722)); }\n"
            "void main() {\n"
            "  vec4 center = texture(t0, v_tex);\n"
            "  float a = luma(texture(t0,v_tex+u_texel*vec2(-1,-1)).rgb);\n"
            "  float b = luma(texture(t0,v_tex+u_texel*vec2( 1,-1)).rgb);\n"
            "  float c = luma(texture(t0,v_tex+u_texel*vec2(-1, 1)).rgb);\n"
            "  float d = luma(texture(t0,v_tex+u_texel*vec2( 1, 1)).rgb);\n"
            "  float lo = min(luma(center.rgb), min(min(a,b),min(c,d)));\n"
            "  float hi = max(luma(center.rgb), max(max(a,b),max(c,d)));\n"
            "  vec2 dir = vec2((c+d)-(a+b), (a+c)-(b+d));\n"
            "  float axis = min(abs(dir.x),abs(dir.y));\n"
            "  if (hi-lo < max(0.035, hi*0.125) || dot(dir,dir)<0.00001) { o=center; return; }\n"
            "  dir = clamp(dir / (axis + max((a+b+c+d)*0.025,0.02)),vec2(-6),vec2(6)) * u_texel;\n"
            "  vec3 narrow = (texture(t0,v_tex-dir/6.0).rgb + texture(t0,v_tex+dir/6.0).rgb)*0.5;\n"
            "  vec3 wide = narrow*0.5 + (texture(t0,v_tex-dir*0.5).rgb+texture(t0,v_tex+dir*0.5).rgb)*0.25;\n"
            "  float level = luma(wide);\n"
            "  o=vec4(level<lo || level>hi ? narrow : wide, center.a);\n"
            "}\n";
        p.fxaa_prog = PostProgram({kPostVs}, {fxaa_fs}, "FXAA", true);
        if (p.fxaa_prog) p.fxaa_texel = glGetUniformLocation(p.fxaa_prog, "u_texel");
        if (!p.fxaa_prog || p.fxaa_texel < 0) {
            p.fxaa = false; p.fxaa_failed = true;
            Nv2aGlLog("presenter: FXAA unavailable; retaining original presentation");
        } else Nv2aGlLog("presenter: output-resolution FXAA enabled%s", p.smaa ? " after SMAA" : "");
    }
    if ((p.bloom > 0 || p.contrast > 0 || p.sharpen > 0) && !p.finish_prog) {
        // Bloom: a soft-threshold bright pass at half size in linear light, a
        // 13-tap downsample chain and a tent-filtered upsample back (the
        // widely used "dual filter" pyramid), added to the picture at the end.
        static const char* prefilter_fs =
            "#version 330\nuniform sampler2D t0; uniform vec2 u_texel; in vec2 v_tex; out vec4 o;\n"
            "vec3 lin(vec3 c) { return pow(c, vec3(2.2)); }\n"
            "void main() {\n"
            "  vec3 c = 0.25 * (lin(texture(t0, v_tex + u_texel * vec2(-1,-1)).rgb) + lin(texture(t0, v_tex + u_texel * vec2(1,-1)).rgb)\n"
            "                 + lin(texture(t0, v_tex + u_texel * vec2(-1,1)).rgb) + lin(texture(t0, v_tex + u_texel * vec2(1,1)).rgb));\n"
            "  float br = max(c.r, max(c.g, c.b)), thr = 0.45, knee = 0.25;\n"
            "  float rq = clamp(br - thr + knee, 0.0, 2.0 * knee); rq = rq * rq / (4.0 * knee + 1e-5);\n"
            "  o = vec4(c * (max(rq, br - thr) / max(br, 1e-5)), 1.0);\n"
            "}\n";
        static const char* bdown_fs =
            "#version 330\nuniform sampler2D t0; uniform vec2 u_texel; in vec2 v_tex; out vec4 o;\n"
            "vec3 s(vec2 d) { return texture(t0, v_tex + u_texel * d).rgb; }\n"
            "void main() {\n"
            "  vec3 c = s(vec2(0)) * 0.125;\n"
            "  c += (s(vec2(-1,-1)) + s(vec2(1,-1)) + s(vec2(-1,1)) + s(vec2(1,1))) * 0.125;\n"
            "  c += (s(vec2(-2,-2)) + s(vec2(2,-2)) + s(vec2(-2,2)) + s(vec2(2,2))) * 0.03125;\n"
            "  c += (s(vec2(-2,0)) + s(vec2(2,0)) + s(vec2(0,-2)) + s(vec2(0,2))) * 0.0625;\n"
            "  o = vec4(c, 1.0);\n"
            "}\n";
        static const char* bup_fs =
            "#version 330\nuniform sampler2D t0; uniform sampler2D t1; uniform vec2 u_texel; in vec2 v_tex; out vec4 o;\n"
            "vec3 s(vec2 d) { return texture(t0, v_tex + u_texel * d).rgb; }\n"
            "void main() {\n"
            "  vec3 c = s(vec2(0)) * 4.0 + (s(vec2(-1,0)) + s(vec2(1,0)) + s(vec2(0,-1)) + s(vec2(0,1))) * 2.0\n"
            "         + s(vec2(-1,-1)) + s(vec2(1,-1)) + s(vec2(-1,1)) + s(vec2(1,1));\n"
            "  o = vec4(texture(t1, v_tex).rgb + c / 16.0, 1.0);\n"
            "}\n";
        // Contrast: an S-curve on luminance only (black and white stay put,
        // no clipping, colour saturation unchanged), added as a luma shift.
        static const char* finish_fs =
            "#version 330\nuniform sampler2D t0; uniform sampler2D t1; uniform float u_bloom, u_contrast; in vec2 v_tex; out vec4 o;\n"
            "void main() {\n"
            "  vec3 c = texture(t0, v_tex).rgb;\n"
            "  if (u_bloom > 0.0) c = pow(pow(c, vec3(2.2)) + texture(t1, v_tex).rgb * u_bloom, vec3(1.0 / 2.2));\n"
            "  c = clamp(c, 0.0, 1.0);\n"
            "  if (u_contrast > 0.0) {\n"
            "    float l = dot(c, vec3(0.2126, 0.7152, 0.0722));\n"
            "    float s = l * l * (3.0 - 2.0 * l);\n"
            "    c = clamp(c + (mix(l, s, u_contrast) - l), 0.0, 1.0);\n"
            "  }\n"
            "  o = vec4(c, 1.0);\n"
            "}\n";
        // Sharpening: contrast-adaptive sharpening after AMD FidelityFX CAS
        // (MIT; no-scaling variant): a 3x3 cross weighted by local contrast.
        static const char* cas_fs =
            "#version 330\nuniform sampler2D t0; uniform float u_sharp; out vec4 o;\n"
            "vec3 f(ivec2 d) { return texelFetch(t0, clamp(ivec2(gl_FragCoord.xy) + d, ivec2(0), textureSize(t0, 0) - 1), 0).rgb; }\n"
            "void main() {\n"
            "  vec3 a = f(ivec2(-1,-1)), b = f(ivec2(0,-1)), c = f(ivec2(1,-1));\n"
            "  vec3 d = f(ivec2(-1,0)), e = f(ivec2(0,0)), g = f(ivec2(1,0));\n"
            "  vec3 h = f(ivec2(-1,1)), i = f(ivec2(0,1)), j = f(ivec2(1,1));\n"
            "  vec3 mn = min(min(min(d, e), min(g, b)), i); mn += min(mn, min(min(a, c), min(h, j)));\n"
            "  vec3 mx = max(max(max(d, e), max(g, b)), i); mx += max(mx, max(max(a, c), max(h, j)));\n"
            "  vec3 amp = sqrt(clamp(min(mn, 2.0 - mx) / max(mx, vec3(1e-5)), 0.0, 1.0));\n"
            "  vec3 w = amp * (-1.0 / mix(8.0, 5.0, u_sharp));\n"
            "  o = vec4(clamp((b * w + d * w + g * w + i * w + e) / (1.0 + 4.0 * w), 0.0, 1.0), 1.0);\n"
            "}\n";
        p.prefilter_prog = PostProgram({kPostVs}, {prefilter_fs}, "bloom prefilter");
        p.bdown_prog = PostProgram({kPostVs}, {bdown_fs}, "bloom downsample");
        p.bup_prog = PostProgram({kPostVs}, {bup_fs}, "bloom upsample");
        p.finish_prog = PostProgram({kPostVs}, {finish_fs}, "finish");
        p.cas_prog = PostProgram({kPostVs}, {cas_fs}, "sharpening");
        Nv2aGlLog("presenter: look options bloom %.0f%%, contrast %.0f%%, sharpening %.0f%%", p.bloom * 100, p.contrast * 100, p.sharpen * 100);
    }
    if (p.smaa && !p.edge_prog) {
        static const char* head =
            "#version 330\n#define SMAA_GLSL_3 1\n#define SMAA_PRESET_HIGH 1\n"
            "uniform vec4 u_metrics;\n#define SMAA_RT_METRICS u_metrics\n";
        static const char* vs_only = "#define SMAA_INCLUDE_PS 0\n";
        static const char* ps_only = "#define SMAA_INCLUDE_VS 0\n";
        static const char* pass[3] = {"#define PASS 0\n", "#define PASS 1\n", "#define PASS 2\n"};
        static const char* vs_main =
            "\nout vec2 v_tex;\n#if PASS == 1\nout vec2 v_pix;\n#endif\n#if PASS == 2\nout vec4 v_off0;\n#else\nout vec4 v_off[3];\n#endif\n"
            "void main() {\n"
            "  vec2 p = vec2(float((gl_VertexID << 1) & 2), float(gl_VertexID & 2)); v_tex = p; gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0);\n"
            "#if PASS == 0\n  SMAAEdgeDetectionVS(v_tex, v_off);\n"
            "#elif PASS == 1\n  SMAABlendingWeightCalculationVS(v_tex, v_pix, v_off);\n"
            "#else\n  SMAANeighborhoodBlendingVS(v_tex, v_off0);\n#endif\n}\n";
        static const char* fs_main =
            "\nuniform sampler2D t0; uniform sampler2D t1; uniform sampler2D t2;\n"
            "in vec2 v_tex;\n#if PASS == 1\nin vec2 v_pix;\n#endif\n#if PASS == 2\nin vec4 v_off0;\n#else\nin vec4 v_off[3];\n#endif\n"
            "out vec4 o;\n"
            "void main() {\n"
            "#if PASS == 0\n  o = vec4(SMAAColorEdgeDetectionPS(v_tex, v_off, t0), 0.0, 0.0);\n"
            "#elif PASS == 1\n  o = SMAABlendingWeightCalculationPS(v_tex, v_pix, v_off, t0, t1, t2, vec4(0.0));\n"
            "#else\n  o = SMAANeighborhoodBlendingPS(v_tex, v_off0, t0, t1);\n#endif\n}\n";
        GLuint* progs[3] = {&p.edge_prog, &p.weight_prog, &p.blend_prog};
        static const char* names[3] = {"SMAA edges", "SMAA weights", "SMAA blending"};
        for (int i = 0; i < 3; ++i) {
            std::vector<const char*> vs{head, pass[i], vs_only}, fs{head, pass[i], ps_only};
            vs.push_back(SmaaText().c_str()); fs.push_back(SmaaText().c_str());
            vs.push_back(vs_main); fs.push_back(fs_main);
            *progs[i] = PostProgram(vs, fs, names[i]);
        }
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1); glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
        glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
        glGenTextures(1, &p.area); glBindTexture(GL_TEXTURE_2D, p.area);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 0);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RG8, AREATEX_WIDTH, AREATEX_HEIGHT, 0, GL_RG, GL_UNSIGNED_BYTE, areaTexBytes);
        glGenTextures(1, &p.search); glBindTexture(GL_TEXTURE_2D, p.search);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 0);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, SEARCHTEX_WIDTH, SEARCHTEX_HEIGHT, 0, GL_RED, GL_UNSIGNED_BYTE, searchTexBytes);
        Nv2aGlLog("presenter: SMAA 1x (high preset) enabled");
    }
    GLenum e = glGetError();
    if (e != GL_NO_ERROR) Nv2aGlUnknown("presenter post-process setup failed (GL %#x)", e);
}
// Settings changed in the F10 menu, taken over between two frames.
static void PresentPostLive(PresentPost& p) {
    if (!live::touched.load(std::memory_order_relaxed)) return;
    p.smaa = live::Now(live::Smaa, p.start.smaa) != 0; p.fxaa = !p.fxaa_failed && live::Now(live::Fxaa, p.start.fxaa) != 0; p.fine = live::Now(live::Fine, p.start.fine) != 0;
    p.bloom = live::Now(live::Bloom, p.start.bloom) / 100.0f; p.contrast = live::Now(live::Contrast, p.start.contrast) / 100.0f; p.sharpen = live::Now(live::Sharpen, p.start.sharpen) / 100.0f;
    PresentPostPrograms(p);
}
static void PostBind(int unit, GLuint tex, GLuint sampler) {
    glActiveTexture(GL_TEXTURE0 + unit); glBindTexture(GL_TEXTURE_2D, tex); glBindSampler(unit, sampler);
}
static void PostPass(GLuint prog, PostTarget& t, bool clear) {
    glBindFramebuffer(GL_FRAMEBUFFER, t.fbo);
    glViewport(0, 0, t.w, t.h);
    if (clear) { glClearColor(0, 0, 0, 0); glClear(GL_COLOR_BUFFER_BIT); }
    glUseProgram(prog);
    glDrawArrays(GL_TRIANGLES, 0, 3);
}
static void PostMetrics(GLuint prog, unsigned w, unsigned h) {
    glUseProgram(prog); glUniform4f(glGetUniformLocation(prog, "u_metrics"), 1.0f / w, 1.0f / h, float(w), float(h));
}
// Returns the texture to read back (top-down rows) and its size.
// world: whether this frame is a 3D world frame that gets bloom (resolution.inc Nv2aSceneDraw).
static bool g_present_big = false;   // this once: a photo at the full rendered resolution
static GLuint PresentPostProcess(GLuint src, unsigned w, unsigned h, unsigned* out_w, unsigned* out_h, int world) {
    PresentPost& p = g_post;
    if (!p.init) PresentPostInit();
    PresentPostLive(p);
    *out_w = w; *out_h = h;
    unsigned tw = unsigned(g_present_target_w), th = unsigned(g_present_target_h);
    if (!tw && p.test_tw) { tw = p.test_tw; th = p.test_th; }   // hidden test runs: GH_PRESENT_TARGET=WxH
    // The glow is as wide as on the screen, whatever the size of the picture.
    const unsigned glow_w = !g_present_big ? 0 : tw ? tw : w, glow_h = !g_present_big ? 0 : th ? th : h;
    if (g_present_big) { th = std::max(th, h); tw = direct::wide ? (th * 16 + 4) / 9 : (th * 4 + 1) / 3; }
    // Resample to the display rectangle whenever it differs by more than 5%
    // in either direction (the 16:9 picture stretches the 640x480 frame).
    auto differs = [](unsigned a, unsigned b) { return a * 20 < b * 19 || a * 19 > b * 20; };
    bool down = p.downscale && tw && th && (differs(tw, w) || differs(th, h));
    const bool look = p.bloom > 0 || p.contrast > 0 || p.sharpen > 0;
    // Supersampled edges are already smooth. FXAA then mistakes one-pixel lines
    // for jagged edges and breaks them into dots, so it only runs when fewer
    // than about three rendered pixels make one displayed pixel.
    // GH_RC3_FXAA=1 runs it regardless, as RC3 did.
    const bool enough = down && double(w) * h >= 2.9 * double(tw) * th;
    const bool fxaa = p.fxaa && (p.fxaa_always || !enough);
    live::fxaa_idle.store(p.fxaa && !fxaa, std::memory_order_relaxed);
    if (p.fxaa && !fxaa) { static bool told = false; if (!told) { told = true; Nv2aGlLog("presenter: FXAA skipped, the picture is already supersampled (%ux%u shown at %ux%u)", w, h, tw, th); } }
    if (!p.smaa && !down && !look && !fxaa) return src;
    const GLint deep = p.fine ? GL_RGBA16F : GL_RGBA8;
    glBindVertexArray(p.vao);
    glDisable(GL_FRAMEBUFFER_SRGB); glDisable(GL_BLEND); glDisable(GL_DEPTH_TEST); glDisable(GL_SCISSOR_TEST); glDisable(GL_CULL_FACE);
    GLuint color = src;
    if (p.smaa) {
        PostEnsure(p.edges, w, h, GL_RG8, GL_RG);
        PostEnsure(p.weights, w, h, GL_RGBA8, GL_RGBA);
        PostEnsure(p.smaa_out, w, h, GL_RGBA8, GL_RGBA);
        PostMetrics(p.edge_prog, w, h); PostMetrics(p.weight_prog, w, h); PostMetrics(p.blend_prog, w, h);
        PostBind(0, src, p.linear);
        PostPass(p.edge_prog, p.edges, true);
        PostBind(0, p.edges.tex, p.linear); PostBind(1, p.area, p.linear); PostBind(2, p.search, p.point);
        PostPass(p.weight_prog, p.weights, true);
        PostBind(0, src, p.linear); PostBind(1, p.weights.tex, p.linear);
        PostPass(p.blend_prog, p.smaa_out, false);
        color = p.smaa_out.tex; ++g_present_smaa_frames;
    }
    if (down) {
        PostEnsure(p.down, tw, th, deep, GL_RGBA);
        glUseProgram(p.down_prog);
        glUniform2f(glGetUniformLocation(p.down_prog, "u_src"), float(w), float(h));
        glUniform2f(glGetUniformLocation(p.down_prog, "u_dst"), float(tw), float(th));
        glUniform1f(glGetUniformLocation(p.down_prog, "u_gamma"), p.fine ? 2.2f : 1.0f);
        PostBind(0, color, p.linear);
        PostPass(p.down_prog, p.down, false);
        color = p.down.tex; *out_w = tw; *out_h = th; ++g_present_downscaled;
    }
    if (look) {
        const unsigned ow = *out_w, oh = *out_h;
        GLuint bloom_tex = 0; int bloom_levels = 1;
        p.bloom_mix = world ? std::min(1.0f, p.bloom_mix + 0.125f) : std::max(0.0f, p.bloom_mix - 0.125f);
        if (p.bloom > 0 && p.bloom_mix > 0) {
            unsigned bw = std::max(1u, (glow_w ? glow_w : ow) / 2), bh = std::max(1u, (glow_h ? glow_h : oh) / 2);
            int levels = 0;
            for (int l = 0; l < 6 && bw >= 8 && bh >= 8; ++l, bw /= 2, bh /= 2) { PostEnsure(p.bloom_mip[l], bw, bh, GL_RGBA16F, GL_RGBA); levels = l + 1; }
            glUseProgram(p.prefilter_prog); glUniform2f(glGetUniformLocation(p.prefilter_prog, "u_texel"), 0.5f / (glow_w ? glow_w : ow), 0.5f / (glow_h ? glow_h : oh));
            PostBind(0, color, p.linear); PostPass(p.prefilter_prog, p.bloom_mip[0], false);
            for (int l = 1; l < levels; ++l) {
                glUseProgram(p.bdown_prog); glUniform2f(glGetUniformLocation(p.bdown_prog, "u_texel"), 1.0f / p.bloom_mip[l - 1].w, 1.0f / p.bloom_mip[l - 1].h);
                PostBind(0, p.bloom_mip[l - 1].tex, p.linear); PostPass(p.bdown_prog, p.bloom_mip[l], false);
            }
            // Accumulate upwards in place: mip[l-1] += blur(mip[l]). (Reading mip[l-1] while writing it
            // is avoided by drawing into it only from mip[l] and t1 = the same level's own copy below.)
            for (int l = levels - 1; l > 0; --l) {
                PostTarget& dst = p.bloom_mip[l - 1];
                static PostTarget tmp[6]; PostEnsure(tmp[l - 1], dst.w, dst.h, GL_RGBA16F, GL_RGBA);
                glUseProgram(p.bup_prog); glUniform2f(glGetUniformLocation(p.bup_prog, "u_texel"), 1.0f / p.bloom_mip[l].w, 1.0f / p.bloom_mip[l].h);
                PostBind(0, p.bloom_mip[l].tex, p.linear); PostBind(1, dst.tex, p.linear);
                PostPass(p.bup_prog, tmp[l - 1], false);
                std::swap(dst.tex, tmp[l - 1].tex); std::swap(dst.fbo, tmp[l - 1].fbo);
            }
            bloom_tex = levels ? p.bloom_mip[0].tex : 0; bloom_levels = std::max(1, levels);
        }
        PostEnsure(p.finished, ow, oh, deep, GL_RGBA);
        glUseProgram(p.finish_prog);
        glUniform1f(glGetUniformLocation(p.finish_prog, "u_bloom"), bloom_tex ? p.bloom * p.bloom_mix * 2.0f / bloom_levels : 0.0f);
        glUniform1f(glGetUniformLocation(p.finish_prog, "u_contrast"), p.contrast * 0.6f);
        PostBind(0, color, p.point); PostBind(1, bloom_tex, p.linear);
        PostPass(p.finish_prog, p.finished, false);
        color = p.finished.tex;
    }
    if (fxaa) {
        // If the original resolve skipped a near-identity resize, the FXAA
        // shader itself samples at the display pixel centers. Only publish
        // that size after the optional render target has been allocated.
        GLenum prior = glGetError();
        if (prior != GL_NO_ERROR) Nv2aGlUnknown("presenter post-process before FXAA failed (GL %#x)", prior);
        const bool target = p.downscale && tw && th;
        const unsigned ow = target ? tw : *out_w, oh = target ? th : *out_h;
        if (PostEnsure(p.fxaa_out, ow, oh, deep, GL_RGBA, true)) {
            glUseProgram(p.fxaa_prog);
            glUniform2f(p.fxaa_texel, 1.0f / ow, 1.0f / oh);
            PostBind(0, color, p.linear);
            PostPass(p.fxaa_prog, p.fxaa_out, false);
            color = p.fxaa_out.tex;
            *out_w = ow; *out_h = oh;
        } else { p.fxaa = false; p.fxaa_failed = true; }
    }
    if (p.sharpen > 0) {
        const unsigned ow = *out_w, oh = *out_h;
        PostEnsure(p.sharpened, ow, oh, deep, GL_RGBA);
        glUseProgram(p.cas_prog); glUniform1f(glGetUniformLocation(p.cas_prog, "u_sharp"), p.sharpen);
        PostBind(0, color, p.point); PostPass(p.cas_prog, p.sharpened, false);
        color = p.sharpened.tex;
    }
    if (p.fine) {
        PostEnsure(p.dithered, *out_w, *out_h, GL_RGBA8, GL_RGBA);
        glUseProgram(p.dither_prog);
        PostBind(0, color, p.point); PostPass(p.dither_prog, p.dithered, false);
        color = p.dithered.tex;
    }
    for (int i = 2; i >= 0; --i) PostBind(i, 0, 0);
    glBindFramebuffer(GL_FRAMEBUFFER, 0); glUseProgram(0); glBindVertexArray(0);
    GLenum e = glGetError();
    if (e != GL_NO_ERROR) Nv2aGlUnknown("presenter post-process failed (GL %#x)", e);
    return color;
}

// The F10 menu and F9: the finished picture as a PNG, written by a helper thread.
struct PresentPicture { std::wstring path; unsigned w, h; std::vector<uint8_t> bgra; };
static bool PresentWritePicture(const PresentPicture& p);   // nv2a_gl.cpp, beside the PNG writer
static void PresentTakePicture(GLuint tex, unsigned w, unsigned h) {
    if (live::shot.load(std::memory_order_acquire) != live::ShotWanted) return;
    PresentPicture* j = nullptr;
    try { j = new PresentPicture{live::shot_path, w, h, std::vector<uint8_t>(size_t(w) * h * 4)}; } catch (const std::bad_alloc&) {}
    if (!j) { Nv2aGlLog("picture: no memory for %ux%u", w, h); live::shot.store(live::ShotFailed); return; }
    glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
    glGetTextureSubImage(tex, 0, 0, 0, 0, w, h, 1, GL_BGRA, GL_UNSIGNED_BYTE, GLsizei(j->bgra.size()), j->bgra.data());
    if (glGetError() != GL_NO_ERROR) { delete j; live::shot.store(live::ShotFailed); return; }
    if (live::shot_menu.load(std::memory_order_relaxed)) {   // this memory runs from the top row down, as the menu's does
        AcquireSRWLockShared(&live::panel_lock);
        const live::Panel& p = live::panel; uint32_t* to = reinterpret_cast<uint32_t*>(j->bgra.data());
        if (p.shown) for (int y = std::max(0, -p.y); y < p.h && p.y + y < int(h); ++y) for (int x = std::max(0, -p.x); x < p.w && p.x + x < int(w); ++x) {
            const uint32_t s = p.pixels[size_t(y) * p.w + x], keep = 255 - (s >> 24); uint32_t& d = to[size_t(p.y + y) * w + p.x + x]; uint32_t o = 0;
            for (int k = 0; k < 24; k += 8) o |= std::min(255u, (s >> k & 255) + ((d >> k & 255) * keep + 127) / 255) << k;
            d = o;
        }
        ReleaseSRWLockShared(&live::panel_lock);
    }
    for (size_t i = 3; i < j->bgra.size(); i += 4) j->bgra[i] = 255;
    live::shot.store(live::ShotBusy);
    HANDLE t = CreateThread(nullptr, 0x100000, [](void* q) -> DWORD {
        PresentPicture* j = static_cast<PresentPicture*>(q); const bool ok = PresentWritePicture(*j);
        if (!ok) Nv2aGlLog("picture could not be written");
        delete j; live::shot.store(ok ? live::ShotSaved : live::ShotFailed, std::memory_order_release); return 0;
    }, j, 0, nullptr);
    if (t) CloseHandle(t); else { delete j; live::shot.store(live::ShotFailed); }
}

// Test diagnostic (GH_PRESENT_DUMP=<folder>): a few presented frames, exactly
// as read back after post-processing, saved as present-NNNNNN.bmp.
static void PresentPostMaybeDump(const uint32_t* top_down, unsigned w, unsigned h, unsigned long long serial) {
    static wchar_t dir[512] = {}; static int state = 0, written = 0; static unsigned long long from = 0; static int every = 60, limit = 24;
    if (!state) {
        char e[8] = {}; if (GetEnvironmentVariableA("GH_PRESENT_DUMP_EVERY", e, sizeof e)) { every = std::max(1, atoi(e)); limit = 160; }
        state = GetEnvironmentVariableW(L"GH_PRESENT_DUMP", dir, 512) ? 1 : 2;
        char f[24] = {}; if (GetEnvironmentVariableA("GH_PRESENT_DUMP_FROM", f, sizeof f)) from = strcmp(f, "alias") ? strtoull(f, nullptr, 10) : ~0ull;
    }
    if (state == 1 && from == ~0ull) {   // "alias": frames presented after a colour/depth surface conversion
        extern unsigned long long g_alias_conversions[2];
        static unsigned long long seen = 0, last = 0;
        unsigned long long now = g_alias_conversions[0] + g_alias_conversions[1];
        if (now == seen || written >= 24 || serial < last + 15) return;
        seen = now; last = serial;
    } else
    // Default: every 240th frame; with GH_PRESENT_DUMP_FROM=N, every 60th frame from N.
    if (state != 1 || written >= limit || (from ? (serial < from || (serial - from) % every) : serial % 240 != 120)) return;
    wchar_t name[600]; swprintf(name, 600, L"%s\\present-%06llu.bmp", dir, serial);
    FILE* f = nullptr; if (_wfopen_s(&f, name, L"wb") || !f) Nv2aGlUnknown("cannot write presenter dump");
    uint8_t header[54] = {'B', 'M'};
    uint32_t image = w * h * 4, file_size = 54 + image, offset = 54, info = 40, planes_bpp = 1 | (32 << 16);
    int32_t iw = int32_t(w), ih = -int32_t(h);
    memcpy(header + 2, &file_size, 4); memcpy(header + 10, &offset, 4); memcpy(header + 14, &info, 4);
    memcpy(header + 18, &iw, 4); memcpy(header + 22, &ih, 4); memcpy(header + 26, &planes_bpp, 4); memcpy(header + 34, &image, 4);
    fwrite(header, 1, 54, f); fwrite(top_down, 4, size_t(w) * h, f); fclose(f); ++written;
}
