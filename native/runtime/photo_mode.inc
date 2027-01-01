// Copyright (C) 2026 skeezixmccat-coder. SPDX-License-Identifier: GPL-2.0-only
// ---- Photo mode (F2, or from the F10 menu) ----
// The scene stands still (live::frozen, as under the F10 menu) and the player
// flies the camera. The title draws every frame from one camera object: a
// position, pitch, yaw and roll, and a lens (see Lens below). Its values are replaced
// for the drawing only (0x33A20) and put back right after, so everything the
// title works out itself, from which rooms are visible to near and far planes,
// follows the new view, and the game logic never sees it. The HUD (0x132290)
// and on-screen text (0x5F330) are left out on request.
//
// Standing still, for photo mode and for the F10 menu: with the clock stopped
// most things keep their place, but loose pieces are still pushed apart a
// little in every update and drift through a paused scene. So while a room is
// frozen its update (0x11E4C0, 0x11E640) is left out altogether; drawing,
// loading and sound go on.
// Rolling (Start or P): the game plays on and the camera stays where it was put.
// The title steers Cooper by the camera as last drawn, so the sticks follow the
// shot by themselves.
// First person (F3 or the F10 menu): the same trick from Cooper's own eyes.
// Only Cooper has it; with anyone else, or in menus, the usual camera stays.
// GH_PHOTO_MODE=0: none of the title's calls are touched.
bool PresentationHasFocus();
extern std::atomic<HWND> g_present_window;
namespace photo {
bool ready = false;                      // the calls below are in place
std::atomic<bool> active{false}, reset{false}, rolling{false};
std::atomic<int> zoom{0};                // steps asked for since the last frame
std::atomic<int> speed{3};               // 1 to 6
std::atomic<bool> show_hud{false};
unsigned char clear_all = 0, stand_still = 0;
unsigned char hide_hud = 0;              // written and read by the title's own thread
struct Input { std::atomic<int> lx{0}, ly{0}, rx{0}, ry{0}, lift{0}, roll{0}; } pad;   // -1000 to 1000
std::atomic<int> shown_fov{86};
// Fields of view as players know them: degrees from side to side on a 16:9
// picture. The title's usual one is 55 from top to bottom, 86 across.
constexpr int kFovGame = 86, kFovGameLeast = 70, kFovGameMost = 120, kFovFirst = 124, kFovFirstLeast = 60, kFovFirstMost = 130;
constexpr float kFovFreeLeast = 10, kFovFreeMost = 150;
std::atomic<int> game_fov{kFovGame}, eyes_fov{kFovFirst};

constexpr float kReach = 400.0f;         // how far from where it started
constexpr uint32_t kActive = 0x4e16a0;   // the title's current camera object
struct View { float at[3], turn[3], fov; } view{};   // turn: pitch, yaw, roll; fov: top to bottom
struct Saved { uint32_t object = 0; uint8_t bytes[0x50]; } saved;   // object + 8 to + 0x58
float start[3] = {}; bool have = false; LONGLONG last = 0;

float Rad(float degrees) { return degrees * 0.017453293f; }
float Upright(float across) { return 2 * atanf(tanf(Rad(across) / 2) * 9 / 16) / 0.017453293f; }
float Across(float upright) { return 2 * atanf(tanf(Rad(upright) / 2) * 16 / 9) / 0.017453293f; }
// The camera object holds no angle but a lens in millimetres, before a film whose
// height depends on the picture's shape (0x42a460: shape, film height, usual lens;
// the shape is the object's own, or with 3 the screen's). -1 is the usual lens.
const float* Film(uint32_t object) {
    uint32_t shape = *At<uint32_t>(object + 0x30); if (shape == 3) shape = *At<uint32_t>(0x5077f8);
    return At<float>(0x42a460 + 12 * (shape < 3 ? shape : 0));
}
float Lens(uint32_t object, float upright) { return Film(object)[1] / (2 * tanf(Rad(upright) / 2)); }
float Curve(int v) {   // gentle in the middle, and deaf to a drifting stick
    const float a = fabsf(v / 1000.0f); if (a < 0.2f) return 0;
    const float k = (std::min(a, 1.0f) - 0.2f) / 0.8f; return (v < 0 ? -1.0f : 1.0f) * k * k * 0.75f + (v < 0 ? -1.0f : 1.0f) * k * 0.25f;
}
void Take(uint32_t object) {   // start from what the title shows: its finished camera
    const float* c = At<float>(0x507018); const float x = c[3], y = c[4], z = c[5], w = c[6];
    const float ahead[3] = {-2 * (x * z + y * w), -2 * (y * z - x * w), -(1 - 2 * (x * x + y * y))};
    const float right[3] = {1 - 2 * (y * y + z * z), 2 * (x * y + z * w), 2 * (x * z - y * w)};
    memcpy(view.at, At<float>(object + 8), 12); memcpy(start, view.at, 12);
    const float pitch = asinf(std::clamp(ahead[1], -1.0f, 1.0f)), yaw = atan2f(-ahead[0], -ahead[2]);
    const float level[3] = {cosf(yaw), 0, -sinf(yaw)}, up[3] = {sinf(yaw) * sinf(pitch), cosf(pitch), cosf(yaw) * sinf(pitch)};
    view.turn[0] = pitch; view.turn[1] = yaw;
    view.turn[2] = atan2f(right[0] * up[0] + right[1] * up[1] + right[2] * up[2], right[0] * level[0] + right[2] * level[2]);
    view.fov = std::clamp(*At<float>(0x507018 + 0x38), Upright(kFovFreeLeast), Upright(kFovFreeMost)); have = true;
}
void Fly(float dt) {
    int k[6] = {pad.lx, pad.ly, pad.rx, pad.ry, pad.lift, pad.roll}; float pace = float(1 << speed.load()) * 5;   // units a second
    if (PresentationHasFocus() && !g_present_hidden) {
        auto down = [](int key) { return (GetAsyncKeyState(key) & 0x8000) != 0; };
        auto add = [&](int i, int more, int less) { const int v = (down(more) - down(less)) * 1000; if (v) k[i] = v; };
        add(0, 'D', 'A'); add(1, 'W', 'S'); add(2, VK_RIGHT, VK_LEFT); add(3, VK_UP, VK_DOWN); add(4, 'C', 'Z'); add(5, 'E', 'Q');
        if (down(VK_SHIFT)) pace *= 3; if (down(VK_CONTROL)) pace /= 4;
        static POINT was{}; static bool held = false; POINT now{};
        const bool drag = down(VK_LBUTTON) && GetCursorPos(&now);
        if (drag && held) { const float t = view.fov * 0.00004f; view.turn[1] -= (now.x - was.x) * t; view.turn[0] -= (now.y - was.y) * t; }
        was = now; held = drag;
    }
    const float slow = std::clamp(view.fov / 55.0f, 0.1f, 1.5f);   // zoomed in, a small turn is a big one
    view.turn[1] -= Curve(k[2]) * 1.9f * slow * dt; view.turn[0] += Curve(k[3]) * 1.4f * slow * dt; view.turn[2] -= Curve(k[5]) * 0.9f * dt;
    view.turn[0] = std::clamp(view.turn[0], -1.5f, 1.5f); view.turn[1] = remainderf(view.turn[1], 6.2831853f); view.turn[2] = remainderf(view.turn[2], 6.2831853f);
    if (const int z = zoom.exchange(0)) view.fov = Upright(std::clamp(Across(view.fov) - 2.5f * z, kFovFreeLeast, kFovFreeMost));
    shown_fov.store(int(Across(view.fov) + 0.5f));
    const float cp = cosf(view.turn[0]), sp = sinf(view.turn[0]), cy = cosf(view.turn[1]), sy = sinf(view.turn[1]);
    const float go = Curve(k[1]) * pace * dt, side = Curve(k[0]) * pace * dt, lift = Curve(k[4]) * pace * dt;
    view.at[0] += -sy * cp * go + cy * side; view.at[1] += sp * go + lift; view.at[2] += -cy * cp * go - sy * side;
    for (int i = 0; i < 3; ++i) view.at[i] = std::clamp(view.at[i], start[i] - kReach, start[i] + kReach);
}
// ---- First person ----
// The player's character is the first in the list at 0x511B40 (its link is at
// +0x93C). +0x2AC: its place in the room, 3 rows of 4. +0x310: its model, whose
// +0x168 is the pose: a count, and from +0x10 one 4x4 matrix a bone that carries
// a point of the standing figure to where it is now. Cooper has 69 bones; 14 is
// the head, 15 to 18 the eyes at (-+0.6, 19, 0.3), and he faces +z. While a frame
// is prepared the same bones lie packed, 3 rows of 4 each; they are spread out to
// 4x4, turned, before the card gets them. Both forms are met here.
// Story scenes steer the title's camera with a quaternion, play with angles.
std::atomic<bool> first{false}, eyes{false};   // asked for; and really drawn that way in the last frame
std::atomic<int> turn_pad{0};                   // triggers, -1000 to 1000
// X and Y (keys E and Q): slowly down and up; both: level again. In play the title has no
// use for either (every button test in its code was read, lab tools/maskcalls.py), only in
// menus, in the scares that ask for a button and in button codes; so it still gets them.
std::atomic<int> tilt_pad{0};                   // 1 down, 2 up, 3 both
constexpr float kTilt = 0.7f;                   // radians a second, 40 degrees
struct Head { float* bones = nullptr; float was[5][12]; } head;   // rows of 4, whatever the form
bool Spread(const float* bones) { const float* m = bones + 14 * 16; return m[3] == 0 && m[7] == 0 && m[11] == 0 && m[15] == 1; }
void GetBone(const float* bones, bool spread, int b, float (&r)[12]) {
    if (!spread) { memcpy(r, bones + b * 12, sizeof r); return; }
    for (int i = 0; i < 3; ++i) for (int k = 0; k < 4; ++k) r[i * 4 + k] = bones[b * 16 + k * 4 + i];
}
void PutBone(float* bones, bool spread, int b, const float (&r)[12]) {
    if (!spread) { memcpy(bones + b * 12, r, sizeof r); return; }
    for (int i = 0; i < 3; ++i) for (int k = 0; k < 4; ++k) bones[b * 16 + k * 4 + i] = r[i * 4 + k];
}
bool fp_have = false; float fp_yaw = 0, fp_pitch = 0, fp_tilt = 0, fp_eye[3] = {}; LONGLONG fp_last = 0;
uint32_t Hero(float** bones) {
    const uint32_t node = *At<uint32_t>(0x511b40); if (node < 0x600000) return 0;
    const uint32_t o = node - 0x93c;
    if (*At<uint16_t>(o + 4) != 5 || *At<uint16_t>(o + 6) != 4) return 0;   // a character; Cooper
    const uint32_t model = *At<uint32_t>(o + 0x310); if (model < 0x600000) return 0;
    const uint32_t pose = *At<uint32_t>(model + 0x168); if (pose < 0x600000 || pose == 0xffffffff || *At<uint32_t>(pose) != 69) return 0;
    *bones = At<float>(pose + 16); return o;
}
extern "C" { float g_first_near = 0.4f; }   // how far ahead of his eyes; tests change it while the game runs
// For as long as first person is on, also while the game shows its own cameras. F10 and other windows get the pointer back.
bool PointerHidden() { return first.load(std::memory_order_relaxed) && !live::frozen.load(std::memory_order_relaxed) && PresentationHasFocus(); }
bool FirstPerson(uint32_t object) {
    float* bones = nullptr;
    const uint32_t o = live::world.load(std::memory_order_relaxed) && (*At<uint8_t>(object + 0x55) & 1) ? Hero(&bones) : 0;
    if (!o) { fp_have = false; return false; }
    const float* w = At<float>(o + 0x2ac); const bool spread = Spread(bones); float m[12]; GetBone(bones, spread, 14, m); const float p[3] = {0, 19.0f, 0.6f};
    float q[3], e[3];
    for (int i = 0; i < 3; ++i) q[i] = m[i * 4] * p[0] + m[i * 4 + 1] * p[1] + m[i * 4 + 2] * p[2] + m[i * 4 + 3];
    if (!(fabsf(q[0]) < 60 && fabsf(q[1]) < 60 && fabsf(q[2]) < 60)) { fp_have = false; return false; }   // not a pose
    LARGE_INTEGER now, hz; QueryPerformanceCounter(&now); QueryPerformanceFrequency(&hz);
    float dt = fp_have ? std::clamp(float(double(now.QuadPart - fp_last) / hz.QuadPart), 0.0f, 0.1f) : 0.0f; fp_last = now.QuadPart;
    if (live::frozen.load(std::memory_order_relaxed)) dt = 0;
    if (!fp_have) { fp_yaw = atan2f(-w[2], -w[10]); fp_tilt = 0; memcpy(fp_eye, q, 12); fp_have = true; Log("first person: through his eyes, %.0f degrees up", fp_pitch * 57.29578f); }
    const float k = 1 - expf(-dt / 0.07f);   // the head's own swing, softened
    for (int i = 0; i < 3; ++i) fp_eye[i] += (q[i] - fp_eye[i]) * k;
    for (int i = 0; i < 3; ++i) e[i] = w[i * 4] * fp_eye[0] + w[i * 4 + 1] * fp_eye[1] + w[i * 4 + 2] * fp_eye[2] + w[i * 4 + 3];
    fp_yaw -= Curve(turn_pad.load(std::memory_order_relaxed)) * 2.8f * dt;
    const int tilt = tilt_pad.load(std::memory_order_relaxed);
    static int tilted = 0; if (tilted && !tilt) Log("first person: now %.0f degrees up", fp_pitch * 57.29578f); tilted = tilt;
    if (tilt == 3) { fp_tilt = 0; fp_pitch *= expf(-dt / 0.12f); if (fabsf(fp_pitch) < 0.002f) fp_pitch = 0; }
    else { fp_tilt += ((tilt == 2 ? kTilt : tilt == 1 ? -kTilt : 0) - fp_tilt) * (1 - expf(-dt / 0.08f)); fp_pitch += fp_tilt * dt; }   // starts and stops softly
    static bool held = false; const bool mouse = dt > 0 && PresentationHasFocus() && !g_present_hidden;
    RECT r{};
    if (mouse && GetWindowRect(g_present_window.load(), &r)) {   // the pointer is kept in the middle and its way out of there turns the view
        const int cx = (r.left + r.right) / 2, cy = (r.top + r.bottom) / 2; POINT c{};
        if (GetCursorPos(&c)) {
            if (held) { fp_yaw -= (c.x - cx) * 0.0022f; fp_pitch -= (c.y - cy) * 0.0022f; }
            if (!held || c.x != cx || c.y != cy) SetCursorPos(cx, cy);
        }
    }
    held = mouse;
    fp_pitch = std::clamp(fp_pitch, -1.4f, 1.4f); fp_yaw = remainderf(fp_yaw, 6.2831853f);
    // Close to his own eyes, so that his fists come into view (further ahead they were cut
    // open); past his open collar when he looks straight down.
    static const float down = [] { char v[8] = {}; const DWORD n = GetEnvironmentVariableA("GH_FIRST_PITCH", v, sizeof v); return n && n < sizeof v ? float(atof(v)) : 0.0f; }();   // for tests
    if (down) fp_pitch = down;
    const float ahead = g_first_near + (2.2f - g_first_near) * std::clamp((-fp_pitch - 0.8f) / 0.35f, 0.0f, 1.0f);
    e[0] -= sinf(fp_yaw) * ahead; e[1] += 0.6f; e[2] -= cosf(fp_yaw) * ahead;
    clear_all = 1; hide_hud = 0;
    saved.object = object; memcpy(saved.bytes, At<uint8_t>(object + 8), sizeof saved.bytes);
    memcpy(At<float>(object + 8), e, 12); const float turn[3] = {fp_pitch, fp_yaw, 0}; memcpy(At<float>(object + 0x14), turn, 12);
    *At<float>(object + 0x24) = Lens(object, Upright(float(eyes_fov.load(std::memory_order_relaxed)))); *At<uint8_t>(object + 0x55) |= 1;
    // The head shrinks to a point inside the neck, for this drawing only.
    head.bones = bones;
    float none[12] = {}; for (int i = 0; i < 3; ++i) none[i * 4 + 3] = m[i * 4 + 1] * 17.0f + m[i * 4 + 2] * -0.9f + m[i * 4 + 3];
    for (int b = 0; b < 5; ++b) { GetBone(bones, spread, 14 + b, head.was[b]); PutBone(bones, spread, 14 + b, none); }
    return true;
}
// The title's own camera, wider or narrower. Only while someone is being played:
// story scenes, menus and comic pages keep the picture they were made for. Rooms
// with a lens of their own change in proportion.
void Widen(uint32_t object) {
    const int across = game_fov.load(std::memory_order_relaxed);
    if (across == kFovGame || !(*At<uint8_t>(object + 0x55) & 1)) return;
    const uint32_t node = *At<uint32_t>(0x511b40); if (node < 0x600000 || *At<uint16_t>(node - 0x93c + 4) != 5) return;
    const float now = *At<float>(object + 0x24), lens = now == -1 ? Film(object)[2] : now; if (!(lens > 1)) return;
    saved.object = object; memcpy(saved.bytes, At<uint8_t>(object + 8), sizeof saved.bytes);
    *At<float>(object + 0x24) = lens * tanf(Rad(kFovGame) / 2) / tanf(Rad(float(across)) / 2);
}
// Rarely (user log of 2026-12-28), leaving a shot during a room's opening scene left
// the picture black for good: sound and updates went on without a usable camera.
// The cause is unknown, so what the camera looks like then goes to the log.
void Describe(const char* when) {
    const uint32_t* slots = At<uint32_t>(kActive); const uint32_t o = slots[0]; const float* c = At<float>(0x507018);
    Log("camera (%s): slots %x %x %x %x, state %x %x %x %x, frozen %d, drawn at %.2f %.2f %.2f turn %.3f %.3f %.3f %.3f near %.2f far %.2f fov %.2f", when, slots[0], slots[1], slots[2], slots[3],
        *At<uint32_t>(0x50ea9c), *At<uint32_t>(0x4dea50), *At<uint32_t>(0x512af0), *At<uint32_t>(0x54632c), int(live::frozen.load()), c[0], c[1], c[2], c[3], c[4], c[5], c[6], c[11], c[12], c[14]);
    if (o >= 0x10000) { const float* f = At<float>(o); Log("camera object %x: flags %x, at %.2f %.2f %.2f turn %.3f %.3f %.3f %.3f lens %.2f near %.2f far %.2f", o, *At<uint32_t>(o + 0x54), f[2], f[3], f[4], f[5], f[6], f[7], f[8], f[9], f[10], f[11]); }
}
void Watch() {   // after the world has been drawn and the title's own values are back
    static int blind = 0; if (!live::touched.load(std::memory_order_relaxed)) return;
    const uint32_t o = *At<uint32_t>(kActive); bool good = o >= 0x10000;
    for (int i = 2; good && i < 9; ++i) good = isfinite(At<float>(o)[i]) && fabsf(At<float>(o)[i]) < 1e6f;
    for (int i = 0; good && i < 7; ++i) good = isfinite(At<float>(0x507018)[i]) && fabsf(At<float>(0x507018)[i]) < 1e6f;
    blind = good || !live::world.load(std::memory_order_relaxed) ? 0 : blind + 1;
    if (blind == 60) Describe("LOST, picture probably black");
}
uint32_t drawn = 0;   // the camera object of the frame before
extern "C" void __cdecl PhotoBegin() {   // the title is about to draw the world
    const uint32_t before = drawn; drawn = *At<uint32_t>(kActive);
    if (!active.load(std::memory_order_acquire)) {
        have = false; hide_hud = clear_all = 0;
        const uint32_t o = *At<uint32_t>(kActive);
        if (!first.load(std::memory_order_relaxed)) fp_pitch = 0;   // kept from room to room, level when switched on
        const bool now_eyes = first.load(std::memory_order_relaxed) && o && FirstPerson(o);
        if (!now_eyes) {
            fp_have = false; if (o) Widen(o);
            // Talks, doors and the room's own cameras: the pointer waits in the middle, or it would wander out of the window unseen.
            RECT r{};
            if (first.load(std::memory_order_relaxed) && live::world.load(std::memory_order_relaxed) && PointerHidden() && !g_present_hidden && GetWindowRect(g_present_window.load(), &r)) SetCursorPos((r.left + r.right) / 2, (r.top + r.bottom) / 2);
        }
        eyes.store(now_eyes, std::memory_order_relaxed); return;
    }
    eyes.store(false, std::memory_order_relaxed);
    const uint32_t object = *At<uint32_t>(kActive);
    if (!object) return;
    LARGE_INTEGER now, hz; QueryPerformanceCounter(&now); QueryPerformanceFrequency(&hz);
    const float dt = have ? std::clamp(float(double(now.QuadPart - last) / hz.QuadPart), 0.0f, 0.1f) : 0.0f; last = now.QuadPart;
    if (reset.exchange(false)) have = false;
    if (!have && before != object) { clear_all = 1; hide_hud = 0; return; }   // not drawn yet: the finished camera is still another one's
    if (!have) { Take(object); Describe("photo mode begins"); }
    if (!rolling.load(std::memory_order_relaxed)) Fly(dt);
    clear_all = 1;   // the title relies on walls everywhere; a camera outside them would see old frames
    hide_hud = !show_hud.load(std::memory_order_relaxed);
    saved.object = object; memcpy(saved.bytes, At<uint8_t>(object + 8), sizeof saved.bytes);
    memcpy(At<float>(object + 8), view.at, 12); memcpy(At<float>(object + 0x14), view.turn, 12);
    *At<float>(object + 0x24) = Lens(object, view.fov); *At<uint8_t>(object + 0x55) |= 1;   // 1: angles, not a quaternion
}
extern "C" void __cdecl PhotoEnd() {
    if (head.bones) { const bool spread = Spread(head.bones); for (int b = 0; b < 5; ++b) PutBone(head.bones, spread, 14 + b, head.was[b]); head.bones = nullptr; }
    if (saved.object) { memcpy(At<uint8_t>(saved.object + 8), saved.bytes, sizeof saved.bytes); saved.object = 0; }
    static bool was = false; const bool is = active.load(std::memory_order_relaxed); if (was && !is) Describe("photo mode over"); was = is;
    Watch();
}
__declspec(naked) void DrawThunk() {
    __asm { pushad
            call PhotoBegin
            popad
            push 0x33a20
            ret }
}
__declspec(naked) void DoneThunk() {
    __asm { pushad
            call PhotoEnd
            popad
            push 0x154a40
            ret }
}
__declspec(naked) void HudThunk() {
    __asm { cmp hide_hud, 0
            jne skip
            push 0x132290
        skip:
            ret }
}
__declspec(naked) void TextThunk() {
    __asm { cmp hide_hud, 0
            jne skip
            push 0x5f330
        skip:
            ret }
}
__declspec(naked) void ClearThunk() {   // void Clear(what): 3 depth and stencil, 0xF3 with colour
    __asm { cmp clear_all, 0
            je as_is
            mov dword ptr [esp+4], 0xf3
        as_is:
            push 0x154a20
            ret }
}
extern "C" void __cdecl PhotoUpdate() { stand_still = live::frozen.load(std::memory_order_relaxed) && live::world.load(std::memory_order_relaxed); }
__declspec(naked) void UpdateThunk() {
    __asm { pushad
            call PhotoUpdate
            popad
            cmp stand_still, 0
            jne skip
            push 0x11e4c0
        skip:
            ret }
}
__declspec(naked) void UpdateMoreThunk() {
    __asm { cmp stand_still, 0
            jne skip
            push 0x11e640
        skip:
            ret }
}
struct Site { uint32_t at; uint8_t op; uint32_t target; void (*thunk)(); };
const Site sites[] = {{0x33b05, 0xE8, 0x33a20, DrawThunk}, {0x33b14, 0xE8, 0x154a40, DoneThunk}, {0x33ac1, 0xE8, 0x154a20, ClearThunk},
    {0x33c47, 0xE8, 0x11e4c0, UpdateThunk}, {0x33c51, 0xE8, 0x11e640, UpdateMoreThunk},
    {0x11c390, 0xE8, 0x132290, HudThunk}, {0x11c3c0, 0xE8, 0x5f330, TextThunk}, {0x11c3bb, 0xE9, 0x5f330, TextThunk}};
void Patch(uint32_t base, uint32_t size) {
    if (sites[0].at < base || uint64_t(0x11c3c5) > uint64_t(base) + size) return;
    char v[4] = {}; if (GetEnvironmentVariableA("GH_PHOTO_MODE", v, sizeof v) == 1 && v[0] == '0') { Log("photo mode: off"); return; }
    for (const Site& s : sites) {
        auto* code = At<uint8_t>(s.at); int32_t rel; memcpy(&rel, code + 1, 4);
        if (code[0] != s.op || s.at + 5 + rel != s.target) Stop(301, "photo mode: call %08x differs from original", s.at);
        rel = int32_t(reinterpret_cast<uintptr_t>(s.thunk) - (reinterpret_cast<uintptr_t>(code) + 5)); memcpy(code + 1, &rel, 4);
        if (!FlushInstructionCache(GetCurrentProcess(), code, 5)) Stop(301, "photo mode: patch cache flush failed");
    }
    ready = true;
}
}
