// T008 diagnostics only. Full XBE SHA is verified before initialization/mapping.
// Diagnostic experiments require test-run. GH_FRAME_RATE selects the public 30/60 modes.
extern std::atomic<uint64_t> g_presented_frames;
extern std::atomic<unsigned long long> g_vblanks;
bool g_timing_trace = false, g_present_interval_one = false, g_timing_audit = false, g_timing_fields = false;
// Locked 50fps: 50 Hz fields, interval ONE, conserved fields, and the title's own
// PAL50 field-rate divisor (50 instead of 60) for its frame delta and clamp.
bool g_timing_pal50 = false;
// 50/90/100 fps: the field rate the guest sees, and the divisor patched into
// the title's frame-delta routine in place of NTSC's 60 (0 = unpatched).
uint32_t g_timing_divisor = 0;
extern ULONGLONG g_input_script_origin;
bool g_timing_movement_watch=false;
uint32_t g_timing_watch_address=0, g_timing_watch_hits=0;
void LogStack(uint32_t,int);
uint32_t g_timing_consumed_fields=0;
uint32_t g_timing_previous_field=0;
bool g_timing_field_started=false;

#include "even_step.hpp"

uint32_t HighFieldRate(); uint32_t FieldsPerFrame(); bool LabSwitch(const char*);   // nv2a.inc
bool TimingOption(const wchar_t* name, const wchar_t* expected) {
    wchar_t value[32] = {};
    DWORD n = GetEnvironmentVariableW(name, value, _countof(value));
    if (!n) return false;
    if (n >= _countof(value) || wcscmp(value, expected))
        Stop(301, "T008 option must be its documented value or unset");
    return true;
}
void InitializeTimingResearch() {
    rateprobe::enabled=TimingOption(L"GH_RATE_LAB",L"1");
    g_timing_movement_watch = TimingOption(L"GH_TIMING_MOVEMENT_WATCH", L"1");
    g_timing_fields = TimingOption(L"GH_TIMING_FIELDS", L"1");
    g_timing_audit = TimingOption(L"GH_TIMING_AUDIT", L"1");
    g_timing_trace = TimingOption(L"GH_TIMING_TRACE", L"1");
    g_present_interval_one = TimingOption(L"GH_PRESENT_INTERVAL", L"1");
    wchar_t mode[8] = {};
    DWORD mode_n = GetEnvironmentVariableW(L"GH_FRAME_RATE", mode, _countof(mode));
    if (mode_n >= _countof(mode)) Stop(301,"GH_FRAME_RATE too long");
    HighFieldRate();   // validates the value
    bool double_fields = TimingOption(L"GH_VBLANK_HZ", L"119.88");
    if (g_timing_movement_watch && !g_timing_audit) Stop(301,"T008 movement watch requires audit");
    if (g_timing_audit && !g_timing_trace) Stop(301, "T008 audit requires GH_TIMING_TRACE=1");
    if (g_timing_fields || g_timing_trace || g_present_interval_one || double_fields) {
        wchar_t profile[32] = {};
        DWORD n = GetEnvironmentVariableW(L"GH_STORAGE_NAME", profile, _countof(profile));
        if (n >= _countof(profile) || wcscmp(profile, L"test-run"))
            Stop(301, "T008 experiments require GH_STORAGE_NAME=test-run");
        Log("timing research: trace=%u interval_one=%u double_fields=%u audit=%u consume_fields=%u; experimental, not gameplay acceptance",
            unsigned(g_timing_trace), unsigned(g_present_interval_one), unsigned(double_fields), unsigned(g_timing_audit), unsigned(g_timing_fields));
    }
    if (mode_n) {
        if (g_timing_fields || g_timing_trace || g_present_interval_one || double_fields || g_timing_audit || g_timing_movement_watch)
            Stop(301,"GH_FRAME_RATE cannot be combined with timing research overrides");
        g_timing_pal50 = !wcscmp(mode,L"50");
        g_timing_divisor = HighFieldRate();
        g_present_interval_one = g_timing_fields = g_timing_divisor || !wcscmp(mode,L"60");
        Log("frame rate: %ls (%s)", mode, g_timing_pal50 ? "experimental locked 50: 50 Hz fields, title PAL50 delta divisor" :
            g_timing_divisor ? "experimental high rate: matching field rate and title delta divisor" :
            g_timing_fields ? "experimental conserved-field timing" : "original two-field timing");
    }
}

struct TimingAuditSite { uint32_t address; const char* hash; };
const TimingAuditSite kTimingAuditSites[] = {
    {0xfc114, "4f431893f7868168dde14072022653472eb85d8f8c3d578d252e52411d44a2c4"},
    {0xfc3ec, "40dc7b7a4bed2c713c20620adf20c3813be0f6b652a44272efa7fb10dd21d56d"},
};
void PatchTimingAudit(uint32_t base, uint32_t size) {
    if (!g_timing_audit) return;
    for (const auto& site : kTimingAuditSites) {
        if (site.address < base || uint64_t(site.address)+16 > uint64_t(base)+size) continue;
        auto* code = At<uint8_t>(site.address);
        if (Sha256Hex(code,16) != site.hash)
            Stop(301,"T008 audit return site differs: %08x",site.address);
        code[0]=0x0f; code[1]=0x0b; // RET + unreachable INT3 padding -> UD2
        if (!FlushInstructionCache(GetCurrentProcess(),code,2)) Stop(301,"T008 audit cache flush");
        Log("timing audit: patched return %08x hash %s",site.address,site.hash);
    }
}
std::atomic<uint64_t> g_audit_vblank_resyncs{0}, g_audit_vblank_phase_lost{0};
std::atomic<uint64_t> g_audit_callbacks{0}, g_audit_flips{0}, g_audit_fields{0}, g_audit_skips{0};
float g_audit_last_dt=0, g_audit_last_raw=0;
uint32_t g_audit_entry_d4=0, g_audit_entry_d0=0;
uint64_t g_audit_entry_flips=0;

void RequireTimingReadable(uint32_t address, uint32_t size) {
    if(address<0x10000 || uint64_t(address)+size>=0x100000000ULL) Stop(301,"T008 invalid read extent");
    uintptr_t cursor=reinterpret_cast<uintptr_t>(At<uint8_t>(address)),end=cursor+size;
    while(cursor<end) {
        MEMORY_BASIC_INFORMATION info{};
        if(!VirtualQuery(reinterpret_cast<void*>(cursor),&info,sizeof(info)) || info.State!=MEM_COMMIT ||
           (info.Protect&(PAGE_NOACCESS|PAGE_GUARD)) || !info.RegionSize) Stop(301,"T008 unreadable observation %08x",address);
        uintptr_t next=reinterpret_cast<uintptr_t>(info.BaseAddress)+info.RegionSize;
        if(next<=cursor) Stop(301,"T008 invalid memory region");
        cursor=next;
    }
}

bool HandleTimingMovementWatch(CONTEXT* c) {
    if(!g_timing_movement_watch || !g_timing_watch_address || c->Dr0!=g_timing_watch_address || !(c->Dr6&1)) return false;
    Log("timing movement watch: hit=%u ms=%llu address=%08x x=%.9f next=%08x eax=%08x ebx=%08x ecx=%08x edx=%08x esi=%08x edi=%08x ebp=%08x esp=%08x",
        ++g_timing_watch_hits,GetTickCount64()-g_input_script_origin,g_timing_watch_address,double(*At<float>(g_timing_watch_address)),c->Eip,c->Eax,c->Ebx,c->Ecx,c->Edx,c->Esi,c->Edi,c->Ebp,c->Esp);
    LogStack(c->Esp,12);
    c->Dr6 &= ~1u;
    if(g_timing_watch_hits>=40) { c->Dr0=0; c->Dr7=0; }
    return true;
}

bool HandleTimingAudit(DWORD code, CONTEXT* c) {
    if (!g_timing_audit || code!=EXCEPTION_ILLEGAL_INSTRUCTION ||
        (c->Eip!=0xfc114 && c->Eip!=0xfc3ec)) return false;
    if (*At<uint16_t>(c->Eip)!=0x0b0f) Stop(301,"T008 audit trap bytes changed");
    if (c->Eip==0xfc3ec) {
        ++g_audit_callbacks;
        if (*At<uint32_t>(0x4e5cd8) || *At<uint32_t>(0x4e5cdc)) ++g_audit_skips;
        else {
            uint32_t argument=*At<uint32_t>(c->Esp+4);
            if (*At<uint8_t>(argument+8)&1) {
                g_audit_fields.fetch_add(*At<uint32_t>(0x5096d0));
                ++g_audit_flips;
            }
        }
    } else {
        g_audit_last_dt=*At<float>(0x5096c0); g_audit_last_raw=*At<float>(0x5096b8);
        Log("timing audit: frame tsc=%llu dt=%.9f raw=%.9f d8=%u d4=%u d0=%u entry_d4=%u entry_d0=%u entry_flips=%llu consumed=%u flips=%llu produced=%llu callbacks=%llu skips=%llu resyncs=%llu phase_lost_100ns=%llu",
            ReadXboxTsc(),double(g_audit_last_dt),double(g_audit_last_raw),*At<uint32_t>(0x5096d8),*At<uint32_t>(0x5096d4),*At<uint32_t>(0x5096d0),
            g_audit_entry_d4,g_audit_entry_d0,g_audit_entry_flips,g_timing_consumed_fields,g_audit_flips.load(),g_audit_fields.load(),g_audit_callbacks.load(),g_audit_skips.load(),g_audit_vblank_resyncs.load(),g_audit_vblank_phase_lost.load());
        uint32_t node=*At<uint32_t>(0x511b40);
        if (node) {
            if (node<0x1093c) Stop(301,"T008 invalid player node");
            uint32_t p=node-0x93c;RequireTimingReadable(p,0x940);
            if(g_timing_movement_watch && !g_timing_watch_address && GetTickCount64()-g_input_script_origin>=39900) {
                if(c->Dr7&0xff) Stop(301,"T008 movement watch cannot replace active debug registers");
                g_timing_watch_address=p+8;c->Dr0=p+8;c->Dr6=0;c->Dr7=0x000d0001;
                Log("timing movement watch: armed %08x",p+8);
            }
            Log("timing actor: tsc=%llu ms=%llu actor=%08x xyz=%.6f,%.6f,%.6f attached=%08x timer=%.6f step=%.6f rate=%.6f",
                ReadXboxTsc(),GetTickCount64()-g_input_script_origin,p,double(*At<float>(p+8)),double(*At<float>(p+12)),double(*At<float>(p+16)),*At<uint32_t>(p+0x88),
                double(*At<float>(p+0x930)),double(*At<float>(p+0x924)),double(*At<float>(p+0x92c)));
        }
        uint32_t list=*At<uint32_t>(0x5064e0);
        if (list) {
            RequireTimingReadable(list,16);
            uint32_t begin=*At<uint32_t>(list+4), end=*At<uint32_t>(list+8);
            if (end<begin || end-begin>0x8800 || (end-begin)%0x88) Stop(301,"T008 event list shape");
            if(end>begin) RequireTimingReadable(begin,end-begin);
            for(uint32_t a=begin;a<end;a+=0x88) {
                uint32_t id=*At<uint32_t>(a);
                if(id==4 || id==5) Log("timing event: tsc=%llu ms=%llu id=%u address=%08x remaining=%.9f state=%u",
                    ReadXboxTsc(),GetTickCount64()-g_input_script_origin,id,a,double(*At<float>(a+0x18)),*At<uint32_t>(0x5064d8));
            }
        }
        // Challenge requirements: table 0x2fddc8, update dispatch 0x4ab40.
        // IDs 16/17 update the float at +8 (0x49870 / 0x49790).
        uint32_t challenges=*At<uint32_t>(0x4e17d8);
        if(challenges) {
            RequireTimingReadable(challenges,16);
            uint32_t begin=*At<uint32_t>(challenges+4),end=*At<uint32_t>(challenges+8);
            if(end<begin || end-begin>0x1400 || (end-begin)%0x14) Stop(301,"T008 challenge list shape");
            if(end>begin) RequireTimingReadable(begin,end-begin);
            for(uint32_t a=begin;a<end;a+=0x14) {
                uint32_t id=*At<uint32_t>(a);
                if(id==16 || id==17) Log("timing challenge: tsc=%llu ms=%llu id=%u address=%08x seconds=%.9f state=%u result=%u",
                    ReadXboxTsc(),GetTickCount64()-g_input_script_origin,id,a,double(*At<float>(a+8)),*At<uint32_t>(0x4e17c8),*At<uint32_t>(0x4e17d0));
            }
        }
    }
    // Exact near RET semantics: no arithmetic flags, GPR, XMM or x87 mutation.
    c->Eip=*At<uint32_t>(c->Esp); c->Esp+=4;
    return true;
}

// ---- Stick-waggle escapes at 50/60 fps ----
// 0x109810 is the title's "waggle the stick" detector, used to shake off
// dizziness and to escape grabs (vampire coffin, etc.). Each call (once per
// frame) compares the stick with last frame's: if it moved more than
// params[0] (0.3), progress gains params[1] (0.5), otherwise it loses
// params[2] (0.1). All three are per-frame amounts tuned for 30 fps. At
// 60 fps the stick moves half as far between frames, so a normal spin rarely
// clears the threshold, and decay runs twice as often: escapes become nearly
// impossible. With 50/60/90/100/120 fps selected the routine is replaced by this
// copy, which runs the original 30 fps logic on a fixed 30 Hz clock: on frames
// between ticks nothing changes, and each tick compares the stick with the
// previous tick's. Scaling the per-frame amounts instead (the first version)
// fixed the coffin and dizziness at 50/60 fps but not the imp on Cooper's
// head at 90 fps: that escape needs progress held at exactly 1.0 for 0.067 s,
// and at 90+ fps any frame that sees no new controller sample (pads report
// at ~60-125 Hz) decays it and restarts the hold. At 30 fps the original code
// stays untouched.
// Registers: EAX = stick (x, y), ESI = state, EDI = params, [esp+4] = use
// the second (capped) progress. State: +0 previous stick, +8 progress (max 1),
// +C capped progress (max params[3]), +10 phase timer, +14 phase (1/2).
static bool g_waggle_force_k1 = false;   // self-test: original per-frame semantics, no clock
extern "C" uint32_t __cdecl WaggleScaled(const float* stick, float* s, const float* p, uint32_t use_capped) {
    const float k = 1.0f;
    float tick_dt = *At<float>(0x5096c0);   // the original's phase-timer step uses the frame delta
    if (!g_waggle_force_k1) {
        // Fixed 30 Hz clock per detector state (the title keeps one per use).
        struct Clock { float acc; ULONGLONG ms; };
        static std::unordered_map<const float*, Clock> clocks;
        const ULONGLONG now = GetTickCount64();
        auto it = clocks.find(s);
        if (it == clocks.end() || now - it->second.ms > 250) {   // new episode: tick at once
            if (clocks.size() > 256) clocks.clear();
            it = clocks.insert_or_assign(s, Clock{1.0f / 30.0f, now}).first;
        } else {
            float dt = *At<float>(0x5096c0);
            if (!(dt >= 0.0f) || dt > 0.25f) dt = 0.0f;
            it->second.acc += dt;
        }
        it->second.ms = now;
        if (it->second.acc < 1.0f / 30.0f - 1e-4f) {
            const uint32_t ph = *reinterpret_cast<const uint32_t*>(&s[5]);
            return (ph == 1 || ph == 2) ? 0 : ph - 2;   // same as a not-ready original call
        }
        it->second.acc -= 1.0f / 30.0f;
        if (it->second.acc > 1.0f / 30.0f) it->second.acc = 0.0f;   // never burst after a hitch
        tick_dt = 1.0f / 30.0f;
    }
    {   // Diagnostic summary per waggle episode (calls on consecutive frames).
        static uint64_t last_frame = 0, first_frame = 0; static unsigned calls = 0; static float best = 0, best_capped = 0;
        uint64_t frame = g_presented_frames.load();
        if (calls && frame > last_frame + 12) {
            Log("frame rate: waggle episode %u calls over %llu frames, best progress %.2f, capped %.2f", calls, last_frame - first_frame + 1, double(best), double(best_capped));
            calls = 0;
        }
        if (!calls) { first_frame = frame; best = best_capped = 0; }
        ++calls; last_frame = frame;
        if (s[2] > best) best = s[2]; if (s[3] > best_capped) best_capped = s[3];
    }
    const float old_x = s[0], old_y = s[1];
    memcpy(&s[0], &stick[0], 8);
    const float dx = old_x - stick[0], dy = old_y - stick[1];
    const float moved = sqrtf(dy * dy + dx * dx);
    if (moved > p[0] * k) {
        if (1.0f > s[2]) { s[2] = p[1] * k + s[2]; if (!(s[2] < 1.0f)) s[2] = 1.0f; }
        if (use_capped) { const float cap = p[3]; if (cap > s[3]) { s[3] = p[1] * k + s[3]; if (!(s[3] < cap)) s[3] = cap; } }
    } else {
        if (s[2] > 0.0f) { s[2] = s[2] - p[2] * k; if (!(0.0f < s[2])) s[2] = 0.0f; }
        if (s[3] > 0.0f) { s[3] = s[3] - p[2] * k; if (!(0.0f < s[3])) s[3] = 0.0f; }
    }
    {   static const bool trace = getenv("GH_WAGGLE_TRACE") != nullptr; static unsigned lines = 0;
        if (trace && lines < 4000) { ++lines;
            Log("waggle: frame %llu params %08x k %.3f moved %.3f (need %.3f) stick %.2f,%.2f progress %.3f capped %.3f/%.1f use %u phase %u timer %.3f",
                g_presented_frames.load(), uint32_t(reinterpret_cast<uintptr_t>(p)), double(k), double(moved), double(p[0] * k), double(stick[0]), double(stick[1]),
                double(s[2]), double(s[3]), double(p[3]), use_capped, *reinterpret_cast<uint32_t*>(&s[5]), double(s[4])); } }
    if (p == At<float>(0x4286d0)) {
        // Diagnostic for the imp-on-head escape (JumpOnOff state, 0x9a060):
        // the capped progress only grows while the state at -0x2c is 2, its
        // timer at -0x8 is 0 and the player flag check passes. One summary
        // line per episode shows which condition held escapes back.
        static uint64_t last = 0, first = 0; static unsigned n = 0, used = 0, st[5] = {}, ph2 = 0; static float tmin = 1e9f, tmax = 0, best = 0;
        const uint8_t* base = reinterpret_cast<const uint8_t*>(s) - 0x2c;
        uint32_t state = *reinterpret_cast<const uint32_t*>(base); float timer = *reinterpret_cast<const float*>(base + 0x24);
        uint64_t frame = g_presented_frames.load();
        if (n && frame > last + 12) {
            Log("frame rate: imp escape episode %u ticks: capped-progress enabled %u, phase-2 %u, state 0/1/2/3/other %u/%u/%u/%u/%u, timer %.3f..%.3f, best capped %.2f of %.1f",
                n, used, ph2, st[0], st[1], st[2], st[3], st[4], double(tmin), double(tmax), double(best), double(p[3]));
            n = used = ph2 = 0; memset(st, 0, sizeof st); tmin = 1e9f; tmax = 0; best = 0;
        }
        if (!n) first = frame;
        ++n; last = frame; used += use_capped ? 1 : 0; ph2 += *reinterpret_cast<const uint32_t*>(&s[5]) == 2; ++st[state < 4 ? state : 4];
        if (timer < tmin) tmin = timer; if (timer > tmax) tmax = timer; if (s[3] > best) best = s[3];
        (void)first;
    }
    uint32_t* phase = reinterpret_cast<uint32_t*>(&s[5]);
    const uint32_t ph = *phase;
    const bool ready = (ph == 1 && s[2] == 1.0f) || (ph == 2 && s[2] == 0.0f);
    if (!ready) { s[4] = 0.067f; return (ph == 1 || ph == 2) ? 0 : ph - 2; }
    const float step = *At<float>(0x4312dc) > 0.0f ? 0.0f : tick_dt * *At<float>(0x4312c4);
    if (s[4] > 0.0f) { s[4] = s[4] - step; if (!(0.0f < s[4])) s[4] = 0.0f; }
    if (s[4] != 0.0f) return 0;
    *phase = ph != 2 ? 2 : 1;
    return *phase;
}
// Original register convention -> cdecl; caller-visible XMM4-7 are preserved.
extern "C" __declspec(naked) void WaggleScaledThunk() {
    __asm {
        sub esp, 64
        movdqu [esp], xmm4
        movdqu [esp+16], xmm5
        movdqu [esp+32], xmm6
        movdqu [esp+48], xmm7
        push dword ptr [esp+68]
        push edi
        push esi
        push eax
        call WaggleScaled
        add esp, 16
        movdqu xmm4, [esp]
        movdqu xmm5, [esp+16]
        movdqu xmm6, [esp+32]
        movdqu xmm7, [esp+48]
        add esp, 64
        ret
    }
}
// Test diagnostic (GH_WAGGLE_SELFTEST=1): before patching, run the original
// routine and this copy (with k forced to 1) on the same random inputs and
// require identical results, proving the copy is exact apart from scaling.
static uint32_t CallOriginalWaggle(const float* stick, float* state, const float* p, uint32_t flag) {
    uint32_t result;
    __asm {
        push flag
        mov eax, stick
        mov esi, state
        mov edi, p
        mov ecx, 0x109810
        call ecx
        add esp, 4
        mov result, eax
    }
    return result;
}
static void WaggleSelfTest() {
    const float* tables[3] = {At<float>(0x30260c), At<float>(0x302728), At<float>(0x428660)};
    uint32_t rng = 12345; auto rnd = [&rng]() { rng = rng * 1664525u + 1013904223u; return (rng >> 8) / 16777216.0f; };
    unsigned mismatches = 0, ties = 0;
    for (unsigned i = 0; i < 20000; ++i) {
        float stick[2] = {rnd() * 2 - 1, rnd() * 2 - 1};
        float a[6], b[6];
        a[0] = rnd() * 2 - 1; a[1] = rnd() * 2 - 1;
        float pick = rnd(); a[2] = pick < 0.2f ? 1.0f : pick < 0.4f ? 0.0f : rnd();
        a[3] = rnd() * 12; a[4] = rnd() < 0.5f ? 0.0f : rnd() * 0.1f;
        uint32_t ph = uint32_t(rnd() * 4); memcpy(&a[5], &ph, 4);
        memcpy(b, a, sizeof a);
        const float* p = tables[i % 3]; uint32_t flag = rnd() < 0.5f;
        float dx = a[0] - stick[0], dy = a[1] - stick[1];
        if (fabsf(sqrtf(dx * dx + dy * dy) - p[0]) < 1e-5f) { ++ties; continue; }
        uint32_t ra = CallOriginalWaggle(stick, a, p, flag);
        g_waggle_force_k1 = true; uint32_t rb = WaggleScaled(stick, b, p, flag); g_waggle_force_k1 = false;
        (void)ra; (void)rb;   // EAX is not a result: the original leaves LAHF flag bits in it
        if (memcmp(a, b, sizeof a)) {
            if (++mismatches <= 5) Log("waggle self-test mismatch %u: ret %u/%u state %a,%a,%a,%a,%a,%08x vs %a,%a,%a,%a,%a,%08x", i, ra, rb,
                a[0], a[1], a[2], a[3], a[4], *reinterpret_cast<uint32_t*>(&a[5]), b[0], b[1], b[2], b[3], b[4], *reinterpret_cast<uint32_t*>(&b[5]));
        }
    }
    Log("waggle self-test: 20000 cases, %u mismatches, %u threshold ties skipped", mismatches, ties);
    if (mismatches) Stop(301, "waggle self-test failed");
}
void PatchWaggleScaling(uint32_t base, uint32_t size) {
    constexpr uint32_t site = 0x109810, length = 0x16a;
    if (!g_timing_fields || site < base || uint64_t(site) + length > uint64_t(base) + size) return;
    auto* code = At<uint8_t>(site);
    if (Sha256Hex(code, length) != "5c6b5dd7b0ef5b9d4a4bb60ab90a583bd73816c74e7dccae25af59e988d73d08")
        Stop(301, "waggle routine %08x differs from original", site);
    if (getenv("GH_WAGGLE_SELFTEST")) WaggleSelfTest();
    int32_t rel = int32_t(reinterpret_cast<uintptr_t>(&WaggleScaledThunk) - reinterpret_cast<uintptr_t>(code + 5));
    code[0] = 0xE9; memcpy(code + 1, &rel, 4);
    if (!FlushInstructionCache(GetCurrentProcess(), code, 5)) Stop(301, "waggle patch cache flush failed");
    Log("frame rate: stick-waggle escapes (%08x) scaled to the frame delta", site);
}

// ---- Firelight ----
// 0x1185e0 gives a fire's light a new random brightness every second frame: 15
// times a second at the original 30, but 72 at 144. The countdown it reads is
// ours instead, and runs out once per 1/15 s of game time (so it also stands
// still with the clock). GH_LEGACY_FIRELIGHT=1 leaves the title's own.
static uint32_t g_firelight_countdown = 2;   // 1: a new brightness in this update
static void FirelightTick(float dt) {
    static float held = 0;
    if (!(dt >= 0.0f) || dt > 0.25f) dt = 0.0f;
    held += dt;
    const bool due = held >= 1.0f / 15.0f - 1e-4f;
    if (due) { held -= 1.0f / 15.0f; if (held > 1.0f / 15.0f) held = 0; }
    g_firelight_countdown = due ? 1 : 2;
}
static void PatchFirelight(uint32_t base, uint32_t size) {
    constexpr uint32_t site = 0x1185f9;
    if (!g_timing_fields || getenv("GH_LEGACY_FIRELIGHT") || site < base || uint64_t(site) + 16 > uint64_t(base) + size) return;
    auto* code = At<uint8_t>(site);
    if (Sha256Hex(code, 16) != "45fe822e54d0fec4a0b15916e7be3e42cd2bc88f6fc0e7da637b2974b5a7fc50") Stop(301, "firelight site %08x differs from original", site);
    const uint32_t source = uint32_t(reinterpret_cast<uintptr_t>(&g_firelight_countdown));
    memcpy(code + 1, &source, 4);   // MOV EAX,[countdown]
    if (!FlushInstructionCache(GetCurrentProcess(), code, 16)) Stop(301, "firelight cache flush failed");
    Log("frame rate: firelight (%08x) changes 15 times a second of game time", site);
}

#include "throw_arc.inc"
extern bool g_present_hidden;
#include "photo_mode.inc"
#include "loading_timer.inc"
void PatchTimingResearch(uint32_t base, uint32_t size) {
    throwarc::Patch(base, size);
    photo::Patch(base, size);
    loadingtimer::Patch(base, size);
    PatchWaggleScaling(base, size);
    PatchFirelight(base, size);
    PatchTimingAudit(base,size);
    constexpr uint32_t delta_site=0xfc0a1;
    if(delta_site>=base && uint64_t(delta_site)+16<=uint64_t(base)+size) {
        auto* code=At<uint8_t>(delta_site);
        if(Sha256Hex(code,16)!="36b7f49ec4381d386ea401469023da3c23623c347721e8164b7125f07a4db8e5") Stop(301,"T008 delta read site differs");
        uint32_t source=uint32_t(reinterpret_cast<uintptr_t>(&g_timing_consumed_fields));
        memcpy(code+2,&source,4);memcpy(code+8,&source,4);
        if(!FlushInstructionCache(GetCurrentProcess(),code,16)) Stop(301,"T008 delta read cache flush");
        Log("timing fields: verified reads %08x, consuming eligible fields once",delta_site);
    }
    if (g_timing_divisor) {
        // The frame-delta routine divides elapsed fields by 50 when the title's
        // PAL50 flags are set and by 60 otherwise (clamp at fc043, delta at fc091).
        // Locked 50 runs 50 Hz fields, so both NTSC immediates become 50; the
        // 90/100/120 fps run matching fields and use that divisor the same way, so
        // a field still advances game time by exactly one field period.
        struct { uint32_t site, offset; const char* hash; } sites[] = {
            {0xfc043, 8, "396775871d87c566f39d2f4f648f5f6943f03f467a5374ab1d69ebc2c1565b39"},
            {0xfc091, 12, "587d5a8b18fc2bdf1bbbd381e69e560c91b60eacff88d3c36aee9d4791a8c508"}};
        for (const auto& s : sites) {
            if (s.site < base || uint64_t(s.site) + 16 > uint64_t(base) + size) continue;
            auto* code = At<uint8_t>(s.site);
            if (Sha256Hex(code, 16) != s.hash) Stop(301, "frame-rate site %08x differs from original", s.site);
            if (code[s.offset] != 0x3c) Stop(301, "frame-rate immediate %08x is not 60", s.site + s.offset);
            // Both sites hold full 32-bit immediates (b8 imm32 = MOV EAX, and
            // c7 04 24 imm32 = MOV [ESP]); nothing is sign-extended from a byte.
            // The first site is not the delta: it sets the longest step the game
            // accepts, 5 fields. RC3 scaled it too, so a slow frame lost game time
            // beyond 42 ms at 120 fps (21 ms at 240) instead of the original 83 ms.
            // The original limit is kept here; GH_RC3_STEP_LIMIT=1 restores RC3's.
            if (s.site == 0xfc043 && !g_timing_pal50 && !LabSwitch("GH_RC3_STEP_LIMIT")) { Log("frame rate: longest step kept at the original 5/60 s"); continue; }
            uint32_t immediate; memcpy(&immediate, code + s.offset, 4);
            if (immediate != 60) Stop(301, "frame-rate immediate %08x is not a 32-bit 60", s.site + s.offset);
            memcpy(code + s.offset, &g_timing_divisor, 4);
            if (!FlushInstructionCache(GetCurrentProcess(), code, 16)) Stop(301, "frame-rate divisor cache flush failed");
            Log("frame rate: verified rate site %08x; immediate %08x 60 -> %u", s.site, s.site + s.offset, g_timing_divisor);
        }
    }
    if (!g_present_interval_one) return;
    constexpr uint32_t site = 0x000fc33c;
    if (site < base || uint64_t(site) + 16 > uint64_t(base) + size) return;
    auto* code = At<uint8_t>(site);
    if (Sha256Hex(code, 16) != "2ca0c01b23ad0979ad2e7077e504106a90a616fb4e2c71ca2ef82f6aa0038304")
        Stop(301, "T008 interval site %08x differs from original", site);
    code[6] = 1; // original MOV byte ptr [video_config+0x18], TWO -> ONE
    if (!FlushInstructionCache(GetCurrentProcess(), code, 16)) Stop(301, "T008 interval cache flush failed");
    Log("timing research: verified interval instruction %08x; immediate %08x TWO -> ONE", site, site + 6);
}

struct TimingCaller { std::atomic<uint32_t> address{0}; std::atomic<uint64_t> calls{0}; };
TimingCaller g_timing_callers[64];
// The XAPI RDTSC wrapper has not adjusted ESP at its trap. This routine only
// observes CONTEXT and optionally updates the private field-consumption cell.
// HandleNativeTscFault remains the sole ABI writer.
void OverlayAddGameTime(float dt);   // perf_overlay.inc (SPEED row)
void TraceTimingCounter(const CONTEXT* c) {
    if (c->Eip != 0x14c2a0) return;
    // At the original 30 the routine reads the same count as before, by way of
    // our cell, so that the F10 menu can hold the clock there as well.
    if (!g_timing_fields && *At<uint32_t>(c->Esp)==0xfc06f) g_timing_consumed_fields=live::frozen.load(std::memory_order_relaxed) ? 0 : *At<volatile uint32_t>(0x5096d0);
    if (g_timing_fields && *At<uint32_t>(c->Esp)==0xfc06f) {
        uint32_t fields=*At<volatile uint32_t>(0x5096d8);
        g_timing_consumed_fields=g_timing_field_started ? uint32_t(fields-g_timing_previous_field) : *At<uint32_t>(0x5096d0);
        // The title counts fields in its vblank callback, which merges two that
        // arrive close together and would then run slightly slow. Use the exact
        // field count, except while the title itself holds that counter still.
        if (FieldsPerFrame() > 1) {
            static uint32_t previous_host=0; static bool previous_running=false;
            const uint32_t host=uint32_t(g_vblanks.load(std::memory_order_relaxed)), exact=host-previous_host;
            const bool running=!*At<uint32_t>(0x4e5cd8) && !*At<uint32_t>(0x4e5cdc);
            if (g_timing_field_started && running && previous_running && exact+2>=g_timing_consumed_fields && exact<=g_timing_consumed_fields+8) g_timing_consumed_fields=exact;
            previous_host=host;previous_running=running;
        }
        g_timing_previous_field=fields;g_timing_field_started=true;
        if (live::frozen.load(std::memory_order_relaxed)) g_timing_consumed_fields=0;   // drawn again, no time passes
        // Not while the title holds its own clock still, and not across it.
        static EvenStep even; static bool even_ready=false;
        static const bool uneven=LabSwitch("GH_UNEVEN_STEPS");   // 1 = as in 1.0.1
        const bool steady=!live::frozen.load(std::memory_order_relaxed) && !*At<uint32_t>(0x4e5cd8) && !*At<uint32_t>(0x4e5cdc);
        if (!uneven && steady && even_ready) g_timing_consumed_fields=even.Give(g_timing_consumed_fields,FieldsPerFrame());
        else even.Reset();
        even_ready=steady;
        if (steady) perfpanel::Stepped(float(g_timing_consumed_fields*1000.0/(HighFieldRate() ? HighFieldRate() : 60)));
        FirelightTick(*At<float>(0x5096c0));
        // Every ~10 s: game seconds advanced per wall second (should be 1.0)
        // and main updates per second, for the experimental frame-rate modes.
        static uint64_t window_start=0, updates=0; static double game_seconds=0;
        uint64_t now=ReadXboxTsc(); ++updates; game_seconds+=*At<float>(0x5096c0); OverlayAddGameTime(*At<float>(0x5096c0));
        if (pace::Open()) {
            const uint32_t node=*At<uint32_t>(0x511b40);
            pace::RecordGuest(*At<float>(0x5096c0),At<float>(0x507018),node>0x600000 ? At<float>(node-0x93c+8) : nullptr);
        }
        static uint64_t lastFields=0,lastFlips=0,lastQueue=0,lastSwap=0,lastFresh=0,lastAudio=0,lastResync=0;
        auto probe=[&](double wall) {
            if(!rateprobe::enabled)return;
            const uint64_t fields=g_vblanks.load(),flips=g_presented_frames.load(),queue=rateprobe::authoredQueue.load(),
                swaps=direct::swaps.load(),fresh=rateprobe::authoredSwap.load(),audio=rateprobe::audioDone.load(),
                resync=g_audit_vblank_resyncs.load();
            if(wall>0)Log("rate lab: wall %.3fs fields %llu guest flips %llu new authored queued %llu fresh WGL swaps %llu authored WGL swaps %llu audio packets completed %llu vblank reschedules %llu",
                wall,fields-lastFields,flips-lastFlips,queue-lastQueue,swaps-lastSwap,fresh-lastFresh,audio-lastAudio,resync-lastResync);
            lastFields=fields;lastFlips=flips;lastQueue=queue;lastSwap=swaps;lastFresh=fresh;lastAudio=audio;lastResync=resync;
        };
        if(!window_start) { window_start=now; updates=0; game_seconds=0; probe(0); }
        else if(now-window_start>=kXboxTscFrequency*10) {
            double wall=double(now-window_start)/kXboxTscFrequency;
            Log("frame rate: %.1f updates/s, game time %.3f s per wall second",updates/wall,game_seconds/wall);
            probe(wall);
            window_start=now; updates=0; game_seconds=0;
        }
    }
    if (!g_timing_trace) return;
    uint32_t caller = *At<uint32_t>(c->Esp);
    bool counted = false;
    for (auto& slot : g_timing_callers) {
        uint32_t address = slot.address.load(std::memory_order_relaxed);
        if (!address) {
            if (slot.address.compare_exchange_strong(address, caller))
                Log("timing research: XAPI caller return=%08x", caller);
            address = slot.address.load(std::memory_order_relaxed);
        }
        if (address == caller) { slot.calls.fetch_add(1, std::memory_order_relaxed); counted = true; break; }
    }
    if (!counted) Stop(301, "T008 caller histogram exhausted");
    if (caller != 0xfc06f) return;
    if (g_timing_audit) {
        if (*At<float>(0x5096c0)!=g_audit_last_dt || *At<float>(0x5096b8)!=g_audit_last_raw)
            Log("timing audit: intervening delta write dt=%.9f previous=%.9f raw=%.9f previous_raw=%.9f",double(*At<float>(0x5096c0)),double(g_audit_last_dt),double(*At<float>(0x5096b8)),double(g_audit_last_raw));
        g_audit_entry_d4=*At<uint32_t>(0x5096d4); g_audit_entry_d0=*At<uint32_t>(0x5096d0); g_audit_entry_flips=g_audit_flips.load();
    }
    static DWORD main_tid = 0;
    if (!main_tid) main_tid = GetCurrentThreadId();
    if (main_tid != GetCurrentThreadId()) Stop(301, "T008 main timing caller changed thread");
    static uint64_t start = 0, last_frames = 0, last_fields = 0, samples = 0;
    static double sum = 0, raw_sum = 0;
    static float lo = 1, hi = 0;
    uint64_t now = ReadXboxTsc();
    if (!start) {
        start = now; last_frames = g_presented_frames.load(); last_fields = g_vblanks.load();
        return; // no preceding main-frame sample on the first invocation
    }
    float dt = *At<float>(0x5096c0), raw = *At<float>(0x5096b8);
    if (!(dt >= 0 && dt <= 0.11f && raw >= 0 && raw < 3600)) Stop(301, "T008 invalid observed delta");
    ++samples; sum += dt; raw_sum += raw; lo = (std::min)(lo, dt); hi = (std::max)(hi, dt);
    if (now - start < kXboxTscFrequency * 2) return;
    uint64_t frames = g_presented_frames.load(), fields = g_vblanks.load();
    unsigned active = 0;
    for (uint32_t a = 0x4dea64; a < 0x4deb54; a += 12) if (*At<uint32_t>(a)) ++active;
    Log("timing research: previous_delta wall=%.6f samples=%llu frames=%llu total_frames=%llu fields=%llu dt_sum=%.6f raw_sum=%.6f min=%.6f max=%.6f interval=%u fields_per_flip=%u frame_callbacks=%u main_counter=%u",
        double(now - start) / kXboxTscFrequency, samples, frames-last_frames, frames, fields-last_fields,
        sum, raw_sum, double(lo), double(hi), *At<uint32_t>(0x181d6c), *At<uint32_t>(0x5096d0), active, *At<uint32_t>(0x4dea58));
    for (auto& slot : g_timing_callers) {
        uint64_t calls = slot.calls.exchange(0, std::memory_order_relaxed);
        if (calls) Log("timing research: caller=%08x calls=%llu", slot.address.load(), calls);
    }
    start = now; last_frames = frames; last_fields = fields; samples = 0;
    sum = raw_sum = 0; lo = 1; hi = 0;
}
