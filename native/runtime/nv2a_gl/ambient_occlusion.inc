// ---- Ambient occlusion (locally authored) ----
// GH_AO=1..100 darkens creases and contact points of the 3D world; unset or 0
// is off and changes nothing. The title draws a room in a fixed order: the
// room itself, shadow masks (another picture) and their decals, characters and
// movable objects with the solid HUD models among them, then everything
// see-through, then HUD text. This runs once a frame on the render thread just
// before the first see-through draw, so glows, fog, smoke and text are drawn
// over it untouched. HUD models sit within 20 units of the camera; shading
// fades out below 50 units and is gone at 30, for receivers and casters. The method is horizon-based ("ground
// truth" ambient occlusion, Jimenez et al. 2016), written from the paper.
//
// Compute shaders only: no blend, raster, vertex or framebuffer state of the
// title is disturbed, and nothing is asked of the driver (a query would make
// the threaded driver finish its queue).
//
// The camera comes from the title's own projection constants (c99-c102 of its
// vertex programs). A frame without exactly one recognisable projection, or
// one whose room is mostly cut out with the stencil, is left
// alone. A mirror floor makes the title draw the room twice, the reflection
// first at half size and then, after a depth clear, the room; only the latter
// is shaded. See-through things that still write depth (fading objects,
// ghosts) are drawn with a strict depth comparison: they are marked in the
// otherwise unused top stencil bit and neither receive nor cast shading.
struct AoFrame {
    unsigned long long epoch = ~0ull;
    GLuint tex = 0;
    unsigned world = 0, after = 0, stencil = 0, cameras = 0, marked = 0;
    bool done = false, applied = false;
    float proj[4] = {};   // x scale, y scale, depth scale, depth offset
    unsigned runs = 0, inside = 0; bool in_run = false;   // groups of see-through draws, and how many had something solid after them
    float place[12] = {};  // model-view (c96-c98) of the last solid draw
    uint32_t offset = 0, other = ~0u;   // guest address of the room's picture, and of another one drawn beside it (candlelight)
    unsigned at[8] = {};   // world draws before each group
    unsigned need = 24, least = 24;   // world draws before it may be shaded, and before anything see-through is counted
    unsigned rtCount = 0, rtDraws = 0; bool rtOverflow = false;
    float rtViewport[4] = {}; // NV2A c58.xy scale and c59.xy bias
    float viewport = 0;   // half width the world is drawn with (c58.x)
};
static AoFrame g_ao;
static unsigned g_ao_at[8] = {}, g_ao_total = 0;   // where the previous frame's groups were, and its world draws
static unsigned g_ao_inside = 0;   // the same, from the previous frame: a fireplace's smoke comes before later objects
struct AoConfig { bool on = false; float strength = 0, radius = 24.0f, wide = 0; int view = 0; bool time = false, trace = false; };
static float Nv2aBounceStrength();
static const AoConfig& Nv2aAoConfig() {
    static bool usable = false; static float start_wide = 0;
    static AoConfig config = [] {
        AoConfig c; char v[16] = {};
        auto number = [&](const char* name, int low, int high, int fallback) {
            DWORD n = GetEnvironmentVariableA(name, v, sizeof v);
            if (!n) return fallback;
            char* end = nullptr; const long x = n < sizeof v ? strtol(v, &end, 10) : -1;
            if (n >= sizeof v || end == v || *end || x < low || x > high) Nv2aGlUnknown("%s must be %d-%d", name, low, high);
            return int(x);
        };
        c.strength = number("GH_AO", 0, 100, 0) / 100.0f * 1.4f;   // 100% is meant to be a touch too much
        c.radius = float(number("GH_AO_RADIUS", 2, 200, 24));
        c.wide = float(number("GH_AO_WIDE", 0, 400, 110));   // reach of the broad layer; 0 is contact shading only
        c.view = number("GH_AO_VIEW", 0, 3, 0);   // diagnostic: 1 shading only, 2 surface directions, 3 shading in red over a grey picture
        c.time = number("GH_AO_TIME", 0, 1, 0) != 0; c.trace = number("GH_AO_TRACE", 0, 1, 0) != 0;
        live::rays_ready.store(gh_rt::enabled());
        c.on = c.strength > 0 || Nv2aBounceStrength() > 0 || gh_rt::wanted();   // bounced colour and ray tracing shares the moment and the guards
        start_wide = c.wide;
        usable = __glewDispatchCompute && __glewBindImageTexture && __glewMemoryBarrier && __glewTexStorage2D && __glewGenSamplers;
        if (c.on) {
            if (!__glewDispatchCompute || !__glewBindImageTexture || !__glewMemoryBarrier || !__glewTexStorage2D || !__glewGenSamplers) {
                Nv2aGlLog("ambient occlusion: compute shaders unavailable; off"); c.on = false;
            } else Nv2aGlLog("ambient occlusion: strength %.0f%%, radius %.0f, broad radius %.0f", c.strength / 1.4f * 100, c.radius, c.wide);
        }
        return c;
    }();
    static const float start = config.strength;
    static unsigned long long seen = ~0ull;
    if (seen != g_nv2a_present_epoch && live::touched.load(std::memory_order_relaxed)) {   // F10 menu: taken over between frames
        seen = g_nv2a_present_epoch;
        config.strength = live::Now(live::Ao, int(start / 1.4f * 100 + 0.5f)) / 100.0f * 1.4f;
        config.wide = live::Now(live::AoWide, start_wide > 0) ? (start_wide > 0 ? start_wide : 110.0f) : 0.0f;
        config.on = usable && (config.strength > 0 || Nv2aBounceStrength() > 0 || gh_rt::wanted());
    }
    return config;
}
// The title's camera, or false when these constants are not a perspective one.
static bool AoReadCamera(const uint32_t (*constants)[4], float out[4]) {
    float m[4][4]; memcpy(m, constants[99], sizeof m);
    const bool shape = m[0][1] == 0 && m[0][2] == 0 && m[0][3] == 0 && m[1][0] == 0 && m[1][2] == 0 && m[1][3] == 0 &&
        m[2][0] == 0 && m[2][1] == 0 && m[3][0] == 0 && m[3][1] == 0 && m[3][2] == -1.0f && m[3][3] == 0;
    if (!shape || !(m[0][0] > 0.05f && m[0][0] < 50.0f) || !(m[1][1] > 0.05f && m[1][1] < 50.0f)) return false;
    if (!(m[2][2] < -1.0f && m[2][2] > -1.5f) || !(m[2][3] < 0.0f && m[2][3] > -100.0f)) return false;
    out[0] = m[0][0]; out[1] = m[1][1]; out[2] = m[2][2]; out[3] = m[2][3];
    return true;
}
// A value an effect declares at a fixed place but does not use should be ignored
// when it is set. AMD's driver reports an invalid operation instead, which stops
// the game. So only the places the finished program really uses are written.
static unsigned g_value_places = 0;
static void UseWithValues(GLuint program) {
    static std::unordered_map<GLuint, unsigned> known;
    glUseProgram(program);
    auto it = known.find(program);
    if (it == known.end()) {
        unsigned places = 0; GLint count = 0; glGetProgramiv(program, GL_ACTIVE_UNIFORMS, &count);
        for (GLint i = 0; i < count; ++i) {
            char name[128] = {}; GLint size = 0; GLenum type = 0; glGetActiveUniform(program, GLuint(i), sizeof name, nullptr, &size, &type, name);
            const GLint at = glGetUniformLocation(program, name);   // -1 for members of a block
            for (GLint k = 0; at >= 0 && k < size && at + k < 32; ++k) places |= 1u << (at + k);
        }
        it = known.emplace(program, places).first;
    }
    g_value_places = it->second;
}
static void SetValue(int at, float x, float y, float z, float w) { if (g_value_places >> at & 1) glUniform4f(at, x, y, z, w); }
static void SetValue(int at, int v) { if (g_value_places >> at & 1) glUniform1i(at, v); }
static GLuint AoProgram(const char* body, const char* what) {
    static const char* head = R"GLSL(#version 430
layout(local_size_x = 8, local_size_y = 8) in;
layout(location = 0) uniform vec4 u_proj;   // 1/x scale, 1/y scale, depth scale, depth offset
layout(location = 1) uniform vec4 u_size;   // full width, full height, low width, low height
layout(location = 2) uniform vec4 u_look;   // radius, strength, fade distance, view mode
layout(location = 3) uniform int u_div;
layout(location = 4) uniform vec4 u_layer;  // steps, longest reach as a share of the height, thin-object allowance
const float kFar = 1.0e6, kNear = 30.0, kNearFull = 50.0;
)GLSL";
    const char* parts[] = {head, body};
    GLuint s = glCreateShader(GL_COMPUTE_SHADER); glShaderSource(s, 2, parts, nullptr); glCompileShader(s);
    GLint ok = 0; glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) { char log[2048] = {}; glGetShaderInfoLog(s, sizeof log, nullptr, log); Nv2aGlUnknown("ambient occlusion shader %s: %s", what, log); }
    GLuint p = glCreateProgram(); glAttachShader(p, s); glLinkProgram(p); glDeleteShader(s);
    glGetProgramiv(p, GL_LINK_STATUS, &ok);
    if (!ok) { char log[2048] = {}; glGetProgramInfoLog(p, sizeof log, nullptr, log); Nv2aGlUnknown("ambient occlusion program %s: %s", what, log); }
    return p;
}
static const char* const kAoDistance = R"GLSL(
layout(binding = 4) uniform sampler2D depthTex;
layout(binding = 0, r32f) writeonly uniform image2D outDistance;
void main() {
    ivec2 p = ivec2(gl_GlobalInvocationID.xy);
    if (any(greaterThanEqual(p, ivec2(u_size.zw)))) return;
    float d = texelFetch(depthTex, min(p * u_div + u_div / 2, ivec2(u_size.xy) - 1), 0).r;
    imageStore(outDistance, p, vec4(d >= 1.0 ? kFar : u_proj.w / (d + u_proj.z)));
})GLSL";
static const char* const kAoShade = R"GLSL(
layout(binding = 4) uniform sampler2D distanceTex;
layout(binding = 0, r16) writeonly uniform image2D outShade;
const float kPi = 3.14159265, kHalfPi = 1.57079633;
const int kSlices = 3;
float dist(ivec2 p) { return texelFetch(distanceTex, clamp(p, ivec2(0), ivec2(u_size.zw) - 1), 0).r; }
vec3 place(ivec2 p, float w) { return vec3(((vec2(p) + 0.5) / u_size.zw * 2.0 - 1.0) * u_proj.xy * w, -w); }
vec3 slope(ivec2 p, ivec2 step, vec3 c, float w) {   // the neighbour on the same surface
    float a = dist(p - step), b = dist(p + step);
    return abs(a - w) < abs(b - w) ? c - place(p - step, a) : place(p + step, b) - c;
}
void main() {
    ivec2 p = ivec2(gl_GlobalInvocationID.xy);
    if (any(greaterThanEqual(p, ivec2(u_size.zw)))) return;
    float w = dist(p);
    if (w >= kFar || w <= kNear) { imageStore(outShade, p, vec4(1.0)); return; }
    vec3 c = place(p, w), v = -normalize(c);
    vec3 n = normalize(cross(slope(p, ivec2(1, 0), c, w), slope(p, ivec2(0, 1), c, w)));
    if (dot(n, v) < 0.0) n = -n;
    if (u_look.w == 2.0) { imageStore(outShade, p, vec4(n.y * 0.5 + 0.5)); return; }
    vec2 reach = u_look.x / (w * u_proj.xy) * 0.5 * u_size.zw;   // radius in pixels
    float radius = u_look.x, limit = u_layer.y * u_size.w;
    if (reach.y > limit) { radius *= limit / reach.y; reach *= limit / reach.y; }
    if (reach.y < 1.5) { imageStore(outShade, p, vec4(1.0)); return; }
    // A fixed 4x4 pattern, which the smoothing pass averages out exactly.
    ivec2 q = p & 3;
    int order = ((q.x ^ q.y) & 1) * 8 + (q.y & 1) * 4 + ((q.x ^ q.y) >> 1) * 2 + (q.y >> 1);
    float turn = (float(order) + 0.5) / 16.0, shift = (float((order * 5 + 3) & 15) + 0.5) / 16.0;
    float open = 0.0;
    for (int s = 0; s < kSlices; ++s) {
        float phi = (float(s) + turn) * kPi / float(kSlices);
        vec2 way = vec2(cos(phi), sin(phi));
        vec3 dir = vec3(way, 0.0), flat_dir = dir - dot(dir, v) * v;
        vec3 axis = normalize(cross(flat_dir, v));
        vec3 pn = n - axis * dot(n, axis);
        float len = length(pn), cosn = clamp(dot(pn, v) / max(len, 1e-5), 0.0, 1.0);
        float a = sign(dot(flat_dir, pn)) * acos(cosn);
        float low0 = cos(a + kHalfPi), low1 = cos(a - kHalfPi), top0 = low0, top1 = low1;
        for (int i = 0; i < int(u_layer.x); ++i) {
            float t = (float(i) + shift) / u_layer.x; t *= t;
            ivec2 off = ivec2(round(way * max(reach * t, vec2(1.0) + float(i))));
            if (off == ivec2(0)) continue;
            for (int side = 0; side < 2; ++side) {
                ivec2 r = side == 0 ? p + off : p - off;
                if (any(lessThan(r, ivec2(0))) || any(greaterThanEqual(r, ivec2(u_size.zw)))) continue;
                float rw = dist(r);
                if (rw <= kNear) continue;
                vec3 to = place(r, rw) - c;
                float far = length(to), h = dot(to / max(far, 1e-5), v);
                // Something well in front of this surface is probably thin: count it as further away.
                far = length(to + v * max(dot(to, v), 0.0) * u_layer.z);
                float fade = clamp((radius - far) / (0.6 * radius), 0.0, 1.0);   // full to 40% of the radius
                if (side == 0) top0 = max(top0, mix(low0, h, fade)); else top1 = max(top1, mix(low1, h, fade));
            }
        }
        float h0 = -acos(clamp(top1, -1.0, 1.0)), h1 = acos(clamp(top0, -1.0, 1.0));
        open += len * 0.25 * ((cosn + 2.0 * h0 * sin(a) - cos(2.0 * h0 - a)) + (cosn + 2.0 * h1 * sin(a) - cos(2.0 * h1 - a)));
    }
    open = clamp(open / float(kSlices), 0.0, 1.0);
    open = mix(open, 1.0, max(smoothstep(0.6, 1.0, w / u_look.z), 1.0 - smoothstep(kNear, kNearFull, w)));
    imageStore(outShade, p, vec4(open));
})GLSL";
static const char* const kAoSmooth = R"GLSL(
layout(binding = 4) uniform sampler2D distanceTex;
layout(binding = 5) uniform sampler2D shadeTex;
layout(binding = 0, r16) writeonly uniform image2D outShade;
float dist(ivec2 p) { return texelFetch(distanceTex, clamp(p, ivec2(0), ivec2(u_size.zw) - 1), 0).r; }
void main() {
    ivec2 p = ivec2(gl_GlobalInvocationID.xy);
    if (any(greaterThanEqual(p, ivec2(u_size.zw)))) return;
    float w = dist(p);
    if (w >= kFar) { imageStore(outShade, p, vec4(1.0)); return; }
    // 1/w is linear across a flat surface on screen, so a plane predicts it.
    float k = 1.0 / w;
    float l = 1.0 / dist(p - ivec2(1, 0)), r = 1.0 / dist(p + ivec2(1, 0)), d = 1.0 / dist(p - ivec2(0, 1)), u = 1.0 / dist(p + ivec2(0, 1));
    vec2 g = vec2(abs(l - k) < abs(r - k) ? k - l : r - k, abs(d - k) < abs(u - k) ? k - d : u - k);
    float sum = 0.0, total = 0.0;
    for (int y = -2; y <= 2; ++y) for (int x = -2; x <= 2; ++x) {
        ivec2 q = p + ivec2(x, y);
        if (any(lessThan(q, ivec2(0))) || any(greaterThanEqual(q, ivec2(u_size.zw)))) continue;
        float expect = k + dot(g, vec2(x, y));
        float near = clamp(1.0 - abs(1.0 / dist(q) - expect) * w * 40.0, 0.0, 1.0);
        float m = near * (abs(x) == 2 ? 0.5 : 1.0) * (abs(y) == 2 ? 0.5 : 1.0);
        sum += m * texelFetch(shadeTex, q, 0).r; total += m;
    }
    imageStore(outShade, p, vec4(total > 0.0 ? sum / total : texelFetch(shadeTex, p, 0).r));
})GLSL";
static const char* const kAoApply = R"GLSL(
layout(binding = 4) uniform sampler2D depthTex;
layout(binding = 5) uniform sampler2D distanceTex;
layout(binding = 6) uniform sampler2D shadeTex;
layout(binding = 0, rgba8) uniform image2D colour;
void main() {
    ivec2 p = ivec2(gl_GlobalInvocationID.xy);
    if (any(greaterThanEqual(p, ivec2(u_size.xy)))) return;
    float d = texelFetch(depthTex, p, 0).r;
    vec4 c = imageLoad(colour, p);
    float open = 1.0;
    if (d < 1.0) {
        float w = u_proj.w / (d + u_proj.z);
        vec2 at = (vec2(p) + 0.5) / float(u_div) - 0.5; ivec2 b = ivec2(floor(at)); vec2 f = at - vec2(b);
        float sum = 0.0, total = 0.0;
        for (int i = 0; i < 4; ++i) {
            ivec2 o = ivec2(i & 1, i >> 1), q = clamp(b + o, ivec2(0), ivec2(u_size.zw) - 1);
            float m = (o.x == 1 ? f.x : 1.0 - f.x) * (o.y == 1 ? f.y : 1.0 - f.y) + 0.001;
            m /= 0.002 + abs(texelFetch(distanceTex, q, 0).r - w) / w;
            sum += m * texelFetch(shadeTex, q, 0).r; total += m;
        }
        open = sum / total;
        if (u_look.w < 0.5) {
            // Things that shine (lamps, lit pictures) keep most of their light.
            float shine = max(c.r, max(c.g, c.b));
            float amount = u_look.y * (1.0 - 0.8 * smoothstep(0.55, 0.95, shine));
            open = amount > 1.0 ? pow(open, amount) : mix(1.0, open, amount);
        }
    }
    if (u_look.w > 2.5) { imageStore(colour, p, vec4(1.0 - open, vec2(max(c.r, max(c.g, c.b))), c.a)); return; }
    if (u_look.w > 0.5) { imageStore(colour, p, vec4(vec3(open), c.a)); return; }
    if (open < 0.998) imageStore(colour, p, vec4(c.rgb * open, c.a));
})GLSL";
// Brings the broad layer up to the contact layer's size and joins the two.
static const char* const kAoJoin = R"GLSL(
layout(binding = 4) uniform sampler2D distanceTex;
layout(binding = 5) uniform sampler2D broadDistanceTex;
layout(binding = 6) uniform sampler2D broadShadeTex;
layout(binding = 0, r16) uniform image2D shade;
void main() {
    ivec2 p = ivec2(gl_GlobalInvocationID.xy), size = textureSize(broadShadeTex, 0);
    if (any(greaterThanEqual(p, ivec2(u_size.zw)))) return;
    float w = texelFetch(distanceTex, p, 0).r;
    if (w >= kFar) return;
    vec2 at = (vec2(p) + 0.5) * 0.5 - 0.5; ivec2 b = ivec2(floor(at)); vec2 f = at - vec2(b);
    float sum = 0.0, total = 0.0;
    for (int i = 0; i < 4; ++i) {
        ivec2 o = ivec2(i & 1, i >> 1), q = clamp(b + o, ivec2(0), size - 1);
        float m = (o.x == 1 ? f.x : 1.0 - f.x) * (o.y == 1 ? f.y : 1.0 - f.y) + 0.001;
        m /= 0.002 + abs(texelFetch(broadDistanceTex, q, 0).r - w) / w;
        sum += m * texelFetch(broadShadeTex, q, 0).r; total += m;
    }
    imageStore(shade, p, vec4(imageLoad(shade, p).r * sum / total));
})GLSL";
static const char* const kAoMarks = R"GLSL(
layout(binding = 4) uniform usampler2D stencilTex;
layout(binding = 0, r32f) writeonly uniform image2D outDistance;
void main() {
    ivec2 p = ivec2(gl_GlobalInvocationID.xy);
    if (any(greaterThanEqual(p, ivec2(u_size.zw)))) return;
    if ((texelFetch(stencilTex, min(p * u_div + u_div / 2, ivec2(u_size.xy) - 1), 0).r & 0x80u) != 0u) imageStore(outDistance, p, vec4(kFar));
})GLSL";
struct AoTargets { GLuint distance = 0, shade = 0, smooth = 0; unsigned w = 0, h = 0; };
static GLuint AoTexture(GLenum format, unsigned w, unsigned h) {
    GLuint t; glGenTextures(1, &t); glBindTexture(GL_TEXTURE_2D, t); glTexStorage2D(GL_TEXTURE_2D, 1, format, w, h);
    return t;
}
// Shades `colour` (RGBA8) in place from `depth`; both w x h host pixels.
// Leaves the current program, texture unit and framebuffer to the caller.
static void AoRun(GLuint colour, GLuint depth, unsigned w, unsigned h, const float proj[4], float strength, float radius, float broad, int view, bool marks) {
    static GLuint prog[6] = {}, sampler = 0; static AoTargets t, wide;
    if (!prog[0]) {
        const char* const body[6] = {kAoDistance, kAoShade, kAoSmooth, kAoApply, kAoMarks, kAoJoin};
        static const char* const name[6] = {"distance", "shade", "smooth", "apply", "marks", "join"};
        for (int i = 0; i < 6; ++i) prog[i] = AoProgram(body[i], name[i]);
        glGenSamplers(1, &sampler);
        glSamplerParameteri(sampler, GL_TEXTURE_MIN_FILTER, GL_NEAREST); glSamplerParameteri(sampler, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    }
    const int div = std::max(1u, (h + 1439) / 1440);   // at most 1440 rows of shading
    glActiveTexture(GL_TEXTURE4);
    auto fit = [&](AoTargets& a, int d) {
        const unsigned lw = (w + d - 1) / d, lh = (h + d - 1) / d;
        if (a.w == lw && a.h == lh) return;
        GLuint old[3] = {a.distance, a.shade, a.smooth}; if (a.w) glDeleteTextures(3, old);
        a = {AoTexture(GL_R32F, lw, lh), AoTexture(GL_R16, lw, lh), AoTexture(GL_R16, lw, lh), lw, lh};
    };
    const bool two = broad > 0 && view != 2;
    fit(t, div); if (two) fit(wide, div * 2);
    for (int u = 4; u < 7; ++u) glBindSampler(u, sampler);
    // An image needs its texture complete: render surfaces have one level and default parameters.
    glBindTexture(GL_TEXTURE_2D, colour);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 0); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glBindTexture(GL_TEXTURE_2D, depth);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 0);
    struct Layer { const AoTargets& a; int div; float radius, steps, reach, thin; };
    const Layer contact{t, div, radius, 5, 0.15f, 0}, room{wide, div * 2, broad, 8, 0.40f, 1};
    auto run = [&](const Layer& l, int i, GLuint out, GLenum access, GLenum format, unsigned gw, unsigned gh) {
        UseWithValues(prog[i]);
        SetValue(0, 1.0f / proj[0], 1.0f / proj[1], proj[2], proj[3]);
        SetValue(1, float(w), float(h), float(l.a.w), float(l.a.h));
        const float far_plane = proj[3] / (1.0f + proj[2]);
        SetValue(2, l.radius, strength, far_plane, float(view)); SetValue(3, l.div);
        SetValue(4, l.steps, l.reach, l.thin, 0);
        glBindImageTexture(0, out, 0, GL_FALSE, 0, access, format);
        glDispatchCompute((gw + 7) / 8, (gh + 7) / 8, 1);
        glMemoryBarrier(GL_TEXTURE_FETCH_BARRIER_BIT | GL_SHADER_IMAGE_ACCESS_BARRIER_BIT);
    };
    auto use = [](GLenum unit, GLuint tex) { glActiveTexture(unit); glBindTexture(GL_TEXTURE_2D, tex); };
    auto shade = [&](const Layer& l) {
        const AoTargets& a = l.a;
        use(GL_TEXTURE4, depth);
        run(l, 0, a.distance, GL_WRITE_ONLY, GL_R32F, a.w, a.h);
        if (marks) {
            glTexParameteri(GL_TEXTURE_2D, GL_DEPTH_STENCIL_TEXTURE_MODE, GL_STENCIL_INDEX);
            run(l, 4, a.distance, GL_WRITE_ONLY, GL_R32F, a.w, a.h);
            glTexParameteri(GL_TEXTURE_2D, GL_DEPTH_STENCIL_TEXTURE_MODE, GL_DEPTH_COMPONENT);
        }
        glBindTexture(GL_TEXTURE_2D, a.distance);
        run(l, 1, a.shade, GL_WRITE_ONLY, GL_R16, a.w, a.h);
        use(GL_TEXTURE5, a.shade);
        if (view != 2) run(l, 2, a.smooth, GL_WRITE_ONLY, GL_R16, a.w, a.h);
    };
    glMemoryBarrier(GL_SHADER_IMAGE_ACCESS_BARRIER_BIT);
    shade(contact);
    if (two) {
        shade(room);
        use(GL_TEXTURE4, t.distance); use(GL_TEXTURE5, wide.distance); use(GL_TEXTURE6, wide.smooth);
        run(contact, 5, t.smooth, GL_READ_WRITE, GL_R16, t.w, t.h);
    }
    use(GL_TEXTURE4, depth); use(GL_TEXTURE5, t.distance); use(GL_TEXTURE6, view != 2 ? t.smooth : t.shade);
    run(contact, 3, colour, GL_READ_WRITE, GL_RGBA8, w, h);
    glMemoryBarrier(GL_FRAMEBUFFER_BARRIER_BIT | GL_TEXTURE_FETCH_BARRIER_BIT | GL_TEXTURE_UPDATE_BARRIER_BIT);
    glBindImageTexture(0, 0, 0, GL_FALSE, 0, GL_READ_ONLY, GL_RGBA8);
    for (int u = 6; u >= 4; --u) { glActiveTexture(GL_TEXTURE0 + u); glBindTexture(GL_TEXTURE_2D, 0); glBindSampler(u, 0); }
}
#include "bounced_colour.inc"
static float Nv2aBounceStrength() { return Nv2aBounce().strength; }
static unsigned long long g_ao_stats[6] = {};   // applied, no camera, stencil frame, too few draws, world draws after, released early
static void AoTimer(bool begin) {   // GH_AO_TIME=1 only: reads results eight frames later
    static GLuint q[8][2] = {}; static unsigned n = 0; static double sum = 0; static unsigned count = 0;
    if (!q[0][0]) glGenQueries(16, &q[0][0]);
    if (begin) {
        if (n >= 8) { GLuint64 a = 0, b = 0; glGetQueryObjectui64v(q[n % 8][0], GL_QUERY_RESULT, &a); glGetQueryObjectui64v(q[n % 8][1], GL_QUERY_RESULT, &b);
            sum += double(b - a) * 1e-6; if (++count == 240) { Nv2aGlLog("ambient occlusion: %.3f ms of graphics card time a frame", sum / count); sum = 0; count = 0; } }
        glQueryCounter(q[n % 8][0], GL_TIMESTAMP);
    } else { glQueryCounter(q[n % 8][1], GL_TIMESTAMP); ++n; }
}
#include "ray_shadows.inc"
static void AoApply(PGRAPHState* pg, const char* why, bool redrawn) {
    AoFrame& f = g_ao; f.done = true;
    static LARGE_INTEGER last = {}; static float mix = 0; static unsigned long long last_epoch = 0;
    if (f.stencil * 2 > f.world) { ++g_ao_stats[2]; mix = 0; return; }
    if (f.cameras != 1) { ++g_ao_stats[1]; return; }
    const Surface& s = pg->surface_color; const Surface& z = pg->surface_zeta;
    if (!pg->gl_zeta_buffer || !s.bound_valid || !z.bound_valid || s.bound_swizzle || z.bound_swizzle || s.bound_fmt != GL_RGBA8 ||
        z.bound_fmt != GL_DEPTH24_STENCIL8 || s.bound_w != z.bound_w || s.bound_h != z.bound_h) { ++g_ao_stats[1]; return; }
    if (!s.draw_dirty && !redrawn) { ++g_ao_stats[5]; return; }   // already handed on: changing it now would not reach every reader
    // Ease in over a quarter second whenever the world (re)appears.
    LARGE_INTEGER now, hz; QueryPerformanceCounter(&now); QueryPerformanceFrequency(&hz);
    if (g_nv2a_present_epoch - last_epoch > 2) mix = 0;
    else mix = std::min(1.0f, mix + float(double(now.QuadPart - last.QuadPart) / hz.QuadPart * 4.0));
    last = now; last_epoch = g_nv2a_present_epoch;
    const AoConfig& c = Nv2aAoConfig();
    if (c.view) mix = 1.0f;
    if (mix <= 0) return;
    if (c.time) AoTimer(true);
    // Detaching the framebuffer orders the title's drawing before the shaders read it.
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    const BounceConfig& b = Nv2aBounce(); float bounce = b.strength * kBounceFull * mix; int bounce_view = b.view; bool first_map = b.first_map;
    if (b.turns == 1) { static const float share[4] = {0, 0.5f, 1, 1}; bounce = share[g_nv2a_present_epoch & 3] * kBounceFull; bounce_view = (g_nv2a_present_epoch & 3) == 3; }
    if (b.turns == 3) { const unsigned turn = unsigned(g_nv2a_present_epoch & 3); bounce = turn % 3 ? kBounceFull : 0; first_map = turn == 1; }
    if (b.turns == 2 && !(g_nv2a_present_epoch / 240 % 2)) bounce = 0;
    const unsigned pw = s.bound_w * g_render_scale, ph = s.bound_h * g_render_scale;
    if (bounce > 0) BounceCollect(pg->gl_color_buffer, pg->gl_zeta_buffer, pw, ph, f.proj, b.radius, f.marked != 0);
    LongCall long_light("room light, all");
    if (c.strength > 0) AoRun(pg->gl_color_buffer, pg->gl_zeta_buffer, pw, ph, f.proj, c.strength * mix, c.radius, c.wide, c.view, f.marked != 0);
    if (bounce > 0) BounceAdd(pg->gl_color_buffer, pg->gl_zeta_buffer, pw, ph, f.proj, bounce, bounce_view, first_map);
    if (gh_rt::wanted()) { LongCall long_rays("ray tracing"); gh_rt::apply(pg, pw, ph, mix); }
    glBindFramebuffer(GL_FRAMEBUFFER, pg->gl_framebuffer);
    Nv2aForeignActiveTexture(GL_TEXTURE0);
    glUseProgram(pg->shader_binding ? pg->shader_binding->gl_program : 0);
    ++g_nv2a_render_serial; ++g_ao_stats[0]; f.applied = true;
    if (c.time) AoTimer(false);
    if (c.trace && g_ao_stats[0] % 60 == 1) Nv2aGlLog("ambient occlusion trace: frame %llu before %s, %u world draws, %u see-through parts marked", g_nv2a_present_epoch, why, f.world, f.marked);
    if (Nv2aGlDebugChecks()) pgraph_check_gl_errors("in ambient occlusion");
}
static const unsigned kAoWorldDraws = 24;
// Of the previous frame: a well filled room keeps the old limit, so nothing changes there.
static unsigned g_ao_need = kAoWorldDraws;
static unsigned g_ao_why[8];   // trace only: which check turned a see-through draw away
static void AoNewFrame() {
    if (g_ao.epoch == g_nv2a_present_epoch) return;
    if (g_ao.epoch != ~0ull) {
        if (!g_ao.done) ++g_ao_stats[3];
        else g_ao_stats[4] += g_ao.after;
        const AoConfig& c = Nv2aAoConfig();
        static unsigned told = 0;
        if (c.trace && g_ao.world >= g_ao.need && (!g_ao.applied || g_ao.after > 8) && told < 400) { ++told;
            Nv2aGlLog("ambient occlusion trace: frame %llu %s: %u world draws, %u after, cameras %u, stencil %u, half width %g; runs %u inside %u expected %u; turned away: %u other viewport, %u small, %u own glass, %u light, %u waiting; %u tried; stats %llu %llu %llu %llu %llu", g_ao.epoch,
                g_ao.applied ? "shaded early" : "NOT shaded", g_ao.world, g_ao.after, g_ao.cameras, g_ao.stencil, g_ao.viewport,
                g_ao.runs, g_ao.inside, g_ao_inside, g_ao_why[0], g_ao_why[1], g_ao_why[2], g_ao_why[3], g_ao_why[4], g_ao_why[5], g_ao_stats[0], g_ao_stats[1], g_ao_stats[2], g_ao_stats[3], g_ao_stats[5]); }
        if (g_nv2a_present_epoch % 3600 == 0) Nv2aGlLog("ambient occlusion: shaded %llu frames; skipped: no camera %llu, page turn %llu, not a room %llu, released early %llu; world draws after shading %llu",
            g_ao_stats[0], g_ao_stats[1], g_ao_stats[2], g_ao_stats[3], g_ao_stats[5], g_ao_stats[4]);
    }
    if (g_ao.epoch != ~0ull) {
        const bool room = g_ao.world >= g_ao.need;
        g_ao_inside = room ? g_ao.inside : 0;
        g_ao_total = room ? g_ao.world + g_ao.after : 0; memcpy(g_ao_at, g_ao.at, sizeof g_ao_at);
        g_ao_need = room && g_ao.world >= 2 * kAoWorldDraws ? kAoWorldDraws : Nv2aRoomNeeds(room);
    }
    memset(g_ao_why, 0, sizeof g_ao_why);
    g_ao = AoFrame{}; g_ao.epoch = g_nv2a_present_epoch;
}
// Whether the group of see-through draws that starts here is the last one, with
// everything solid behind it. Counting the previous frame's groups is not enough:
// a burning mummy adds one among the solid objects, and the first frame without it
// waited for a group that never came and was not shaded at all. Where the group
// comes tells them apart. (The frame it appears in is still shaded a little early:
// what is drawn after it goes without, once. Holding back instead misses whole
// frames at camera cuts.) GH_LEGACY_AO_ORDER=1 only counts, as before.
static bool AoLastGroup(AoFrame& f) {
    static const bool legacy = getenv("GH_LEGACY_AO_ORDER") != nullptr;
    const unsigned here = f.world;
    if (f.runs > g_ao_inside) return true;
    if (legacy || !f.runs || f.runs > 8) return false;
    const unsigned then = g_ao_at[f.runs - 1];
    return (here > g_ao_total ? here - g_ao_total : g_ao_total - here) < (here > then ? here - then : then - here);
}
// Before a draw binds its surfaces: the finished world is still attached.
static void AoBeforeDraw(PGRAPHState* pg) {
    if (!Nv2aAoConfig().on) return;
    AoNewFrame();
    AoFrame& f = g_ao;
    const uint32_t c0 = pg->regs[NV_PGRAPH_CONTROL_0];
    const bool writes_depth = (c0 & NV_PGRAPH_CONTROL_0_ZENABLE) && (c0 & NV_PGRAPH_CONTROL_0_ZWRITEENABLE);
    const bool blend = pg->regs[NV_PGRAPH_BLEND] & NV_PGRAPH_BLEND_EN;
    // Glows drawn through the stencil (dying zombies) are see-through things too.
    const bool stencil = pg->regs[NV_PGRAPH_CONTROL_1] & NV_PGRAPH_CONTROL_1_STENCIL_TEST_ENABLE;
    if (f.world < f.least || pg->gl_color_buffer != f.tex || pg->surface_color.buffer_dirty) return;
    if (pg->surface_type == NV097_SET_SURFACE_FORMAT_TYPE_SWIZZLE || !(blend || stencil) || writes_depth) return;
    // Shadow decals carry a texture projection where the world has its viewport.
    float half_width; memcpy(&half_width, &pg->vsh_constants[58][0], 4);
    if (half_width != f.viewport) { ++g_ao_why[0]; return; }
    if (pg->surface_color.bound_w != 640) { ++g_ao_why[1]; return; }   // a mirror's half-size picture
    // An object's own glass is drawn right after its solid part, among the solid
    // objects. It shares that part's position; the see-through list proper does not.
    if (!memcmp(f.place, pg->vsh_constants[96], sizeof f.place)) { ++g_ao_why[2]; return; }
    // A lit room gets its light from another picture, laid over it before the objects.
    if (pg->regs[NV_PGRAPH_TEXOFFSET0] == f.other) { ++g_ao_why[3]; return; }
    if (!f.in_run) { f.in_run = true; if (f.runs < 8) f.at[f.runs] = f.world + f.after; ++f.runs; }
    if (f.done || f.world < f.need || !AoLastGroup(f)) { ++g_ao_why[4]; return; }
    ++g_ao_why[5];
    AoApply(pg, "a see-through draw", true);   // that draw marks the picture as drawn again
}
// After the surfaces are bound: count the world and note its camera.
static void AoCountDraw(PGRAPHState* pg, bool world_draw) {
    if (!Nv2aAoConfig().on) return;
    AoFrame& f = g_ao;
    const uint32_t c0 = pg->regs[NV_PGRAPH_CONTROL_0];
    const bool solid = (c0 & NV_PGRAPH_CONTROL_0_ZENABLE) && (c0 & NV_PGRAPH_CONTROL_0_ZWRITEENABLE);
    if (solid && f.tex == pg->gl_color_buffer) memcpy(f.place, pg->vsh_constants[96], sizeof f.place);
    if (solid && f.tex && f.tex != pg->gl_color_buffer && f.world >= f.least) f.other = pg->surface_color.offset;
    if (!world_draw) return;
    if (f.in_run && f.tex == pg->gl_color_buffer) { f.in_run = false; f.inside = f.runs; }
    if (f.done) { if (pg->gl_color_buffer == f.tex) ++f.after; return; }
    if (f.tex != pg->gl_color_buffer) {
        if (f.world >= f.need) return;   // the room is already found
        f.rtDraws = f.rtCount = 0; f.rtOverflow = false;
        f.tex = pg->gl_color_buffer; f.offset = pg->surface_color.offset; f.world = f.cameras = f.stencil = 0;
        const bool shown = Nv2aRoomFew() && Nv2aWasShown(f.tex);
        f.need = shown ? g_ao_need : kAoWorldDraws; f.least = shown ? kRoomLasts : kAoWorldDraws;
    }
    ++f.world;
    if (pg->regs[NV_PGRAPH_CONTROL_1] & NV_PGRAPH_CONTROL_1_STENCIL_TEST_ENABLE) ++f.stencil;
    float m[4];
    if (GET_MASK(pg->regs[NV_PGRAPH_CSV0_D], NV_PGRAPH_CSV0_D_MODE) != 2 || (pg->regs[NV_PGRAPH_CONTROL_0] & NV_PGRAPH_CONTROL_0_Z_PERSPECTIVE_ENABLE)) return;
    if (!AoReadCamera(pg->vsh_constants, m)) return;   // skinned programs keep bones there
    if (!f.cameras) {
        memcpy(f.proj, m, sizeof m); memcpy(&f.viewport, &pg->vsh_constants[58][0], 4); f.cameras = 1;
        if (gh_rt::enabled()) {
            memcpy(f.rtViewport, pg->vsh_constants[58], 8);
            memcpy(f.rtViewport+2, pg->vsh_constants[59], 8);
        }
    }
    else if (memcmp(f.proj, m, sizeof m)) f.cameras = 2;
}
// Before the finished picture is copied or shown: a frame without anything see-through.
static void AoBeforeRelease(PGRAPHState* pg) {
    if (!Nv2aAoConfig().on || g_ao.done || g_ao.world < g_ao.need || g_ao.epoch != g_nv2a_present_epoch) return;
    if (pg->gl_color_buffer != g_ao.tex || !pg->surface_color.draw_dirty || pg->surface_color.bound_w != 640) return;
    const char* why = nullptr;
    switch (g_download_site) {
    case 0x9F: why = "a copy"; break;
    case 1638: why = "the flip"; break;
    default: return;
    }
    if (Nv2aAoConfig().trace) { static unsigned told = 0; if (told < 400) { ++told; Nv2aGlLog("ambient occlusion trace: frame %llu shaded late at %s, %u groups, %u expected", g_nv2a_present_epoch, why, g_ao.runs, g_ao_inside); } }
    AoApply(pg, why, false);
}
// Clearing the depth starts another view of the same picture.
static void AoBeforeClear(PGRAPHState* pg, GLbitfield mask) {
    if (!Nv2aAoConfig().on) return;
    AoNewFrame();
    if (g_ao.tex && pg->surface_color.offset != g_ao.offset) return;   // another picture (candlelight)
    if (mask & GL_STENCIL_BUFFER_BIT) g_ao.marked = 0;
    if (mask & GL_DEPTH_BUFFER_BIT) { g_ao.rtDraws = g_ao.rtCount = 0; g_ao.rtOverflow = false; g_ao.world = g_ao.stencil = g_ao.cameras = g_ao.runs = g_ao.inside = 0; g_ao.done = g_ao.in_run = false; }
}
// Marks see-through depth writers. The renderer's fixed-state cache believes
// the stencil test is off while a mark is set, so leaving that state
// invalidates the cache before the next draw's state is applied.
static int g_ao_mark = -1;
static int AoWantedMark(PGRAPHState* pg) {
    int want = -1;
    if (Nv2aAoConfig().on && !g_ao.done && g_ao.world && pg->gl_color_buffer == g_ao.tex && pg->surface_zeta.bound_fmt == GL_DEPTH24_STENCIL8) {
        const uint32_t c0 = pg->regs[NV_PGRAPH_CONTROL_0];
        const bool writes = (c0 & NV_PGRAPH_CONTROL_0_ZENABLE) && (c0 & NV_PGRAPH_CONTROL_0_ZWRITEENABLE);
        const bool ghost = (pg->regs[NV_PGRAPH_BLEND] & NV_PGRAPH_BLEND_EN) && GET_MASK(c0, NV_PGRAPH_CONTROL_0_ZFUNC) == NV_PGRAPH_CONTROL_0_ZFUNC_LESS;
        if (writes && !(pg->regs[NV_PGRAPH_CONTROL_1] & NV_PGRAPH_CONTROL_1_STENCIL_TEST_ENABLE)) {
            if (ghost) {
                static const bool turns = getenv("GH_AO_WIPE_AB") != nullptr;   // cost comparison only
                if (!g_ao.marked++ && !(turns && (g_nv2a_present_epoch / 240 & 1))) {   // the title never clears this bit: marks from earlier frames would pile up until nothing is shaded
                    glDisable(GL_SCISSOR_TEST); glStencilMask(0x80);
                    glClearStencil(0); glClear(GL_STENCIL_BUFFER_BIT);
                    g_fixed_gl_state_valid = g_scissor_viewport_valid = false;
                }
                want = 0x80;
            }
            else if (g_ao.marked) want = 0;   // something solid in front takes the pixel back
        }
    }
    if (want < 0 && g_ao_mark >= 0) g_fixed_gl_state_valid = false;
    g_ao_mark = want;
    return want;
}
static void AoSetMark(int mark) {
    glEnable(GL_STENCIL_TEST); glStencilMask(0x80);
    glStencilFunc(GL_ALWAYS, mark, 0x80); glStencilOp(GL_KEEP, GL_KEEP, GL_REPLACE);
}
