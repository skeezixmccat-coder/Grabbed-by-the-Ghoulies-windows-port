// Copyright (C) 2026 skeezixmccat-coder. SPDX-License-Identifier: GPL-2.0-only
// Settings that can change while the game runs (F10 menu, game_menu.inc).
// The menu's thread writes them; the renderer and the presenter each take them
// over between two frames. Until the menu is used, the start-up values
// (GH_ variables) hold and nothing here is looked at.
#pragma once
#include <atomic>
#include <cstdint>
#include <vector>
namespace live {
enum Id { Ao, AoWide, Bounce, Soft, Bloom, Contrast, Sharpen, Smaa, Fxaa, Fine, Aniso, HdTextures, RayBounce, RayShadows, Count };
inline std::atomic<int> chosen[Count]{};      // value + 1; 0 = never changed
inline std::atomic<bool> touched{false};      // the menu was opened, or a picture taken
inline std::atomic<bool> original{false};     // everything off, to compare
inline std::atomic<int> without{-1};          // on/off pictures: this one is off (Count: all of them)
inline std::atomic<bool> frozen{false};       // the game keeps drawing, but its clock stands still
inline std::atomic<bool> rays_ready{false};   // this graphics card can do it
inline std::atomic<bool> fxaa_idle{false};    // FXAA is on but steps aside (already supersampled)
inline int Plain(int id) { return id == Aniso ? 1 : 0; }
inline int Chosen(int id, int start) { const int v = chosen[id].load(std::memory_order_relaxed); return v ? v - 1 : start; }
inline int Now(int id, int start) {
    if (!touched.load(std::memory_order_relaxed)) return start;
    const int off = without.load(std::memory_order_relaxed);
    if (off == id || off == Count || original.load(std::memory_order_relaxed)) return Plain(id);
    return Chosen(id, start);
}
// One picture as shown (after every effect, without the menu or the FPS panel).
enum Shot { ShotIdle, ShotWanted, ShotBusy, ShotSaved, ShotFailed };
inline std::atomic<int> shot{ShotIdle};
inline std::atomic<bool> shot_big{false};     // at the full resolution, not the window's (photo mode)
inline std::atomic<bool> shot_menu{false};    // with the F10 menu laid over it, as on the screen
inline std::atomic<bool> world{false};        // the frame last shown was a room, not a menu or a comic page
inline wchar_t shot_path[600] = {};           // written before "wanted"
// The menu as a picture, blue-green-red-alpha, colour already multiplied by alpha.
struct Panel { std::vector<uint32_t> pixels; int w = 0, h = 0, x = 0, y = 0; unsigned version = 0; bool shown = false; };
inline Panel panel;
inline SRWLOCK panel_lock = SRWLOCK_INIT;
inline std::atomic<unsigned> panel_version{0};   // even without the lock: "is there anything new"
}
