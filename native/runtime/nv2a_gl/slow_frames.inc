// ---- What a slow frame spent its time on (locally authored) ----
// Render thread only. Texture work is rare enough to time always; a frame
// whose own work passes 30 ms, or its texture work 3 ms, writes one line to the log (at most 200).
extern "C" unsigned long long g_nv2a_present_epoch;
enum { kSlowUnswizzle, kSlowConvert, kSlowUpload, kSlowPackHash, kSlowRefill, kSlowVerify, kSlowVertex, kSlowNames, kSlowParams, kSlowKinds };
static double g_slow_ms[kSlowKinds] = {};
static unsigned g_slow_n[kSlowKinds] = {};
static unsigned long long g_slow_bytes = 0;
extern "C" { double g_slow_verify_worst = 0; }
static unsigned g_slow_rt[3] = {};   // ray tracing: times the room was forgotten, triangles stored in the last picture, its draws
struct SlowScope {
    int id; LARGE_INTEGER t0;
    explicit SlowScope(int i) : id(i) { QueryPerformanceCounter(&t0); }
    ~SlowScope() {
        static const double k = [] { LARGE_INTEGER f; QueryPerformanceFrequency(&f); return 1000.0 / f.QuadPart; }();
        LARGE_INTEGER t; QueryPerformanceCounter(&t);
        g_slow_ms[id] += (t.QuadPart - t0.QuadPart) * k; ++g_slow_n[id];
    }
};
static void SlowFrameEnd(double work_ms) {
    static unsigned lines = 0; static unsigned long long since = 0;
    if (g_nv2a_present_epoch - since > 10000) { since = g_nv2a_present_epoch; lines = std::min(lines, 160u); }   // 40 more for every 10000 pictures: a later room must show too
    g_slow_verify_worst = std::max(g_slow_verify_worst, g_slow_ms[kSlowVerify]);
    double texture_ms = 0; for (int i = 0; i < kSlowParams; ++i) texture_ms += g_slow_ms[i];   // "create" contains the others
    if ((work_ms > 30.0 || texture_ms > 3.0) && lines < 200) {
        ++lines;
        Nv2aGlLog("slow frame %llu: work %.1f ms; texture layout %.1f/%u, palette %.1f/%u, upload %.1f/%u (%llu KiB), pack lookup %.1f/%u, HD refill %.1f/%u, verify %.1f/%u, vertex copy %.1f/%u, names %.1f/%u, create %.1f/%u; ray room %u, stored %u of %u draws",
            g_nv2a_present_epoch, work_ms, g_slow_ms[0], g_slow_n[0], g_slow_ms[1], g_slow_n[1], g_slow_ms[2], g_slow_n[2], g_slow_bytes >> 10,
            g_slow_ms[3], g_slow_n[3], g_slow_ms[4], g_slow_n[4], g_slow_ms[5], g_slow_n[5], g_slow_ms[6], g_slow_n[6], g_slow_ms[7], g_slow_n[7], g_slow_ms[8], g_slow_n[8], g_slow_rt[0], g_slow_rt[1], g_slow_rt[2]);
    }
    // With the detailed profiler on: every profiler zone's share of the frame.
    if (g_nv2a_profile_enabled) {
        static unsigned long long last[32] = {}, tsc0 = 0; static LARGE_INTEGER q0;
        LARGE_INTEGER q, f; QueryPerformanceCounter(&q); QueryPerformanceFrequency(&f); const unsigned long long tsc = __rdtsc();
        if (!tsc0) { tsc0 = tsc; q0 = q; }
        else if (work_ms > 30.0) {
            const double ms = 1000.0 * (q.QuadPart - q0.QuadPart) / f.QuadPart / double(tsc - tsc0);
            char line[900]; int n = 0;
            for (int i = 0; i < 32; ++i) { const double v = (g_nv2a_prof[i] - last[i]) * ms; if (v > 0.2) n += snprintf(line + n, sizeof line - n, " %d:%.1f", i, v); }
            line[n] = 0; Nv2aGlLog("slow frame zones %llu (ms):%s", g_nv2a_present_epoch, line);
        }
        memcpy(last, g_nv2a_prof, sizeof last);
    }
    memset(g_slow_ms, 0, sizeof g_slow_ms); memset(g_slow_n, 0, sizeof g_slow_n); g_slow_bytes = 0;
}

// One driver call that holds the render thread for 8 ms or more is named in the
// log (at most 300). Drivers finish a prepared effect the first time it is drawn.
struct LongCall {
    const char* what; const ShaderBinding* b; unsigned long long t0;
    explicit LongCall(const char* w, const ShaderBinding* p = nullptr) : what(w), b(p), t0(__rdtsc()) {}
    ~LongCall() {
        static const unsigned long long limit = [] {   // 8 ms in time-stamp ticks
            LARGE_INTEGER f, a, c; QueryPerformanceFrequency(&f); QueryPerformanceCounter(&a); const unsigned long long t = __rdtsc();
            do QueryPerformanceCounter(&c); while (c.QuadPart - a.QuadPart < f.QuadPart / 500);
            return (__rdtsc() - t) * 4; }();
        const unsigned long long took = __rdtsc() - t0;
        if (b) ++b->uniform_cache->uses;
        if (took < limit) return;
        static unsigned lines = 0; if (lines++ >= 300) return;
        Nv2aGlLog("long call: %s %.1f ms, frame %llu, effect %u use %llu", what, 8.0 * took / limit, g_nv2a_present_epoch, b ? b->gl_program : 0u, b ? b->uniform_cache->uses : 0ull);
    }
};
