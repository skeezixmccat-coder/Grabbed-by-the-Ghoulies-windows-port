// ---- Bounced colour (locally authored) ----
// GH_BOUNCE=1..100 lets surfaces light each other: a red carpet warms the wall
// beside it. Unset or 0 is off and changes nothing. It runs at the same moment
// as ambient occlusion, on the finished solid world, under the same guards, so
// glows, smoke and text are untouched. Included by ambient_occlusion.inc.
//
// Every point looks along a few lines across the picture. Each surface found
// there covers part of the half circle above the point; only parts not already
// covered by something nearer pass light on (visibility bit masks, Therrien et
// al. 2023, written from the paper). What lies outside the picture cannot give
// light. The title's picture holds lit colours only, so the surface's own
// colour is estimated by comparing a pixel with the brightness around it.
// GH_BOUNCE_VIEW=1 shows the gathered light alone. GH_BOUNCE_AB=1 cycles off,
// 50%, 100% and that view frame by frame, for pictures of one moment; =2 takes
// turns of 240 frames off and on, to compare the cost; =3 cycles off, 100% with
// the first brightness map, 100% and off. GH_BOUNCE_MAP=1 keeps that first map.
static const float kBounceFull = 1.4f;   // 100% is meant to be a touch too much
struct BounceConfig { float strength = 0, radius = 160; int view = 0, turns = 0; bool first_map = false; };
static const BounceConfig& Nv2aBounce() {
    static BounceConfig config = [] {
        BounceConfig c; char v[16] = {};
        auto number = [&](const char* name, int low, int high, int fallback) {
            DWORD n = GetEnvironmentVariableA(name, v, sizeof v);
            if (!n) return fallback;
            char* end = nullptr; const long x = n < sizeof v ? strtol(v, &end, 10) : -1;
            if (n >= sizeof v || end == v || *end || x < low || x > high) Nv2aGlUnknown("%s must be %d-%d", name, low, high);
            return int(x);
        };
        c.strength = number("GH_BOUNCE", 0, 100, 0) / 100.0f;
        c.radius = float(number("GH_BOUNCE_RADIUS", 10, 600, 160));
        c.view = number("GH_BOUNCE_VIEW", 0, 1, 0); c.turns = number("GH_BOUNCE_AB", 0, 3, 0); c.first_map = number("GH_BOUNCE_MAP", 0, 1, 0) != 0;
        if (c.strength > 0) Nv2aGlLog("bounced colour: strength %.0f%%, reach %.0f", c.strength * 100, c.radius);
        return c;
    }();
    static const float start = config.strength;
    if (live::touched.load(std::memory_order_relaxed)) {   // read again by the caller only between frames
        static unsigned long long seen = ~0ull;
        if (seen != g_nv2a_present_epoch) { seen = g_nv2a_present_epoch; config.strength = live::Now(live::Bounce, int(start * 100 + 0.5f)) / 100.0f; }
    }
    return config;
}
static const char* const kBounceSource = R"GLSL(
layout(binding = 4) uniform sampler2D distanceTex;
layout(binding = 5) uniform sampler2D colourTex;
layout(binding = 0, rgba16f) writeonly uniform image2D outColour;
layout(binding = 1, rgba16f) writeonly uniform image2D outNormal;
float dist(ivec2 p) { return texelFetch(distanceTex, clamp(p, ivec2(0), ivec2(u_size.zw) - 1), 0).r; }
vec3 place(ivec2 p, float w) { return vec3(((vec2(p) + 0.5) / u_size.zw * 2.0 - 1.0) * u_proj.xy * w, -w); }
vec3 slope(ivec2 p, ivec2 step, vec3 c, float w) {
    float a = dist(p - step), b = dist(p + step);
    return abs(a - w) < abs(b - w) ? c - place(p - step, a) : place(p + step, b) - c;
}
void main() {
    ivec2 p = ivec2(gl_GlobalInvocationID.xy);
    if (any(greaterThanEqual(p, ivec2(u_size.zw)))) return;
    vec3 sum = vec3(0.0); float level = 0.0;
    for (int i = 0; i < 4; ++i) {
        vec2 at = (vec2(p) + 0.25 + 0.5 * vec2(i & 1, i >> 1)) * float(u_div) / u_size.xy;
        vec3 l = pow(textureLod(colourTex, at, 0.0).rgb, vec3(2.2)); sum += l;
        level += log2(dot(l, vec3(0.2126, 0.7152, 0.0722)) + 0.004);   // see "around" in the last step
    }
    imageStore(outColour, p, vec4(sum * 0.25, level * 0.25));
    float w = dist(p); vec3 n = vec3(0.0);
    if (w < kFar) {
        vec3 c = place(p, w); n = normalize(cross(slope(p, ivec2(1, 0), c, w), slope(p, ivec2(0, 1), c, w)));
        if (dot(n, c) > 0.0) n = -n;
    }
    imageStore(outNormal, p, vec4(n, 0.0));
})GLSL";
static const char* const kBounceGather = R"GLSL(
layout(binding = 4) uniform sampler2D distanceTex;
layout(binding = 5) uniform sampler2D colourTex;
layout(binding = 6) uniform sampler2D normalTex;
layout(binding = 0, rgba16f) writeonly uniform image2D outLight;
const float kPi = 3.14159265;
const int kSlices = 3, kSteps = 10;
vec3 place(ivec2 p, float w) { return vec3(((vec2(p) + 0.5) / u_size.zw * 2.0 - 1.0) * u_proj.xy * w, -w); }
void main() {
    // Every other point, like a chessboard; the first smoothing pass fills the gaps.
    ivec2 g = ivec2(gl_GlobalInvocationID.xy), p = ivec2(g.x * 2 + (g.y & 1), g.y);
    if (any(greaterThanEqual(p, ivec2(u_size.zw)))) return;
    float w = texelFetch(distanceTex, p, 0).r;
    if (w >= kFar || w <= kNear) { imageStore(outLight, p, vec4(0.0)); return; }
    vec3 c = place(p, w), v = -normalize(c), n = texelFetch(normalTex, p, 0).xyz;
    vec2 reach = u_look.x / (w * u_proj.xy) * 0.5 * u_size.zw;
    reach *= min(1.0, 0.6 * u_size.w / reach.y);
    ivec2 q = g & 3;
    int order = ((q.x ^ q.y) & 1) * 8 + (q.y & 1) * 4 + ((q.x ^ q.y) >> 1) * 2 + (q.y >> 1);
    float turn = (float(order) + 0.5) / 16.0, shift = (float((order * 5 + 3) & 15) + 0.5) / 16.0;
    vec3 light = vec3(0.0);
    for (int s = 0; s < kSlices; ++s) {
        float phi = (float(s) + turn) * kPi / float(kSlices);
        vec2 way = vec2(cos(phi), sin(phi));
        vec3 dir = vec3(way, 0.0), flat_dir = dir - dot(dir, v) * v, axis = normalize(cross(flat_dir, v));
        vec3 pn = n - axis * dot(n, axis);
        float a = sign(dot(flat_dir, pn)) * acos(clamp(dot(pn, v) / max(length(pn), 1e-5), 0.0, 1.0));
        uint covered = 0u;
        for (int i = 0; i < kSteps; ++i) {
            float t = (float(i) + shift) / float(kSteps), apart = 2.0 * t * reach.y / float(kSteps); t *= t;
            ivec2 off = ivec2(round(way * max(reach * t, vec2(1.0) + float(i))));
            float level = clamp(log2(max(apart, 1.0)) - 1.0, 0.0, 4.0);
            for (int side = 0; side < 2; ++side) {
                ivec2 r = side == 0 ? p + off : p - off;
                if (off == ivec2(0) || any(lessThan(r, ivec2(0))) || any(greaterThanEqual(r, ivec2(u_size.zw)))) continue;
                float rw = texelFetch(distanceTex, r, 0).r;
                if (rw <= kNear || rw >= kFar) continue;
                vec3 to = place(r, rw) - c; float far = length(to); vec3 l = to / max(far, 1e-5);
                // Nothing in the picture tells how thick a thing is; further away, gaps between samples widen.
                vec3 back = to - v * max(8.0, 0.15 * far);
                vec2 angle = acos(clamp(vec2(dot(l, v), dot(normalize(back), v)), -1.0, 1.0)) * (side == 0 ? 1.0 : -1.0);
                vec2 span = clamp((angle - a) / kPi + 0.5, 0.0, 1.0);
                span = vec2(min(span.x, span.y), max(span.x, span.y));
                int first = int(floor(span.x * 32.0)), many = int(ceil(span.y * 32.0)) - first;
                if (first > 31 || many < 1) continue;
                uint bits = (many >= 32 ? 0xffffffffu : (1u << many) - 1u) << first, fresh = bits & ~covered;
                covered |= bits;
                if (fresh == 0u) continue;
                float facing = smoothstep(0.0, 0.15, dot(texelFetch(normalTex, r, 0).xyz, -l));
                float part = float(bitCount(fresh)) / 32.0 * length(cross(l, v)) * max(dot(n, l), 0.0);
                float fade = clamp((u_look.x * 1.3 - far) / (0.6 * u_look.x), 0.0, 1.0);
                light += textureLod(colourTex, (vec2(r) + 0.5) / u_size.zw, level).rgb * part * facing * fade;
            }
        }
    }
    light *= kPi / float(kSlices);
    light *= (1.0 - smoothstep(0.6, 1.0, w / u_look.z)) * smoothstep(kNear, kNearFull, w);
    imageStore(outLight, p, vec4(light, 1.0));
})GLSL";
static const char* const kBounceSmooth = R"GLSL(
layout(binding = 4) uniform sampler2D distanceTex;
layout(binding = 5) uniform sampler2D lightTex;
layout(binding = 0, rgba16f) writeonly uniform image2D outLight;
float dist(ivec2 p) { return texelFetch(distanceTex, clamp(p, ivec2(0), ivec2(u_size.zw) - 1), 0).r; }
void main() {
    ivec2 p = ivec2(gl_GlobalInvocationID.xy); int s = int(u_layer.x);
    if (any(greaterThanEqual(p, ivec2(u_size.zw)))) return;
    float w = dist(p);
    if (w >= kFar) { imageStore(outLight, p, vec4(0.0)); return; }
    float k = 1.0 / w;
    float l = 1.0 / dist(p - ivec2(1, 0)), r = 1.0 / dist(p + ivec2(1, 0)), d = 1.0 / dist(p - ivec2(0, 1)), u = 1.0 / dist(p + ivec2(0, 1));
    vec2 g = vec2(abs(l - k) < abs(r - k) ? k - l : r - k, abs(d - k) < abs(u - k) ? k - d : u - k);
    vec3 sum = vec3(0.0); float total = 0.0;
    for (int y = -2; y <= 2; ++y) for (int x = -2; x <= 2; ++x) {
        ivec2 o = ivec2(x, y) * s, q = p + o;
        if (s == 1 && ((q.x + q.y) & 1) != 0) continue;   // not gathered
        if (any(lessThan(q, ivec2(0))) || any(greaterThanEqual(q, ivec2(u_size.zw)))) continue;
        float near = clamp(1.0 - abs(1.0 / dist(q) - k - dot(g, vec2(o))) * w * 40.0 / float(s), 0.0, 1.0);
        float m = near * (abs(x) == 2 ? 0.5 : 1.0) * (abs(y) == 2 ? 0.5 : 1.0);
        sum += m * texelFetch(lightTex, q, 0).rgb; total += m;
    }
    imageStore(outLight, p, vec4(total > 0.0 ? sum / total : vec3(0.0), 1.0));
})GLSL";
static const char* const kBounceApply = R"GLSL(
layout(binding = 4) uniform sampler2D depthTex;
layout(binding = 5) uniform sampler2D distanceTex;
layout(binding = 6) uniform sampler2D lightTex;
layout(binding = 7) uniform sampler2D colourTex;
layout(binding = 0, rgba8) uniform image2D colour;
const vec3 kBright = vec3(0.2126, 0.7152, 0.0722);
// The coarse map read with a smooth curve (cubic B-spline from four linear
// reads). Plain linear reads showed the map's own squares as large faint steps
// beside slanted bright edges, such as under the Baron's window.
vec4 coarse(vec2 at) {
    vec2 size = vec2(textureSize(colourTex, 4)), x = at * size - 0.5, f = fract(x), b = x - f;
    vec2 f2 = f * f, f3 = f2 * f, w0 = (1.0 - f) * (1.0 - f) * (1.0 - f) / 6.0, w1 = (4.0 - 6.0 * f2 + 3.0 * f3) / 6.0, w3 = f3 / 6.0, w2 = 1.0 - w0 - w1 - w3;
    vec2 g0 = w0 + w1, g1 = w2 + w3, h0 = (b - 0.5 + w1 / g0) / size, h1 = (b + 1.5 + w3 / g1) / size;
    return g0.y * (g0.x * textureLod(colourTex, h0, 4.0) + g1.x * textureLod(colourTex, vec2(h1.x, h0.y), 4.0)) +
           g1.y * (g0.x * textureLod(colourTex, vec2(h0.x, h1.y), 4.0) + g1.x * textureLod(colourTex, h1, 4.0));
}
void main() {
    ivec2 p = ivec2(gl_GlobalInvocationID.xy);
    if (any(greaterThanEqual(p, ivec2(u_size.xy)))) return;
    float d = texelFetch(depthTex, p, 0).r;
    vec4 c = imageLoad(colour, p); vec3 light = vec3(0.0);
    if (d < 1.0) {
        float w = u_proj.w / (d + u_proj.z);
        if (w <= kNear && u_look.w < 0.5) return;   // HUD models
        vec2 at = (vec2(p) + 0.5) / float(u_div) - 0.5; ivec2 b = ivec2(floor(at)); vec2 f = at - vec2(b);
        float total = 0.0;
        for (int i = 0; i < 4; ++i) {
            ivec2 o = ivec2(i & 1, i >> 1), q = clamp(b + o, ivec2(0), ivec2(u_size.zw) - 1);
            float m = (o.x == 1 ? f.x : 1.0 - f.x) * (o.y == 1 ? f.y : 1.0 - f.y) + 0.001;
            m /= 0.002 + abs(texelFetch(distanceTex, q, 0).r - w) / w;
            light += m * texelFetch(lightTex, q, 0).rgb; total += m;
        }
        // One true bounce is barely visible in rooms this dark: 100% is four times that,
        // which also stands in for the later bounces, with the colour brought out a little.
        light *= 4.0 * u_look.y / total;
        light = max(mix(vec3(dot(light, kBright)), light, 1.35), vec3(0.0));
        light /= 1.0 + 0.8 * max(light.r, max(light.g, light.b));   // beside a lamp, ease off instead of washing out
    }
    if (u_look.w > 0.5) { imageStore(colour, p, vec4(pow(light, vec3(1.0 / 2.2)), c.a)); return; }
    if (max(light.r, max(light.g, light.b)) < 0.00002) return;
    vec3 own = pow(c.rgb, vec3(2.2));
    // The usual brightness here, as an average of its logarithm: one bright window
    // or lamp in the neighbourhood does not make the wall beside it count as dark paint.
    vec2 here = (vec2(p) + 0.5) / u_size.xy;
    float around = u_layer.y > 0.5 ? dot(textureLod(colourTex, here, 4.0).rgb, kBright) : exp2(coarse(here).a) - 0.004;
    vec3 surface = min(own / (2.0 * around + 0.004), vec3(0.9));
    surface = mix(surface, vec3(dot(surface, kBright)), 0.25);   // no paint is perfectly one colour
    vec3 lit = pow(own + surface * light, vec3(1.0 / 2.2));
    float grain = fract(52.9829189 * fract(dot(vec2(p), vec2(0.06711056, 0.00583715)))) - 0.5;   // hides steps in dark places
    vec3 more = max(lit - c.rgb, vec3(0.0));
    imageStore(colour, p, vec4(c.rgb + max(more + grain / 255.0 * min(more * 255.0, vec3(1.0)), vec3(0.0)), c.a));
})GLSL";
struct BounceTargets { GLuint distance = 0, colour = 0, normal = 0, light = 0, smooth = 0; unsigned w = 0, h = 0; };
static BounceTargets g_bounce;
static GLuint g_bounce_prog[6] = {}, g_bounce_sampler[2] = {};
static void BounceStage(int stage) {   // GH_AO_TIME=1 only: card time of each stage, read eight frames later
    static const bool on = Nv2aRc3Flag("GH_AO_TIME"); if (!on) return;
    static GLuint q[8][10] = {}; static bool used[8][10] = {}; static unsigned n = 0, count = 0; static double sum[10] = {};
    if (!q[0][0]) glGenQueries(80, &q[0][0]);
    if (stage == 0) { ++n;
        GLuint64 t[10] = {}; bool all = true;
        for (int i = 0; i < 10; ++i) if (used[n % 8][i]) glGetQueryObjectui64v(q[n % 8][i], GL_QUERY_RESULT, &t[i]); else all = false;
        if (all) { for (int i = 1; i < 10; ++i) sum[i] += i == 9 ? 0 : double(t[i] - t[i - 1]) * 1e-6; sum[9] += double(t[9] - t[8]) * 1e-6;
            if (++count == 240) { Nv2aGlLog("bounced colour stages, ms: distance %.3f marks %.3f source %.3f mips %.3f gather %.3f smooth %.3f %.3f | (occlusion %.3f) apply %.3f", sum[1]/count, sum[2]/count, sum[3]/count, sum[4]/count, sum[5]/count, sum[6]/count, sum[7]/count, sum[8]/count, sum[9]/count);
                count = 0; for (double& s : sum) s = 0; } }
    }
    glQueryCounter(q[n % 8][stage], GL_TIMESTAMP); used[n % 8][stage] = true;
}
static int BounceDiv(unsigned h) { return std::max(1u, (h + 1439) / 1440) * 2; }   // at most 720 rows
static void BounceStep(int i, unsigned w, unsigned h, const float proj[4], float strength, float radius, int view, float stride, bool first_map, GLuint out, GLenum access, GLenum format, unsigned gw, unsigned gh) {
    glUseProgram(g_bounce_prog[i]);
    glUniform4f(0, 1.0f / proj[0], 1.0f / proj[1], proj[2], proj[3]);
    glUniform4f(1, float(w), float(h), float(g_bounce.w), float(g_bounce.h));
    glUniform4f(2, radius, strength, proj[3] / (1.0f + proj[2]), float(view)); glUniform1i(3, BounceDiv(h));
    glUniform4f(4, stride, first_map ? 1.0f : 0.0f, 0, 0);
    glBindImageTexture(0, out, 0, GL_FALSE, 0, access, format);
    glDispatchCompute((gw + 7) / 8, (gh + 7) / 8, 1);
    glMemoryBarrier(GL_TEXTURE_FETCH_BARRIER_BIT | GL_SHADER_IMAGE_ACCESS_BARRIER_BIT | GL_TEXTURE_UPDATE_BARRIER_BIT);
}
static void BounceUse(int unit, GLuint tex, int smooth) { glActiveTexture(GL_TEXTURE0 + unit); glBindTexture(GL_TEXTURE_2D, tex); glBindSampler(unit, g_bounce_sampler[smooth]); }
static void BounceDone() {
    glMemoryBarrier(GL_FRAMEBUFFER_BARRIER_BIT | GL_TEXTURE_FETCH_BARRIER_BIT | GL_TEXTURE_UPDATE_BARRIER_BIT);
    for (int i = 0; i < 2; ++i) glBindImageTexture(i, 0, 0, GL_FALSE, 0, GL_READ_ONLY, GL_RGBA8);
    for (int u = 7; u >= 4; --u) { glActiveTexture(GL_TEXTURE0 + u); glBindTexture(GL_TEXTURE_2D, 0); glBindSampler(u, 0); }
}
// Collects the light from `colour` as the title drew it, before occlusion darkens it.
static void BounceCollect(GLuint colour, GLuint depth, unsigned w, unsigned h, const float proj[4], float radius, bool marks) {
    BounceTargets& t = g_bounce;
    if (!g_bounce_prog[0]) {
        const char* const body[6] = {kAoDistance, kAoMarks, kBounceSource, kBounceGather, kBounceSmooth, kBounceApply};
        static const char* const name[6] = {"bounce distance", "bounce marks", "bounce source", "bounce gather", "bounce smooth", "bounce apply"};
        for (int i = 0; i < 6; ++i) g_bounce_prog[i] = AoProgram(body[i], name[i]);
        glGenSamplers(2, g_bounce_sampler);
        for (int i = 0; i < 2; ++i) {
            glSamplerParameteri(g_bounce_sampler[i], GL_TEXTURE_MIN_FILTER, i ? GL_LINEAR_MIPMAP_LINEAR : GL_NEAREST); glSamplerParameteri(g_bounce_sampler[i], GL_TEXTURE_MAG_FILTER, i ? GL_LINEAR : GL_NEAREST);
            glSamplerParameteri(g_bounce_sampler[i], GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE); glSamplerParameteri(g_bounce_sampler[i], GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        }
    }
    const int d = BounceDiv(h); const unsigned lw = (w + d - 1) / d, lh = (h + d - 1) / d;
    glActiveTexture(GL_TEXTURE4);
    if (t.w != lw || t.h != lh) {
        GLuint old[5] = {t.distance, t.colour, t.normal, t.light, t.smooth}; if (t.w) glDeleteTextures(5, old);
        GLuint mips; glGenTextures(1, &mips); glBindTexture(GL_TEXTURE_2D, mips); glTexStorage2D(GL_TEXTURE_2D, 5, GL_RGBA16F, lw, lh);
        t = {AoTexture(GL_R32F, lw, lh), mips, AoTexture(GL_RGBA16F, lw, lh), AoTexture(GL_RGBA16F, lw, lh), AoTexture(GL_RGBA16F, lw, lh), lw, lh};
    }
    // Render surfaces have one level and default parameters: make them complete.
    glBindTexture(GL_TEXTURE_2D, colour);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 0); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glMemoryBarrier(GL_SHADER_IMAGE_ACCESS_BARRIER_BIT); BounceStage(0);
    BounceUse(4, depth, 0); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 0);
    auto run = [&](int i, GLuint out, GLenum format, float stride = 1) { BounceStep(i, w, h, proj, 0, radius, 0, stride, false, out, GL_WRITE_ONLY, format, i == 3 ? (lw + 1) / 2 : lw, lh); };
    run(0, t.distance, GL_R32F); BounceStage(1);
    if (marks) {
        glTexParameteri(GL_TEXTURE_2D, GL_DEPTH_STENCIL_TEXTURE_MODE, GL_STENCIL_INDEX);
        run(1, t.distance, GL_R32F);
        glTexParameteri(GL_TEXTURE_2D, GL_DEPTH_STENCIL_TEXTURE_MODE, GL_DEPTH_COMPONENT);
    }
    BounceStage(2); BounceUse(4, t.distance, 0); BounceUse(5, colour, 1);
    glBindImageTexture(1, t.normal, 0, GL_FALSE, 0, GL_WRITE_ONLY, GL_RGBA16F);
    run(2, t.colour, GL_RGBA16F); BounceStage(3);
    glGenerateTextureMipmap(t.colour); BounceStage(4);
    BounceUse(5, t.colour, 1); BounceUse(6, t.normal, 0);
    run(3, t.light, GL_RGBA16F); BounceStage(5);
    BounceUse(5, t.light, 0); run(4, t.smooth, GL_RGBA16F, 1); BounceStage(6);
    BounceUse(5, t.smooth, 0); run(4, t.light, GL_RGBA16F, 4); BounceStage(7);
    BounceDone();
}
static void BounceAdd(GLuint colour, GLuint depth, unsigned w, unsigned h, const float proj[4], float strength, int view, bool first_map) {
    BounceStage(8); BounceUse(4, depth, 0); BounceUse(5, g_bounce.distance, 0); BounceUse(6, g_bounce.light, 0); BounceUse(7, g_bounce.colour, 1);
    glMemoryBarrier(GL_SHADER_IMAGE_ACCESS_BARRIER_BIT);
    BounceStep(5, w, h, proj, strength, 0, view, 1, first_map, colour, GL_READ_WRITE, GL_RGBA8, w, h); BounceStage(9);
    BounceDone();
}
