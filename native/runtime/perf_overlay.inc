// ---- Performance overlay (launcher option; F8 toggles in game) ----
// Shows what reaches the screen: a frame counts when the window paints a new
// scan-out (frames the presenter replaced before a paint never show), so FPS
// and frame times are what the player sees, not internal renderer timings.
// The panel is drawn into the window's frame copy just before it is blitted;
// the pixels under it are saved and put back before a repaint of the same
// frame, so nothing reaches the renderer, the present dumps or the guest.
// Styled after the game: a little ghost, sickly green numbers on a purple
// headstone, and a frame-time graph that turns orange then red when frames
// take longer than the selected frame rate allows.
std::atomic<bool> g_overlay_on{false};
static int g_overlay_target_fps = 30;
static std::atomic<uint64_t> g_overlay_game_us{0};   // game seconds advanced (high-rate modes)
void OverlayAddGameTime(float dt) {
    if (dt > 0.0f && dt < 1.0f) g_overlay_game_us.fetch_add(uint64_t(double(dt) * 1e6), std::memory_order_relaxed);
}

struct OverlayState {
    long long freq = 0, last_qpc = 0; uint64_t last_serial = 0;
    static constexpr unsigned kRing = 512;
    float interval_ms[kRing] = {}; long long at[kRing] = {}; unsigned head = 0, count = 0;
    long long shown_at = 0; int fps = 0; float avg_ms = 0, worst_ms = 0;
    long long speed_at = 0; uint64_t speed_us = 0; int speed = -1;
    // Pixels under the panel in the current frame copy (restored on repaint).
    uint64_t drawn_serial = 0; bool saved_valid = false;
    unsigned saved_w = 0, saved_h = 0; int bx0 = 0, by0 = 0, bx1 = 0, by1 = 0; std::vector<uint32_t> saved;
};
static OverlayState g_ov;

// Called under g_present_lock for every paint: counts frames that reach the screen.
static void OverlayNoteFrame(uint64_t serial) {
    if (!serial || serial == g_ov.last_serial) return;
    LARGE_INTEGER now; QueryPerformanceCounter(&now);
    if (!g_ov.freq) { LARGE_INTEGER f; QueryPerformanceFrequency(&f); g_ov.freq = f.QuadPart; }
    if (g_ov.last_qpc) {
        g_ov.interval_ms[g_ov.head] = float(double(now.QuadPart - g_ov.last_qpc) * 1000.0 / double(g_ov.freq));
        g_ov.at[g_ov.head] = now.QuadPart;
        g_ov.head = (g_ov.head + 1) % OverlayState::kRing;
        if (g_ov.count < OverlayState::kRing) ++g_ov.count;
    }
    g_ov.last_qpc = now.QuadPart; g_ov.last_serial = serial;
}

// The numbers refresh four times a second so they can be read; the graph moves every frame.
static void OverlayRefreshNumbers() {
    LARGE_INTEGER now; QueryPerformanceCounter(&now);
    if (!g_ov.freq) { LARGE_INTEGER f; QueryPerformanceFrequency(&f); g_ov.freq = f.QuadPart; }
    if (g_ov.shown_at && now.QuadPart - g_ov.shown_at < g_ov.freq / 4) return;
    g_ov.shown_at = now.QuadPart;
    int n = 0; double sum = 0; float worst = 0;
    for (unsigned i = 0; i < g_ov.count; ++i) {
        unsigned k = (g_ov.head + OverlayState::kRing - 1 - i) % OverlayState::kRing;
        if (now.QuadPart - g_ov.at[k] > g_ov.freq) break;   // last second only
        ++n; sum += g_ov.interval_ms[k]; worst = std::max(worst, g_ov.interval_ms[k]);
    }
    g_ov.fps = n; g_ov.avg_ms = n ? float(sum / n) : 0.0f; g_ov.worst_ms = worst;
    if (!g_ov.speed_at) { g_ov.speed_at = now.QuadPart; g_ov.speed_us = g_overlay_game_us.load(); }
    else if (now.QuadPart - g_ov.speed_at >= g_ov.freq) {
        uint64_t us = g_overlay_game_us.load();
        double wall_us = double(now.QuadPart - g_ov.speed_at) * 1e6 / double(g_ov.freq);
        g_ov.speed = us > g_ov.speed_us ? int(double(us - g_ov.speed_us) * 100.0 / wall_us + 0.5) : -1;   // hidden at 30fps (not measured there)
        g_ov.speed_at = now.QuadPart; g_ov.speed_us = us;
    }
}

// 5x7 pixel font (rows top to bottom, bit 4 = left column).
static const uint8_t* OverlayGlyph(char c) {
    static const struct { char c; uint8_t rows[7]; } font[] = {
        {'0',{0x0E,0x11,0x13,0x15,0x19,0x11,0x0E}}, {'1',{0x04,0x0C,0x04,0x04,0x04,0x04,0x0E}},
        {'2',{0x0E,0x11,0x01,0x02,0x04,0x08,0x1F}}, {'3',{0x1F,0x02,0x04,0x02,0x01,0x11,0x0E}},
        {'4',{0x02,0x06,0x0A,0x12,0x1F,0x02,0x02}}, {'5',{0x1F,0x10,0x1E,0x01,0x01,0x11,0x0E}},
        {'6',{0x06,0x08,0x10,0x1E,0x11,0x11,0x0E}}, {'7',{0x1F,0x01,0x02,0x04,0x08,0x08,0x08}},
        {'8',{0x0E,0x11,0x11,0x0E,0x11,0x11,0x0E}}, {'9',{0x0E,0x11,0x11,0x0F,0x01,0x02,0x0C}},
        {'.',{0x00,0x00,0x00,0x00,0x00,0x0C,0x0C}}, {'%',{0x18,0x19,0x02,0x04,0x08,0x13,0x03}},
        {'-',{0x00,0x00,0x00,0x1F,0x00,0x00,0x00}}, {' ',{0,0,0,0,0,0,0}},
        {'A',{0x0E,0x11,0x11,0x1F,0x11,0x11,0x11}}, {'D',{0x1E,0x11,0x11,0x11,0x11,0x11,0x1E}},
        {'E',{0x1F,0x10,0x10,0x1E,0x10,0x10,0x1F}}, {'F',{0x1F,0x10,0x10,0x1E,0x10,0x10,0x10}},
        {'M',{0x11,0x1B,0x15,0x15,0x11,0x11,0x11}}, {'P',{0x1E,0x11,0x11,0x1E,0x10,0x10,0x10}},
        {'S',{0x0F,0x10,0x10,0x0E,0x01,0x01,0x1E}}, {'X',{0x11,0x11,0x0A,0x04,0x0A,0x11,0x11}},
    };
    for (const auto& g : font) if (g.c == c) return g.rows;
    return font[13].rows;   // space
}

// Draws in screen pixels relative to the picture's top-left corner; fx/fy map
// them onto the frame copy (which is the picture size, or 640x480 at 1x).
struct OverlayCanvas {
    uint32_t* px; int w, h; double fx, fy;
    void Blend(double x, double y, double cw, double ch, uint32_t rgb, float a) const {
        int x0 = std::max(0, int(x * fx + 0.5)), x1 = std::min(w, int((x + cw) * fx + 0.5));
        int y0 = std::max(0, int(y * fy + 0.5)), y1 = std::min(h, int((y + ch) * fy + 0.5));
        if (x1 <= x0 && x0 < w && cw > 0) x1 = x0 + 1;   // never drop a thin stroke at 1x
        if (y1 <= y0 && y0 < h && ch > 0) y1 = y0 + 1;
        const unsigned ia = unsigned(a * 256.0f + 0.5f), ib = 256 - ia;
        const unsigned cr = (rgb >> 16) & 255, cg = (rgb >> 8) & 255, cb = rgb & 255;
        for (int yy = y0; yy < y1; ++yy) for (int xx = x0; xx < x1; ++xx) {
            uint32_t& p = px[size_t(yy) * w + xx];
            unsigned r = (((p >> 16) & 255) * ib + cr * ia) >> 8, g = (((p >> 8) & 255) * ib + cg * ia) >> 8, b = ((p & 255) * ib + cb * ia) >> 8;
            p = (r << 16) | (g << 8) | b;
        }
    }
    void Text(const char* s, double x, double y, double scale, uint32_t rgb) const {
        const double shadow = std::max(1.0, scale / 2);
        for (int pass = 0; pass < 2; ++pass) {
            double cx = x;
            for (const char* c = s; *c; ++c, cx += 6 * scale) {
                const uint8_t* rows = OverlayGlyph(*c);
                for (int ry = 0; ry < 7; ++ry) for (int rx = 0; rx < 5; ++rx) if (rows[ry] & (0x10 >> rx)) {
                    if (pass == 0) Blend(cx + rx * scale + shadow, y + ry * scale + shadow, scale, scale, 0x0A050F, 0.85f);
                    else Blend(cx + rx * scale, y + ry * scale, scale, scale, rgb, 1.0f);
                }
            }
        }
    }
};
static double OverlayTextWidth(const char* s, double scale) { size_t n = strlen(s); return n ? (6.0 * n - 1) * scale : 0; }

// Panel size in screen pixels for a picture height (used to save the pixels under it).
static void OverlayLayout(int rect_h, int* unit, int* panel_w, int* panel_h, bool speed_row) {
    const int u = std::max(2, rect_h / 420);
    const int pad = 4 * u, inner = 84 * u;
    int h = pad + 14 * u + 5 * u + 7 * u + 4 * u + (speed_row ? 7 * u + 4 * u : 0) + 18 * u + pad;
    *unit = u; *panel_w = inner + 2 * pad; *panel_h = h;
}

static void OverlayDraw(uint32_t* px, int w, int h, int rect_w, int rect_h) {
    OverlayRefreshNumbers();
    const bool speed_row = g_ov.speed >= 0;
    int u, pw, ph; OverlayLayout(rect_h, &u, &pw, &ph, speed_row);
    const OverlayCanvas c{px, w, h, double(w) / rect_w, double(h) / rect_h};
    const int ox = 6 * u, oy = 6 * u, pad = 4 * u, inner = pw - 2 * pad;
    const uint32_t kBorder = 0x7A5AAA, kPanel = 0x180E24, kGreen = 0x96EB64, kLavender = 0xB9A5DC, kGhost = 0xE1F5D7;
    // Headstone: rounded top, square bottom, 1-unit border.
    const double R = 12.0 * u;
    auto inset = [&](double y, double radius) { return y >= radius ? 0.0 : radius - sqrt(std::max(0.0, radius * radius - (radius - y) * (radius - y))); };
    for (int y = 0; y < ph; ++y) {
        const double yc = y + 0.5, out = inset(yc, R);
        const bool inner_row = y >= u && y < ph - u;
        const double in = inner_row ? inset(yc - u, R - u) + u : 0;
        if (!inner_row) { c.Blend(ox + out, oy + y, pw - 2 * out, 1, kBorder, 0.9f); continue; }
        c.Blend(ox + out, oy + y, in - out, 1, kBorder, 0.9f);
        c.Blend(ox + pw - in, oy + y, in - out, 1, kBorder, 0.9f);
        c.Blend(ox + in, oy + y, pw - 2 * in, 1, kPanel, 0.8f);
    }
    // Ghost sprite (9x9) and the big FPS number.
    static const char* ghost[9] = {"..#####..", ".#######.", "##..#..##", "##..#..##", "#########", "###...###", "#########", "#########", "#.##.##.#"};
    const double gs = 1.5 * u; double x = ox + pad, y = oy + pad;
    for (int ry = 0; ry < 9; ++ry) for (int rx = 0; rx < 9; ++rx) if (ghost[ry][rx] == '#') c.Blend(x + rx * gs, y + ry * gs + u, gs, gs, kGhost, 0.95f);
    char text[32];
    snprintf(text, sizeof text, "%d", std::min(g_ov.fps, 999));
    const double big_x = x + 9 * gs + 3 * u;
    c.Text(text, big_x, y, 2 * u, kGreen);
    c.Text("FPS", big_x + OverlayTextWidth(text, 2 * u) + 3 * u, y + 7 * u, u, kLavender);
    // Frame time: average and worst over the last second.
    y += 14 * u + 5 * u;
    if (g_ov.avg_ms >= 100) snprintf(text, sizeof text, "%.0fMS", g_ov.avg_ms); else snprintf(text, sizeof text, "%.1fMS", g_ov.avg_ms);
    c.Text(text, x, y, u, kGreen);
    char worst[16]; if (g_ov.worst_ms >= 100) snprintf(worst, sizeof worst, "%.0f", g_ov.worst_ms); else snprintf(worst, sizeof worst, "%.1f", g_ov.worst_ms);
    const double target_ms = 1000.0 / g_overlay_target_fps;
    const uint32_t worst_rgb = g_ov.worst_ms <= target_ms * 1.25 ? kGreen : g_ov.worst_ms <= target_ms * 2 ? 0xF0A032 : 0xE63C3C;
    const double wx = x + inner - OverlayTextWidth(worst, u);
    c.Text(worst, wx, y, u, worst_rgb);
    c.Text("MAX", wx - 4 * u - OverlayTextWidth("MAX", u), y, u, kLavender);
    y += 7 * u + 4 * u;
    if (speed_row) {   // game seconds per wall second: below 100% the game itself is slowing down
        c.Text("SPEED", x, y, u, kLavender);
        snprintf(text, sizeof text, "%d%%", std::min(g_ov.speed, 999));
        c.Text(text, x + inner - OverlayTextWidth(text, u), y, u, g_ov.speed >= 97 ? kGreen : g_ov.speed >= 85 ? 0xF0A032 : 0xE63C3C);
        y += 7 * u + 4 * u;
    }
    // Frame-time graph, newest on the right; the dotted line is the selected rate.
    const double gh = 18.0 * u, bw = std::max(2, u);
    c.Blend(x, y, inner, gh, 0x0A0612, 0.55f);
    const unsigned bars = std::min<unsigned>(unsigned(inner / bw), g_ov.count);
    for (unsigned i = 0; i < bars; ++i) {
        const float ms = g_ov.interval_ms[(g_ov.head + OverlayState::kRing - 1 - i) % OverlayState::kRing];
        const double bh = std::max(double(u) / 2, std::min(1.0, ms / (2 * target_ms)) * gh);
        const uint32_t rgb = ms <= target_ms * 1.25 ? 0x78DC5A : ms <= target_ms * 2 ? 0xF0A032 : 0xE63C3C;
        c.Blend(x + inner - (i + 1) * bw, y + gh - bh, bw - (bw >= 3 ? 1 : 0), bh, rgb, 0.9f);
    }
    for (double dx = 0; dx < inner; dx += 3 * u) c.Blend(x + dx, y + gh / 2, 1.5 * u, std::max(1, u / 2), kLavender, 0.6f);
}

// Called under g_present_lock before the frame copy is blitted.
static void OverlayPaint(int rect_w, int rect_h) {
    if (rect_w <= 0 || rect_h <= 0 || !g_present_serial) return;
    OverlayNoteFrame(g_present_serial);
    uint32_t* px = g_present_pixels.data(); const int w = int(g_present_width), h = int(g_present_height);
    if (g_ov.saved_valid && g_ov.drawn_serial == g_present_serial && g_ov.saved_w == g_present_width && g_ov.saved_h == g_present_height) {
        for (int y = g_ov.by0; y < g_ov.by1; ++y)
            memcpy(px + size_t(y) * w + g_ov.bx0, g_ov.saved.data() + size_t(y - g_ov.by0) * (g_ov.bx1 - g_ov.bx0), size_t(g_ov.bx1 - g_ov.bx0) * 4);
    }
    g_ov.saved_valid = false;
    if (!g_overlay_on.load()) return;
    int u, pw, ph; OverlayLayout(rect_h, &u, &pw, &ph, true);   // largest panel: the speed row can appear
    const double fx = double(w) / rect_w, fy = double(h) / rect_h;
    g_ov.bx0 = 0; g_ov.by0 = 0;
    g_ov.bx1 = std::min(w, int((6 * u + pw + u) * fx + 2)); g_ov.by1 = std::min(h, int((6 * u + ph + u) * fy + 2));
    if (g_ov.bx1 <= 0 || g_ov.by1 <= 0) return;
    g_ov.saved.resize(size_t(g_ov.bx1) * g_ov.by1);
    for (int y = 0; y < g_ov.by1; ++y) memcpy(g_ov.saved.data() + size_t(y) * g_ov.bx1, px + size_t(y) * w, size_t(g_ov.bx1) * 4);
    g_ov.saved_valid = true; g_ov.drawn_serial = g_present_serial; g_ov.saved_w = g_present_width; g_ov.saved_h = g_present_height;
    OverlayDraw(px, w, h, rect_w, rect_h);
}
