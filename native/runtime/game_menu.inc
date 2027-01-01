// Copyright (C) 2026 skeezixmccat-coder. SPDX-License-Identifier: GPL-2.0-only
// ---- In-game menu (F10, or both sticks pressed in) ----
// Runs on the window's thread. It never touches the renderer: it writes
// live_settings.hpp and draws itself into a picture that the presenter lays
// over the finished frame. While it is open the game gets no input, and its
// clock stands still unless the player lets it run.
//
// On/off pictures: the clock is stopped, the setting is switched off, a few
// frames pass so that eased effects settle, the finished picture is saved,
// and the same again with it on. Both show the same moment.
bool PresentationWidescreen(); RECT PresentationRect(int, int);
void ApplyVolume(int percent); void ApplyReverbLevel(int percent); bool HeadphoneMode(); void ApplyHeadphones(bool on);   // audio.inc
extern "C" unsigned Nv2aGlRenderScale();
extern std::atomic<uint64_t> g_presented_frames;
extern "C" unsigned Nv2aGlRenderScale();
namespace menu {
enum Kind { Level, Switch, Filter, Volume, Reverb, Ears, DeadZone, GameFov, FirstFov, Fps, Clock, All, Photo, First, Picture, PictureMenu, Pictures, Save };
struct Row { Kind kind; int id; const wchar_t* name; const wchar_t* file; const wchar_t* setting; const wchar_t* help; };
const Row rows[] = {
    {Level, live::Ao, L"Ambient occlusion", L"ambient-occlusion", L"AmbientOcclusion", L"Soft shading in corners and where things touch. 100% is a little too much on purpose."},
    {Switch, live::AoWide, L"   Broad layer", L"broad-ambient-occlusion", L"BroadOcclusion", L"The wide, gentle part of ambient occlusion, across corners and under furniture."},
    {Level, live::Bounce, L"Bounced colour", L"bounced-colour", L"BouncedColour", L"Lit surfaces pass light and colour to things nearby. 100% is a little too much on purpose."},
    {Level, live::RayBounce, L"Ray-traced bounce", L"ray-traced-bounce", L"RayBounce", L"Light traced between surfaces, also from beyond the screen. The heaviest setting: having it on at all is what costs performance. 5% costs the same as 100%."},
    {Switch, live::RayShadows, L"Ray-traced shadows", L"ray-traced-shadows", L"RayShadows", L"Objects in the room shade each other, as from a light high above. The soft shadows of characters stay as they are."},
    {Level, live::Soft, L"Soft shadows", L"soft-shadows", L"SoftShadows", L"Character shadows stay sharp at the feet and grow softer with distance."},
    {Level, live::Bloom, L"Bloom", L"bloom", L"Bloom", L"Bright things glow. Menus and comic pages are left alone."},
    {Level, live::Contrast, L"Contrast", L"contrast", L"Contrast", L"Deeper darks and brighter lights, without losing either."},
    {Level, live::Sharpen, L"Sharpening", L"sharpening", L"Sharpening", L"Brings out fine detail."},
    {Switch, live::Smaa, L"SMAA edge smoothing", L"smaa", L"AntiAliasing", L"Smooths jagged edges at the game's resolution."},
    {Switch, live::Fxaa, L"FXAA edge smoothing", L"fxaa", L"Fxaa", L"Smooths the final picture. Skipped by itself at high resolutions, where it would break up thin lines."},
    {Switch, live::Fine, L"Fine image", L"fine-image", L"FineImage", L"Shrinks the picture more accurately and keeps smooth gradients smooth."},
    {Filter, live::Aniso, L"Texture filtering", L"texture-filtering", L"Anisotropy", L"Keeps floors and walls sharp when seen at a slant."},
    {Switch, live::HdTextures, L"HD textures", L"hd-textures", L"ReplaceTextures", L"Uses the pictures in textures\\replace. Switching takes a moment."},
    {Volume, -1, L"Volume", nullptr, L"Volume", L"Loudness of the whole game."},
    {Reverb, -1, L"   Room echo", nullptr, L"RoomEcho", L"How much sounds echo in the room. 100% is the game's own amount; it differs from room to room."},
    {Ears, -1, L"   3D headphones", nullptr, nullptr, nullptr},   // help: EarsHelp
    {DeadZone, -1, L"Stick dead zone", nullptr, L"StickDeadZone", nullptr},   // help: StickHelp
    {GameFov, -1, L"Field of view", nullptr, L"GameFov", L"How much you see from left to right while you play. 86\x00B0 is the original. Story scenes and comic pages keep their own."},
    {FirstFov, -1, L"   In first person", nullptr, L"FirstPersonFov", L"The same for first person (F3). The free camera has its own: + and - or the D-pad in photo mode, up to 150\x00B0."},
    {Fps, -1, L"FPS counter", nullptr, L"PerfOverlay", L"The same as F8."},
    {Clock, -1, L"Game", nullptr, nullptr, L"Paused holds the scene still while you compare. Running lets it move; the game ignores your buttons while this menu is open."},
    {All, live::Count, L"All effects", L"all-effects", nullptr, L"Off shows the picture without anything from this list, at the same resolution. Your values are kept."},
    {Photo, -1, L"Photo mode", nullptr, nullptr, L"Fly the camera through the paused scene and take pictures at the full resolution. F2 starts and ends it. This menu still works there."},
    {First, -1, L"First person", nullptr, nullptr, L"For fun: play from Cooper's eyes. Triggers or mouse turn, X and Y look down and up (both: level), right stick or a click hits. F3 does the same. Story scenes keep their own camera."},
    {Picture, -1, L"Save one picture", nullptr, nullptr, L"This exact moment, without the menu, at the full resolution. While you play, with the menu closed, F9 saves one as well."},
    {PictureMenu, -1, L"   With this menu in it", nullptr, nullptr, L"One picture just as you see it now, menu included."},
    {Pictures, -1, L"Compare every setting", nullptr, nullptr, L"Saves MANY pictures: this moment with each setting on, and again with it off. For one setting, highlight it and press F9."},
    {Save, -1, L"Keep these settings", nullptr, nullptr, L"Makes these values your settings in the launcher. Otherwise they last until you close the game."},
};
constexpr int kRows = int(_countof(rows));
int start[live::Count] = {}, before[live::Count] = {};   // start-up values; what a switched-off slider goes back to
int volume = 100, echo = 100; bool ears = true;
const wchar_t* EarsHelp() { return HeadphoneMode() ? L"Sounds come from where they are, also from behind and above. Off gives plain stereo to compare, until you close the game. Set Game to Running to hear it."
    : L"Places sounds around you, for headphones only. Choose Speakers: 3D headphones in the launcher, then start the game again."; }
constexpr int kDeadZoneMax = 30;
std::atomic<int> dead_zone{0};         // percent, added to the title's own
std::atomic<unsigned> sticks_now{0};   // furthest each stick was from its centre in the last 5 to 10 seconds: left | right << 8, percent
void ShowSticks(SHORT lx, SHORT ly, SHORT rx, SHORT ry) {
    auto far_out = [](SHORT x, SHORT y) { return unsigned(std::min(100.0, sqrt(double(x) * x + double(y) * y) / 327.67 + 0.5)); };
    // Drift comes in jumps, too short to read off: keep the largest of them for a while.
    static unsigned now[2] = {}, earlier[2] = {}; static ULONGLONG turned = 0;
    const ULONGLONG t = GetTickCount64(); const unsigned at_[2] = {far_out(lx, ly), far_out(rx, ry)};
    if (t - turned > 5000) { turned = t; for (int i : {0, 1}) { earlier[i] = now[i]; now[i] = 0; } }
    for (int i : {0, 1}) now[i] = std::max(now[i], at_[i]);
    sticks_now.store(std::max(now[0], earlier[0]) | std::max(now[1], earlier[1]) << 8, std::memory_order_relaxed);
}
std::wstring StickHelp() {
    const unsigned s = sticks_now.load(std::memory_order_relaxed); const int zone = dead_zone.load(); wchar_t t[300];
    swprintf(t, 300, L"For drifting sticks. Let go of both and wait 10 seconds. Furthest off centre: left %u%%, right %u%%. The game reacts from %d%%; raise this until that is well above both.",
        s & 255, s >> 8, zone + (100 - zone) * 30 / 100);
    return t;
}
std::atomic<bool> open{false};
bool run_clock = false, dirty = true;
int at = 0;
std::wstring note; ULONGLONG note_until = 0;
std::atomic<bool> swallow{false};      // the game gets a pad at rest
HWND window = nullptr;

int EnvNumber(const char* name, int fallback) {
    char v[16] = {}; const DWORD n = GetEnvironmentVariableA(name, v, sizeof v);
    return n && n < sizeof v ? atoi(v) : fallback;
}
bool NoRays(int id) { return (id == live::RayBounce || id == live::RayShadows) && !live::rays_ready.load(); }
int Value(int id) { return live::Chosen(id, start[id]); }
void Put(int id, int v) { live::chosen[id].store(v + 1, std::memory_order_relaxed); }
void Init() {
    using namespace live;
    start[Ao] = EnvNumber("GH_AO", 0); start[AoWide] = EnvNumber("GH_AO_WIDE", 110) > 0; start[Bounce] = EnvNumber("GH_BOUNCE", 0);
    start[Soft] = EnvNumber("GH_SOFT_SHADOWS", 0); start[Bloom] = EnvNumber("GH_BLOOM", 0); start[Contrast] = EnvNumber("GH_CONTRAST", 0);
    start[Sharpen] = EnvNumber("GH_SHARPEN", 0); start[Smaa] = EnvNumber("GH_SMAA", 0); start[Fxaa] = EnvNumber("GH_FXAA", 0);
    start[Fine] = EnvNumber("GH_FINE_IMAGE", 0); start[Aniso] = std::max(1, EnvNumber("GH_ANISOTROPY", 1));
    start[HdTextures] = GetEnvironmentVariableW(L"GH_TEXTURE_REPLACE", nullptr, 0) && EnvNumber("GH_HD_TEXTURES", 1);
    start[RayBounce] = std::clamp(EnvNumber("GH_RT_BOUNCE", 0), 0, 100); start[RayShadows] = EnvNumber("GH_RT_SHADOWS", 0) > 0;
    volume = std::clamp(EnvNumber("GH_VOLUME", 100), 0, 100); echo = std::clamp(EnvNumber("GH_REVERB", 100), 0, 100);
    dead_zone.store(std::clamp(EnvNumber("GH_STICK_DEAD_ZONE", 0), 0, kDeadZoneMax));
    photo::game_fov.store(std::clamp(EnvNumber("GH_FOV", photo::kFovGame), photo::kFovGameLeast, photo::kFovGameMost));
    photo::eyes_fov.store(std::clamp(EnvNumber("GH_FIRST_FOV", photo::kFovFirst), photo::kFovFirstLeast, photo::kFovFirstMost));
}
std::wstring Folder() {
    wchar_t v[MAX_PATH] = {}; const DWORD n = GetEnvironmentVariableW(L"GH_SCREENSHOTS", v, MAX_PATH);
    return n && n < MAX_PATH ? std::wstring(v) : std::wstring(L"screenshots");
}
void Say(const wchar_t* text, unsigned ms = 4000) { note = text; note_until = GetTickCount64() + ms; dirty = true; }
void SetClock() { live::frozen.store((photo::active.load() && !photo::rolling.load()) || (open && !run_clock), std::memory_order_relaxed); }

// ---- Pictures ----
struct Job { int id; bool on; std::wstring path; };   // id -1: just the picture as it is
std::vector<Job> jobs; size_t job = 0; int phase = 0; ULONGLONG since = 0; uint64_t since_frame = 0; unsigned saved = 0;
bool was_original = false, shot_with_menu = false;
bool photo_hud = false;
bool Taking() { return !jobs.empty(); }
bool CanTake() {
    if (Nv2aGlRenderScale() > 1) return true;
    Say(L"Pictures need a resolution of 2x or more."); return false;
}
std::wstring Stamp() {
    SYSTEMTIME t; GetLocalTime(&t); wchar_t s[40]; swprintf(s, 40, L"%04u%02u%02u-%02u%02u%02u", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond); return s;
}
void Begin() {
    CreateDirectoryW(Folder().c_str(), nullptr);
    live::touched.store(true); live::shot_big.store(jobs[0].id < 0 && !shot_with_menu && (open || photo::active.load())); live::shot_menu.store(shot_with_menu); job = 0; phase = 0; saved = 0; was_original = live::original.load();
    if (jobs[0].id >= 0) live::original.store(false);
}
bool CanCompare(int row) {
    const Row& r = rows[row];
    if (!r.file || (r.id == live::AoWide && !Value(live::Ao)) || (r.id == live::Fxaa && live::fxaa_idle.load())) return false;
    return r.kind == All || Value(r.id) != live::Plain(r.id);
}
void AddPair(int row, const std::wstring& stamp) {
    const std::wstring base = Folder() + L"\\" + stamp + L"-" + rows[row].file;
    jobs.push_back({rows[row].id, false, base + L"-off.png"}); jobs.push_back({rows[row].id, true, base + L"-on.png"});
}
void TakeOne(bool with_menu = false);
void TakePair(int row) {
    if (rows[row].kind == Picture || rows[row].kind == PictureMenu) { TakeOne(rows[row].kind == PictureMenu); return; }
    if (Taking() || !CanTake()) return;
    if (!rows[row].file) { Say(L"This row has no picture to compare."); return; }
    if (rows[row].id == live::Fxaa && Value(live::Fxaa) && live::fxaa_idle.load()) { Say(L"FXAA is resting: this resolution is already smooth."); return; }
    if (!CanCompare(row)) { Say(L"Switch it on first, so there is something to compare."); return; }
    shot_with_menu = false; AddPair(row, Stamp()); Begin(); Say(L"Saving two pictures...", 60000);
}
void TakeAllPairs() {
    if (Taking() || !CanTake()) return;
    const std::wstring stamp = Stamp(); shot_with_menu = false;
    for (int i = 0; i < kRows; ++i) if (CanCompare(i)) AddPair(i, stamp);
    Begin(); wchar_t s[80]; swprintf(s, 80, L"Saving %zu pictures...", jobs.size()); Say(s, 120000);
}
void TakeOne(bool with_menu) { if (Taking() || !CanTake()) return; shot_with_menu = with_menu; jobs.push_back({-1, true, Folder() + L"\\" + Stamp() + L".png"}); Begin(); }
void Work() {   // about 30 times a second
    if (!Taking()) return;
    const ULONGLONG now = GetTickCount64(); const uint64_t frame = g_presented_frames.load();
    const Job& j = jobs[job];
    if (phase == 0) {
        if (j.id >= 0) { live::frozen.store(true); live::without.store(j.on ? -1 : j.id); }
        since = now; since_frame = frame; phase = 1; return;
    }
    if (phase == 1) {
        // Effects ease in over a quarter second; HD textures arrive over a few.
        const bool textures = j.id == live::HdTextures || j.id == live::Count || (job && jobs[job - 1].id == live::HdTextures);
        if (j.id >= 0 && (now - since < (textures ? 4000u : 700u) || frame - since_frame < 40)) {
            if (now - since < 20000) return;
            live::shot.store(live::ShotFailed);
        } else {
            wcsncpy_s(live::shot_path, j.path.c_str(), _TRUNCATE); live::shot.store(live::ShotWanted, std::memory_order_release);
        }
        since = now; phase = 2; return;
    }
    const int state = live::shot.load(std::memory_order_acquire);
    if (state != live::ShotSaved && state != live::ShotFailed && now - since < 15000) return;
    if (state == live::ShotSaved) ++saved;
    live::shot.store(live::ShotIdle); phase = 0;
    if (++job < jobs.size() && state == live::ShotSaved) return;
    live::without.store(-1); if (jobs[0].id >= 0) live::original.store(was_original);
    const size_t wanted = jobs.size(); jobs.clear(); SetClock();
    Log("menu: %u of %zu pictures saved", saved, wanted);
    if (saved == wanted) { wchar_t s[80]; swprintf(s, 80, saved == 1 ? L"Picture saved in the screenshots folder." : L"%u pictures saved in the screenshots folder.", saved); Say(s); }
    else Say(L"The pictures could not be saved.");
    if (!open && !g_present_hidden) MessageBeep(saved == wanted ? MB_OK : MB_ICONWARNING);
}

void StopPictures() {   // the menu was closed half way through
    live::without.store(-1); live::shot.store(live::ShotIdle); if (jobs[0].id >= 0) live::original.store(was_original);
    Log("menu: pictures stopped after %u", saved); jobs.clear();
}

// ---- Keeping the settings ----
void Keep() {
    wchar_t path[MAX_PATH] = {}; const DWORD n = GetEnvironmentVariableW(L"GH_MENU_SETTINGS", path, MAX_PATH);
    if (!n || n >= MAX_PATH) { Say(L"Start the game from the launcher to keep settings."); return; }
    FILE* f = nullptr; const std::wstring temp = std::wstring(path) + L".new";
    if (_wfopen_s(&f, temp.c_str(), L"wb") || !f) { Say(L"The settings could not be written."); return; }
    for (const Row& r : rows) {
        if (!r.setting) continue;
        const int v = r.kind == Volume ? volume : r.kind == Reverb ? echo : r.kind == DeadZone ? dead_zone.load() : r.kind == GameFov ? photo::game_fov.load() : r.kind == FirstFov ? photo::eyes_fov.load() : r.kind == Fps ? int(g_overlay_on.load()) : Value(r.id);
        fprintf(f, "%ls=%d\n", r.setting, v);
    }
    const bool ok = !ferror(f); fclose(f);
    if (ok && MoveFileExW(temp.c_str(), path, MOVEFILE_REPLACE_EXISTING)) { Log("menu: settings kept"); Say(L"Kept. The launcher takes them over when the game closes."); }
    else Say(L"The settings could not be written.");
}

// ---- Drawing ----
std::wstring Shown(const Row& r) {
    wchar_t s[32];
    switch (r.kind) {
    case Level: if (!Value(r.id)) return L"Off"; swprintf(s, 32, L"%d%%", Value(r.id)); return s;
    case Switch: return Value(r.id) ? L"On" : L"Off";
    case Filter: if (Value(r.id) < 2) return L"Original"; swprintf(s, 32, L"%dx", Value(r.id)); return s;
    case Volume: swprintf(s, 32, L"%d%%", volume); return s;
    case Reverb: swprintf(s, 32, L"%d%%", echo); return s;
    case Ears: return !HeadphoneMode() ? L"Launcher" : ears ? L"On" : L"Off";
    case DeadZone: if (!dead_zone.load()) return L"Off"; swprintf(s, 32, L"%d%%", dead_zone.load()); return s;
    case GameFov: case FirstFov: swprintf(s, 32, L"%d\x00B0", (r.kind == GameFov ? photo::game_fov : photo::eyes_fov).load()); return s;
    case Fps: return g_overlay_on.load() ? L"On" : L"Off";
    case Clock: return run_clock ? L"Running" : L"Paused";
    case All: return live::original.load() ? L"Off" : L"On";
    case Photo: return photo::active.load() ? L"On" : L"Off";
    case First: return photo::first.load() ? L"On" : L"Off";
    default: return L"";
    }
}
// Photo mode's own small panel, bottom left. It is never in a picture.
bool photo_help = true;
void DrawPhoto(int pw, int ph) {
    const bool says = !note.empty();
    if (photo::rolling.load() || (!photo_help && !says) || ph < 200) return;   // nothing over a shot that is being filmed
    const double u = ph / 1080.0; auto px = [&](double v) { return int(v * u + 0.5); };
    const int pad = px(22), line = std::max(12, px(30)), rows_ = photo_help ? 12 : 0, w = std::min(pw, px(photo_help ? 760 : 560)), h = std::min(ph, pad * 2 + line * (photo_help ? rows_ + 1 : 1) + (photo_help ? px(12) : 0));
    BITMAPINFO info{}; info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER); info.bmiHeader.biWidth = w; info.bmiHeader.biHeight = -h; info.bmiHeader.biPlanes = 1; info.bmiHeader.biBitCount = 32;
    void* bits = nullptr; HDC dc = CreateCompatibleDC(nullptr); HBITMAP bmp = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (dc && bmp && bits) {
        HGDIOBJ old = SelectObject(dc, bmp); HFONT f = CreateFontW(-std::max(8, px(21)), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, ANTIALIASED_QUALITY, 0, L"Segoe UI"); HGDIOBJ old_font = SelectObject(dc, f);
        RECT all{0, 0, w, h}; SetDCBrushColor(dc, RGB(0x18, 0x0E, 0x24)); FillRect(dc, &all, HBRUSH(GetStockObject(DC_BRUSH))); SetBkMode(dc, TRANSPARENT);
        auto put = [&](const wchar_t* s, int x, int y, COLORREF c) { RECT r{x, y, w - pad, y + line}; SetTextColor(dc, c); DrawTextW(dc, s, -1, &r, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX); };
        const COLORREF green = RGB(0x96, 0xEB, 0x64), white = RGB(0xE1, 0xF5, 0xD7), lavender = RGB(0xB9, 0xA5, 0xDC);
        int y = pad;
        if (photo_help) {
            wchar_t fov[48], sp[48], hud[48]; swprintf(fov, 48, L"Field of view (%d\x00B0)", photo::shown_fov.load()); swprintf(sp, 48, L"Speed (%d of 6)", photo::speed.load()); swprintf(hud, 48, L"Hearts and text (%s)", photo_hud ? L"shown" : L"hidden");
            const wchar_t* t[12][3] = {{L"Photo mode", L"Controller", L"Keyboard and mouse"}, {L"Move", L"Left stick", L"W A S D"}, {L"Look", L"Right stick", L"Arrows or mouse drag"},
                {L"Down / up", L"Triggers", L"Z / C"}, {L"Tilt", L"Bumpers", L"Q / E"}, {fov, L"D-pad up / down", L"+ / -"}, {sp, L"D-pad left / right", L"1 to 6"},
                {hud, L"X", L"H"}, {L"Start over / this list", L"Back / Y", L"R / Tab"}, {L"Take picture / leave", L"A / B", L"F9 / F2"},
                {L"Play on, camera stays", L"Start", L"P"}, {L"    and back to this", L"Both sticks in", L"P or F2"}};
            for (int i = 0; i < 12; ++i, y += line) { const int c1 = px(292), c2 = px(490); put(t[i][0], pad, y, i ? white : green); put(t[i][1], c1, y, lavender); put(t[i][2], c2, y, lavender); }
            y += px(12);
        }
        put(says ? note.c_str() : L"Pictures are saved in the screenshots folder, without this list.", pad, y, says ? green : lavender);
        GdiFlush();
        live::Panel& p = live::panel; p.w = w; p.h = h; p.x = px(28); p.y = ph - h - px(28); p.shown = true;
        p.pixels.assign(static_cast<uint32_t*>(bits), static_cast<uint32_t*>(bits) + size_t(w) * h);
        const unsigned a = 190; const uint32_t through = (a << 24) | ((0x18 * a / 255) << 16) | ((0x0E * a / 255) << 8) | (0x24 * a / 255);
        for (uint32_t& q : p.pixels) q = (q & 0xFFFFFF) == 0x180E24 ? through : q | 0xFF000000u;
        SelectObject(dc, old_font); SelectObject(dc, old); DeleteObject(f);
    }
    if (bmp) DeleteObject(bmp); if (dc) DeleteDC(dc);
}
void Draw() {
    dirty = false;
    RECT client{}; GetClientRect(window, &client);
    const RECT pic = PresentationRect(client.right, client.bottom);
    const int ph = pic.bottom - pic.top, pw = pic.right - pic.left;
    AcquireSRWLockExclusive(&live::panel_lock);
    live::panel.shown = open && ph >= 200;
    if (!open && photo::active.load()) DrawPhoto(pw, ph);
    else if (live::panel.shown) {
        const double u = ph / 1080.0; auto px = [&](double v) { return int(v * u + 0.5); };
        const int line = std::max(12, std::min(px(34), (ph - px(270)) / kRows)), pad = px(26), w = std::min(pw, px(590));
        const int head = px(78), foot = px(192), h = std::min(ph, head + kRows * line + foot);
        const COLORREF bg = RGB(0x18, 0x0E, 0x24), green = RGB(0x96, 0xEB, 0x64), lavender = RGB(0xB9, 0xA5, 0xDC), dim = RGB(0x7A, 0x6C, 0x94), border = RGB(0x7A, 0x5A, 0xAA), bar = RGB(0x3A, 0x28, 0x54);
        BITMAPINFO info{}; info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER); info.bmiHeader.biWidth = w; info.bmiHeader.biHeight = -h;
        info.bmiHeader.biPlanes = 1; info.bmiHeader.biBitCount = 32;
        void* bits = nullptr; HDC dc = CreateCompatibleDC(nullptr); HBITMAP bmp = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
        if (dc && bmp && bits) {
            HGDIOBJ old = SelectObject(dc, bmp);
            auto fill = [&](int x, int y, int fw, int fh, COLORREF c) { RECT r{x, y, x + fw, y + fh}; SetDCBrushColor(dc, c); FillRect(dc, &r, HBRUSH(GetStockObject(DC_BRUSH))); };
            auto font = [&](double size, int weight) { return CreateFontW(-std::max(8, px(size)), 0, 0, 0, weight, 0, 0, 0, DEFAULT_CHARSET, 0, 0, ANTIALIASED_QUALITY, 0, L"Segoe UI"); };
            HFONT text = font(23, FW_NORMAL), strong = font(23, FW_SEMIBOLD), title = font(36, FW_BOLD), small_font = font(19, FW_NORMAL);
            SetBkMode(dc, TRANSPARENT);
            auto put = [&](HFONT f, const std::wstring& s, RECT r, COLORREF c, UINT how) { SelectObject(dc, f); SetTextColor(dc, c); DrawTextW(dc, s.c_str(), int(s.size()), &r, how | DT_NOPREFIX); };
            fill(0, 0, w, h, bg);
            const int edge = std::max(1, px(3));
            fill(0, 0, w, edge, border); fill(0, h - edge, w, edge, border); fill(0, 0, edge, h, border); fill(w - edge, 0, edge, h, border);
            put(title, L"Graphics", {pad, px(14), w - pad, head}, green, DT_LEFT | DT_TOP | DT_SINGLELINE);
            put(small_font, L"F10 or both sticks: close", {pad, px(28), w - pad, head}, lavender, DT_RIGHT | DT_TOP | DT_SINGLELINE);
            const int value_w = px(104), bar_x = px(318), bar_w = w - pad - value_w - bar_x;
            const bool plain = live::original.load();
            for (int i = 0; i < kRows; ++i) {
                const Row& r = rows[i]; const int y = head + i * line; const bool here = i == at;
                if (here) { fill(edge, y, w - 2 * edge, line, RGB(0x36, 0x22, 0x52)); fill(edge, y, px(6), line, green); }
                const bool off = plain && r.id >= 0 && r.id < live::Count;
                const bool small_picture = Nv2aGlRenderScale() < 2 && r.id >= live::Bloom && r.id <= live::Fine;
                const COLORREF c = off || small_picture ? dim : here ? RGB(255, 255, 255) : lavender;
                put(here ? strong : text, r.name, {pad, y, w - pad, y + line}, c, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
                put(here ? strong : text, small_picture ? L"Needs 2x" : Shown(r), {bar_x, y, w - pad, y + line}, off || small_picture ? dim : green, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
                if (r.kind == Level || r.kind == Volume || r.kind == Reverb || r.kind == DeadZone || r.kind == GameFov || r.kind == FirstFov) {
                    const int v = r.kind == Volume ? volume : r.kind == Reverb ? echo : r.kind == DeadZone ? dead_zone.load() * 100 / kDeadZoneMax
                        : r.kind == GameFov ? (photo::game_fov.load() - photo::kFovGameLeast) * 100 / (photo::kFovGameMost - photo::kFovGameLeast)
                        : r.kind == FirstFov ? (photo::eyes_fov.load() - photo::kFovFirstLeast) * 100 / (photo::kFovFirstMost - photo::kFovFirstLeast) : Value(r.id), th = std::max(2, px(8)), by = y + (line - th) / 2;
                    fill(bar_x, by, bar_w, th, bar); fill(bar_x, by, bar_w * v / 100, th, off || small_picture ? dim : green);
                }
            }
            const int fy = head + kRows * line + px(8);
            fill(pad, fy, w - 2 * pad, std::max(1, px(1)), border);
            const bool says = !note.empty();
            put(small_font, says ? note : rows[at].kind == DeadZone ? StickHelp() : rows[at].kind == Ears ? std::wstring(EarsHelp()) : std::wstring(rows[at].help), {pad, fy + px(8), w - pad, fy + px(84)}, says ? green : RGB(0xE1, 0xF5, 0xD7), DT_LEFT | DT_WORDBREAK);
            put(small_font, L"Arrows: choose and change      Space: on / off\nF9: one picture with the highlighted setting on, one with it off\nController: D-pad, A on / off, X same as F9, B closes", {pad, fy + px(84), w - pad, h - edge}, dim, DT_LEFT | DT_WORDBREAK);
            GdiFlush();
            live::Panel& p = live::panel; p.w = w; p.h = h; p.x = pw - w - px(28); p.y = (ph - h) / 2; if (p.x < 0) p.x = 0;
            p.pixels.assign(static_cast<uint32_t*>(bits), static_cast<uint32_t*>(bits) + size_t(w) * h);
            const uint32_t back = 0x180E24; const unsigned a = 218;   // the empty background lets a little of the picture through
            const uint32_t through = (a << 24) | ((0x18 * a / 255) << 16) | ((0x0E * a / 255) << 8) | (0x24 * a / 255);
            for (uint32_t& q : p.pixels) q = (q & 0xFFFFFF) == back ? through : q | 0xFF000000u;
            SelectObject(dc, old);
            for (HFONT f : {text, strong, title, small_font}) DeleteObject(f);
        } else live::panel.shown = false;
        if (bmp) DeleteObject(bmp); if (dc) DeleteDC(dc);
    }
    live::panel_version.store(++live::panel.version, std::memory_order_release);
    ReleaseSRWLockExclusive(&live::panel_lock);
    if (direct::Active()) direct::Repaint(); else InvalidateRect(window, nullptr, FALSE);
}

// ---- Choosing ----
void ToggleFps() {
    const unsigned mode = direct::overlay_mode.fetch_add(1, std::memory_order_acq_rel) + 1;
    g_overlay_on.store((mode & 1) != 0);
    Log("FPS panel: %s at QPC %lld", (mode & 1) ? "on" : "off", (long long)pace::Qpc());
    if (direct::Active()) direct::Repaint(); else InvalidateRect(window, nullptr, FALSE);
    dirty = true;
}
void Open(bool yes) {
    if (open == yes) return;
    open = yes; note.clear(); live::touched.store(true);
    if (yes) swallow.store(true);
    if (!yes && Taking() && jobs[0].id >= 0) StopPictures();
    SetClock();
    Log("menu: %s", yes ? "open" : "closed"); dirty = true;
}
ULONGLONG photo_soon = 0;
int photo_next = 0;   // pressed while a picture was being saved: 8 leave, 9 play on, 10 stop again
// The title is between rooms: 1 leaving, 2 loading, 3 the page of the book still
// opens onto the new room (1.7 s). Stopping the clock then would cut its change of
// scene in half, so a shot waits for the end of it, and one that rolls ends with it.
bool ChangingRooms() { return photo::ready && *At<volatile uint32_t>(0x54632c) != 0; }
void EnterPhoto(bool yes) {
    if (photo::active.load() == yes) return;
    if (yes) {
        if (Taking()) return;
        // Whether a frame shows a room is only looked into once something needs it.
        if (!live::touched.exchange(true)) { photo_soon = GetTickCount64() + 200; return; }
        if (ChangingRooms()) { photo_soon = GetTickCount64() + 50; return; }
        const wchar_t* no = !photo::ready ? L"Photo mode is switched off." : Nv2aGlRenderScale() == 1 ? L"Photo mode needs a render resolution of 2x or more." : !live::world.load() ? L"Photo mode works in rooms, not in menus or comic pages." : nullptr;
        if (no) { if (!open) Open(true); Say(no); return; }   // the menu says why not
        photo_hud = false; photo_help = true; photo::show_hud.store(false); photo::zoom.store(0); photo::reset.store(true); swallow.store(true);
    } else if (Taking()) { photo_next = 8; return; }   // finish the picture first
    photo::rolling.store(false); photo::active.store(yes, std::memory_order_release);
    if (open) Open(false);
    note.clear(); SetClock(); Log("photo mode: %s", yes ? "on" : "off"); dirty = true;
}
void Roll(bool yes) {   // the game plays on under a camera that stays put
    if (!photo::active.load() || photo::rolling.load() == yes) return;
    if (Taking()) { photo_next = yes ? 9 : 10; return; }
    photo::rolling.store(yes); if (!yes) swallow.store(true);
    note.clear(); SetClock(); Log("photo mode: %s", yes ? "the game plays on" : "stopped again"); dirty = true;
}
void PhotoDo(int what) {   // both the controller and the keyboard
    if (Taking() && what != 4 && what != 8 && what != 9) return;
    switch (what) {
    case 0: photo::zoom.fetch_add(1); break; case 1: photo::zoom.fetch_sub(1); break;
    case 2: photo::speed.store(std::max(1, photo::speed.load() - 1)); break; case 3: photo::speed.store(std::min(6, photo::speed.load() + 1)); break;
    case 4: photo_help = !photo_help; break;
    case 5: photo_hud = !photo_hud; photo::show_hud.store(photo_hud); break;
    case 6: photo::reset.store(true); break;
    case 7: TakeOne(); break;
    case 8: EnterPhoto(false); break;
    case 9: Roll(true); break;
    }
    dirty = true;
}
void ToggleFirst() {
    if (!photo::ready) { if (!open) Open(true); Say(L"Switched off together with photo mode."); return; }
    live::touched.store(true); const bool yes = !photo::first.load(); photo::first.store(yes); Log("first person: %s", yes ? "on" : "off"); dirty = true;
}
void Move(int by) { at = (at + by + kRows) % kRows; note.clear(); dirty = true; }
void Change(int by) {
    const Row& r = rows[at];
    if (Taking()) return;
    if (NoRays(r.id)) { Say(L"This graphics card or its driver cannot do this."); return; }
    note.clear(); dirty = true;
    if (r.id >= 0 && r.id < live::Count) live::original.store(false);   // so the change can be seen
    switch (r.kind) {
    case Level: Put(r.id, std::clamp(Value(r.id) + by * 5, 0, 100)); break;
    case Switch: Put(r.id, by > 0); break;
    case Filter: Put(r.id, std::clamp(by > 0 ? Value(r.id) * 2 : Value(r.id) / 2, 1, 16)); break;
    case Volume: volume = std::clamp(volume + by * 5, 0, 100); ApplyVolume(volume); break;
    case Reverb: echo = std::clamp(echo + by * 5, 0, 100); ApplyReverbLevel(echo); break;
    case Ears: if (HeadphoneMode()) ApplyHeadphones(ears = by > 0); break;
    case DeadZone: dead_zone.store(std::clamp(dead_zone.load() + by, 0, kDeadZoneMax)); break;
    case GameFov: photo::game_fov.store(std::clamp(photo::game_fov.load() + by * 2, photo::kFovGameLeast, photo::kFovGameMost)); break;
    case FirstFov: photo::eyes_fov.store(std::clamp(photo::eyes_fov.load() + by * 2, photo::kFovFirstLeast, photo::kFovFirstMost)); break;
    case Fps: if (g_overlay_on.load() != (by > 0)) ToggleFps(); break;
    case Clock: run_clock = by > 0; SetClock(); break;
    case All: live::original.store(by < 0); break;
    default: break;
    }
}
void Press() {   // off, and back to what it was
    const Row& r = rows[at];
    if (Taking()) return;
    if (NoRays(r.id)) { Say(L"This graphics card or its driver cannot do this."); return; }
    note.clear(); dirty = true;
    switch (r.kind) {
    case Level: case Switch: case Filter: {
        live::original.store(false);
        const int v = Value(r.id), off = live::Plain(r.id);
        if (v != off) { before[r.id] = v; Put(r.id, off); }
        else Put(r.id, before[r.id] ? before[r.id] : r.kind == Level ? 70 : r.kind == Filter ? 16 : 1);
        break; }
    case Volume: { static int last = 100; if (volume) { last = volume; volume = 0; } else volume = last; ApplyVolume(volume); break; }
    case Reverb: { static int last = 100; if (echo) { last = echo; echo = 0; } else echo = last; ApplyReverbLevel(echo); break; }
    case Ears: if (HeadphoneMode()) ApplyHeadphones(ears = !ears); break;
    case DeadZone: { static int last = 10; if (dead_zone.load()) { last = dead_zone.load(); dead_zone.store(0); } else dead_zone.store(last); break; }
    case GameFov: { static int last = 100; const int v = photo::game_fov.load(); if (v != photo::kFovGame) last = v; photo::game_fov.store(v != photo::kFovGame ? photo::kFovGame : last); break; }
    case FirstFov: { static int last = 100; const int v = photo::eyes_fov.load(); if (v != photo::kFovFirst) last = v; photo::eyes_fov.store(v != photo::kFovFirst ? photo::kFovFirst : last); break; }
    case Fps: ToggleFps(); break;
    case Clock: run_clock = !run_clock; SetClock(); break;
    case All: live::original.store(!live::original.load()); break;
    case Photo: EnterPhoto(!photo::active.load()); break;
    case First: ToggleFirst(); break;
    case Picture: TakeOne(); break;
    case PictureMenu: TakeOne(true); break;
    case Pictures: TakeAllPairs(); break;
    case Save: Keep(); break;
    }
}
constexpr UINT kPad = WM_APP + 0x61;   // from the thread that reads the controllers
// True when the message was the menu's.
bool Message(UINT message, WPARAM wp, LPARAM lp) {
    if (message == kPad && wp == 40) { Roll(false); return true; }
    if (message == kPad && wp >= 20) { if (photo::active.load() && !open) PhotoDo(int(wp) - 20); return true; }
    if (message == kPad) {
        switch (wp) {
        case 0: Open(!open); break; case 1: Move(-1); break; case 2: Move(1); break; case 3: Change(-1); break; case 4: Change(1); break;
        case 5: Press(); break; case 6: TakePair(at); break; case 7: Open(false); break;
        }
        return true;
    }
    const bool first = !(lp & (1 << 30));
    if (wp == VK_F10 && (message == WM_SYSKEYDOWN || message == WM_KEYDOWN)) { if (first) Open(!open); return true; }   // Windows treats F10 as a system key
    if (wp == VK_F10 && (message == WM_SYSKEYUP || message == WM_KEYUP)) return true;
    if (message != WM_KEYDOWN) return false;
    if (wp == VK_F9 && GetKeyState(VK_SHIFT) >= 0) { if (first) { if (open) TakePair(at); else TakeOne(); } return true; }
    if (!open && photo::rolling.load() && (wp == VK_F2 || wp == 'P' || wp == VK_ESCAPE)) { if (first) Roll(false); return true; }
    if (wp == VK_F3) { if (first) ToggleFirst(); return true; }
    if (wp == VK_F2) { if (first) EnterPhoto(!photo::active.load()); return true; }
    if (!open && photo::active.load() && !photo::rolling.load()) {
        if (wp >= '1' && wp <= '6') { photo::speed.store(int(wp - '0')); dirty = true; return true; }
        switch (wp) {
        case VK_OEM_PLUS: case VK_ADD: PhotoDo(0); return true; case VK_OEM_MINUS: case VK_SUBTRACT: PhotoDo(1); return true;
        case VK_TAB: if (first) PhotoDo(4); return true; case 'H': if (first) PhotoDo(5); return true; case 'R': if (first) PhotoDo(6); return true;
        case 'P': if (first) PhotoDo(9); return true; case VK_ESCAPE: if (first) PhotoDo(8); return true;
        }
        return false;
    }
    if (!open) return false;
    switch (wp) {
    case VK_ESCAPE: if (first) Open(false); return true;
    case VK_UP: Move(-1); return true; case VK_DOWN: Move(1); return true;
    case VK_LEFT: Change(-1); return true; case VK_RIGHT: Change(1); return true;
    case VK_SPACE: case VK_RETURN: if (first) Press(); return true;
    }
    return false;
}
void Tick() {
    if (photo_soon && GetTickCount64() > photo_soon) { photo_soon = 0; EnterPhoto(true); }
    Work();
    if (photo_next && !Taking()) { const int n = photo_next; photo_next = 0; if (n == 10) Roll(false); else PhotoDo(n); }
    if (!note.empty() && GetTickCount64() > note_until) { note.clear(); dirty = true; }
    static unsigned shown = 0; static ULONGLONG shown_at = 0;   // the stick numbers follow the sticks
    if (open && rows[at].kind == DeadZone && sticks_now.load() != shown && GetTickCount64() - shown_at > 100) { shown = sticks_now.load(); shown_at = GetTickCount64(); dirty = true; }
    // A shot ends with its room: a loading screen or comic page brings back the game's own camera.
    static int away = 0; away = photo::rolling.load() && !live::world.load() ? away + 1 : 0;
    if (photo::rolling.load() && ChangingRooms()) away = 11;
    if (away > 10 && !Taking()) { away = 0; EnterPhoto(false); }
    static int fov = 0; if (photo::active.load() && photo::shown_fov.load() != fov) { fov = photo::shown_fov.load(); dirty = true; }
    static RECT last{}; RECT r{}; GetClientRect(window, &r);
    if (memcmp(&r, &last, sizeof r)) { last = r; dirty = true; }
}
// The controller, as read for the game: opens the menu, drives it, and is hidden
// from the game until everything pressed in the menu has been let go.
void FilterPad(WORD real, WORD& buttons, BYTE& lt, BYTE& rt, SHORT (&sticks)[4]) {   // "real" excludes the keyboard, whose keys the window gets itself
    static WORD last = 0; static ULONGLONG again = 0;
    HWND w = g_present_window.load(); if (!w) return;
    const ULONGLONG now = GetTickCount64();
    auto send = [&](int what) { PostMessageW(w, kPad, what, 0); };
    constexpr WORD both = 0x40 | 0x80;
    if ((real & both) == both && (last & both) != both) { swallow.store(true); send(!open && photo::rolling.load() ? 40 : 0); }
    else if (open) {
        const WORD fresh = real & ~last, arrows = real & 0xF;
        if (fresh & 0xF) again = now + 400;
        const WORD go = (fresh & 0xF) ? WORD(fresh & 0xF) : arrows && now >= again ? arrows : 0;
        if (go && !(fresh & 0xF)) again = now + 90;
        if (go & 1) send(1); else if (go & 2) send(2); else if (go & 4) send(3); else if (go & 8) send(4);
        if (fresh & 0x1000) send(5); if (fresh & 0x4000) send(6); if (fresh & 0x2000) send(7);
    }
    else if (photo::active.load() && !photo::rolling.load()) {
        const WORD fresh = real & ~last, arrows = real & 0xF;
        if (fresh & 0xF) again = now + 300;
        const WORD go = (fresh & 0xF) ? WORD(fresh & 0xF) : (arrows & 3) && now >= again ? WORD(arrows & 3) : 0;
        if (go && !(fresh & 0xF)) again = now + 60;
        if (go & 1) send(20); else if (go & 2) send(21); else if (go & 4) send(22); else if (go & 8) send(23);
        if (fresh & 0x8000) send(24); if (fresh & 0x4000) send(25); if (fresh & 0x20) send(26); if (fresh & 0x1000) send(27); if (fresh & 0x2000) send(28); if (fresh & 0x10) send(29);
    }
    const bool fly = photo::active.load() && !photo::rolling.load() && !open;
    auto part = [&](int v) { return fly ? v * 1000 / 32767 : 0; };
    photo::pad.lx = part(sticks[0]); photo::pad.ly = part(sticks[1]); photo::pad.rx = part(sticks[2]); photo::pad.ry = part(sticks[3]);
    photo::pad.lift = fly ? (int(rt) - int(lt)) * 1000 / 255 : 0; photo::pad.roll = fly ? ((real & 0x200 ? 1000 : 0) - (real & 0x100 ? 1000 : 0)) : 0;
    photo::turn_pad = !open && !photo::active.load() ? (int(rt) - int(lt)) * 1000 / 255 : 0;
    photo::tilt_pad = !open && !photo::active.load() && !swallow.load() ? (buttons & 0x4000 ? 1 : 0) | (buttons & 0x8000 ? 2 : 0) : 0;
    last = real;
    if (!swallow.load(std::memory_order_relaxed)) return;
    if (!open && (!photo::active.load() || photo::rolling.load()) && !(real & both) && !buttons && lt < 30 && rt < 30) { swallow.store(false); return; }
    buttons = 0; lt = rt = 0; for (SHORT& s : sticks) s = 0;
}
}
