// Thrown objects: same arc at every frame rate.
//
// The title solves an exact arc for its gravity (0xCBD90), then adds one frame
// of gravity to the vertical speed, and flies the object with a step that moves
// by the old speed (0x1488D0). Together the object crosses the solved point
// g*t*h/2 away from it, where h is the frame time: low at the original 30 fps,
// less so at higher rates, so throws passed higher the faster the game ran.
// Adding g*(1/30 - h)/2 at launch makes the flight at any h pass through the
// same points as the original 30 fps flight. At 30 fps nothing changes.
// GH_RC3_THROW_ARC=1 restores RC3. GH_THROW_TRACE=1 (diagnostic) logs flights.
//
// Small items (bottles, cans, rolls) carry a collision ball, and the same step
// also moves them one ball radius further every frame: the end of the collision
// sweep becomes the new position. At 30 fps that is part of the intended speed;
// at 240 fps it happened eight times as often and the item flew several times
// too fast. Scaling that part by the frame time gives the 30 fps speed at any
// rate, and the sweep still covers the whole path. Items without a ball never
// had it. GH_RC3_THROW_SPEED=1 restores RC3.
namespace throwarc {
bool fix = true, fix_speed = true, trace = false;
struct Flight { uint32_t object = 0; float target[3]{}, last[3]{}, gravity = 0, time = 0, elapsed = 0; int steps = 0; } flights[8];
int next_flight = 0;
constexpr uint32_t kLaunchCall = 0xcbf4a, kLaunch = 0x148e60, kFlightCall = 0x14a23a, kFlight = 0x1488d0;

float ObjectTimeScale(uint32_t object) {   // the title's own rule, repeated in every update
    if (*At<float>(0x4312dc) > 0 || *At<float>(object + 0x930) > 0) return 0;
    return *At<float>(0x4312c4) * *At<float>(object + 0x92c);
}
__declspec(naked) void __cdecl GuestPosition(uint32_t, float*) {
    __asm { push esi
            push edi
            mov esi,[esp+12]
            mov edi,[esp+16]
            mov eax,0x412a0
            call eax
            pop edi
            pop esi
            ret }
}
extern "C" void __cdecl ThrowLaunch(uint32_t object, float* velocity, float gravity) {
    const float dt = *At<float>(0x5096c0), scale = ObjectTimeScale(object);
    const float before = velocity[1];
    if (fix && gravity != 0) velocity[1] += gravity * scale * (1.0f / 30 - dt) * 0.5f;
    if (!trace) return;
    Flight& f = flights[next_flight++ & 7]; f = Flight{}; f.object = object; f.gravity = gravity;
    memcpy(f.target, At<float>(object + 0xe74), 12); GuestPosition(object, f.last);
    const float dx = f.target[0] - f.last[0], dz = f.target[2] - f.last[2], v2 = velocity[0] * velocity[0] + velocity[2] * velocity[2];
    f.time = v2 > 0 ? (dx * velocity[0] + dz * velocity[2]) / v2 : 0;
    Log("throw: launch %08x dt %.6f scale %.3f from %.2f %.2f %.2f to %.2f %.2f %.2f velocity %.2f %.3f->%.3f %.2f gravity %.0f flight %.4f s",
        object, double(dt), double(scale), double(f.last[0]), double(f.last[1]), double(f.last[2]), double(f.target[0]), double(f.target[1]), double(f.target[2]),
        double(velocity[0]), double(before), double(velocity[1]), double(velocity[2]), double(gravity), double(f.time));
}
extern "C" void __cdecl ThrowStep(uint32_t object) {
    if (!trace) return;
    for (auto& f : flights) if (f.object == object) {
        float p[3]; GuestPosition(object, p);
        const float h = *At<float>(0x5096c0) * ObjectTimeScale(object);
        if (f.steps && f.elapsed + 1e-6f >= f.time) {   // crossed the target plane during the last step
            Log("throw: arrive %08x after %d steps %.4f s, off target by %.3f %.3f %.3f", object, f.steps, double(f.elapsed),
                double(p[0] - f.target[0]), double(p[1] - f.target[1]), double(p[2] - f.target[2]));
            f.object = 0; return;
        }
        if (f.steps < 8) Log("throw: step %d %08x at %.3f %.3f %.3f speed %.2f %.2f %.2f h %.5f hit %u", f.steps, object, double(p[0]), double(p[1]), double(p[2]),
            double(*At<float>(object + 0x3c)), double(*At<float>(object + 0x40)), double(*At<float>(object + 0x44)), double(h), *At<uint32_t>(object + 0xc44));
        if (f.steps && *At<uint32_t>(object + 0xc44)) { Log("throw: hit something %08x after %.4f of %.4f s at %.2f %.2f %.2f", object, double(f.elapsed), double(f.time), double(p[0]), double(p[1]), double(p[2])); f.object = 0; return; }
        memcpy(f.last, p, 12); f.elapsed += h; ++f.steps;
    }
}
// Diagnostic: what the aiming code decided at the moment of release. The state
// holds the wanted aim (+0x24), the smoothed aim (+0x30) and its options.
struct Aim { uint32_t tracker = 0; float at[3]{}, velocity[3]{}; } g_last_aim;
extern "C" void __cdecl ThrowLead(uint32_t tracker) {
    g_last_aim.tracker = tracker;
    memcpy(g_last_aim.at, At<float>(tracker + 0x20), 12); memcpy(g_last_aim.velocity, At<float>(tracker + 0x5c), 12);
}
static void LogRelease(uint32_t state, uint32_t held, const float* aim) {
    const float *want = At<float>(state + 0x24), *smooth = At<float>(state + 0x30); const Aim& a = g_last_aim;
    Log("throw: release dt %.6f after %.4f s, item %08x kind %u held-first %08x lead-time %.3f; target %08x at %.2f %.2f %.2f moving %.2f %.2f %.2f; want %.2f %.2f %.2f smoothed %.2f %.2f %.2f final %.2f %.2f %.2f; mode %u spread %.3f range %.2f flags %u %u %u",
        double(*At<float>(0x5096c0)), double(*At<float>(state + 0x10)), held, unsigned(*At<uint8_t>(*At<uint32_t>(held + 0x4c) ? *At<uint32_t>(held + 0x4c) + 0x93d : held)), *At<uint32_t>(held + 0x48),
        double(*At<float>(held + 0x7c)), a.tracker, double(a.at[0]), double(a.at[1]), double(a.at[2]), double(a.velocity[0]), double(a.velocity[1]), double(a.velocity[2]),
        double(want[0]), double(want[1]), double(want[2]), double(smooth[0]), double(smooth[1]), double(smooth[2]), double(aim[0]), double(aim[1]), double(aim[2]),
        *At<uint32_t>(state + 0x58), double(*At<float>(state + 0x5c)), double(*At<float>(state + 0x40)), *At<uint32_t>(state + 0x48), *At<uint32_t>(state + 0x4c), *At<uint32_t>(state + 0x50));
}
// A diagnostic must never stop the game: an unexpected item layout only loses the line.
extern "C" void __cdecl ThrowRelease(uint32_t state, uint32_t held, const float* aim) {
    __try { LogRelease(state, held, aim); } __except (EXCEPTION_EXECUTE_HANDLER) { Log("throw: release not readable"); }
}
__declspec(naked) void LeadThunk() {
    __asm { pushad
            push ebx
            call ThrowLead
            add esp,4
            popad
            push 0xa4100
            ret }
}
__declspec(naked) void ReleaseThunk() {
    __asm { pushad
            push ebx
            push eax
            push ebp
            call ThrowRelease
            add esp,12
            popad
            push 0x1b5d0
            ret }
}
// Entered in place of the title's calls; every register and argument is passed on.
__declspec(naked) void LaunchThunk() {
    __asm { pushad
            push dword ptr [esp+36]
            push eax
            push ebx
            call ThrowLaunch
            add esp,12
            popad
            push 0x148e60
            ret }
}
__declspec(naked) void FlightThunk() {
    __asm { pushad
            push dword ptr [esp+36]
            call ThrowStep
            add esp,4
            popad
            push 0x1488d0
            ret }
}
// 0x1534c0 returns 1/speed for the ball-radius push; ST(0) carries the result.
extern "C" float __cdecl ThrowPushScale() { return *At<float>(0x5096c0) * 30.0f; }
__declspec(naked) void PushThunk() {
    __asm { push dword ptr [esp+4]
            mov eax,0x1534c0
            call eax
            add esp,4
            push eax
            push ecx
            push edx
            call ThrowPushScale
            pop edx
            pop ecx
            pop eax
            fmulp st(1),st(0)
            ret }
}
void Redirect(uint32_t site, uint32_t target, void (*thunk)()) {
    auto* code = At<uint8_t>(site); int32_t rel; memcpy(&rel, code + 1, 4);
    if (code[0] != 0xE8 || site + 5 + rel != target) Stop(301, "throw call %08x differs from original", site);
    rel = int32_t(reinterpret_cast<uintptr_t>(thunk) - (reinterpret_cast<uintptr_t>(code) + 5));
    memcpy(code + 1, &rel, 4);
    if (!FlushInstructionCache(GetCurrentProcess(), code, 5)) Stop(301, "throw patch cache flush failed");
}
void Patch(uint32_t base, uint32_t size) {
    if (kLaunchCall < base || uint64_t(kFlightCall) + 5 > uint64_t(base) + size) return;
    fix = g_timing_fields && !LabSwitch("GH_RC3_THROW_ARC"); fix_speed = g_timing_fields && !LabSwitch("GH_RC3_THROW_SPEED"); trace = LabSwitch("GH_THROW_TRACE");
    if (fix_speed) { Redirect(0x148b99, 0x1534c0, PushThunk); Log("throws: small items keep their 30 fps speed"); }
    if (!fix && !trace) return;
    Redirect(kLaunchCall, kLaunch, LaunchThunk);
    if (trace) {
        Redirect(kFlightCall, kFlight, FlightThunk);
        Redirect(0xa3a4a, 0xa4100, LeadThunk); Redirect(0xa3c8b, 0x1b5d0, ReleaseThunk);
    }
    Log("throws: %s", fix ? "arc matched to the original 30 fps flight" : "original launch, traced");
}
}
