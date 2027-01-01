// ---- Texture packs: dump mode (locally authored) ----
// GH_TEXTURE_DUMP=<folder>: every distinct 2D texture the game uploads is
// saved once as a PNG (level 0, decoded to 8-bit BGRA as the renderer sees
// it, with the format's channel swizzle applied), named
//   <hash>_<width>x<height>_<format>.png
// The hash identifies the original texture for future replacement packs:
// FNV-1a 64 over the format byte, width, height (little-endian 32-bit), the
// level-0 texel bytes as stored in guest memory (linear rows without pitch
// padding) and, for paletted textures, the palette bytes.
// Dumped images are made from the player's own game data: they stay on their
// PC and are never part of this project's repository or releases.
#include <wincodec.h>
#pragma comment(lib, "windowscodecs.lib")
#pragma comment(lib, "ole32.lib")
#include <deque>
#include <unordered_set>

// The log names a picture without its folder, which could show the player's Windows name.
static const wchar_t* NameOnly(const std::wstring& path) { return path.c_str() + path.find_last_of(L"\\/") + 1; }

static uint64_t Nv2aTexturePackHash(const TextureShape& s, const uint8_t* data, const uint8_t* palette, size_t palette_bytes) {
    const ColorFormatInfo& f = kelvin_color_format_map[s.color_format];
    uint64_t h = 1469598103934665603ull;
    auto mix = [&](const uint8_t* p, size_t n) { for (size_t i = 0; i < n; ++i) { h ^= p[i]; h *= 1099511628211ull; } };
    uint32_t head[3] = {s.color_format, s.width, s.height};
    mix(reinterpret_cast<const uint8_t*>(head), sizeof head);
    if (f.encoding == compressed) {
        size_t block = f.gl_internal_format == GL_COMPRESSED_RGBA_S3TC_DXT1_EXT ? 8 : 16;
        mix(data, size_t((s.width + 3) / 4) * ((s.height + 3) / 4) * block);
    } else if (f.encoding == linear) {
        for (unsigned y = 0; y < s.height; ++y) mix(data + size_t(y) * s.pitch, size_t(s.width) * f.bytes_per_pixel);
    } else {
        mix(data, size_t(s.width) * s.height * f.bytes_per_pixel);
    }
    if (palette && palette_bytes) mix(palette, palette_bytes);
    return h;
}

// Background helpers run below normal priority and off CPU 0, where the
// runtime pins the Xbox threads (log: "guest CPU affinity 0x1").
static bool Nv2aStartHelperThread(LPTHREAD_START_ROUTINE fn) {
    HANDLE t = CreateThread(nullptr, 0x100000, fn, nullptr, 0, nullptr);
    if (!t) return false;
    SetThreadPriority(t, THREAD_PRIORITY_BELOW_NORMAL);
    DWORD_PTR process = 0, system = 0;
    if (GetProcessAffinityMask(GetCurrentProcess(), &process, &system) && (process & ~DWORD_PTR(1))) SetThreadAffinityMask(t, process & ~DWORD_PTR(1));
    CloseHandle(t);
    return true;
}
struct TexDumpJob { std::wstring path; unsigned w, h; std::vector<uint8_t> bgra; const GLint* mask = nullptr; };
struct TexDumpPending { std::wstring path; unsigned w = 0, h = 0; const GLint* mask = nullptr; GLuint pbo = 0; GLsync fence = nullptr; };
static std::vector<TexDumpPending> g_texdump_pending;   // GPU thread only
static std::wstring g_texdump_dir;
static int g_texdump_state = 0;   // 0 unknown, 1 on, 2 off
static CRITICAL_SECTION g_texdump_lock;
static HANDLE g_texdump_wake = nullptr;
static std::deque<TexDumpJob> g_texdump_queue;
extern "C" unsigned long long g_texdump_written = 0, g_texdump_dynamic_skips = 0;

static bool Nv2aWritePng(IWICImagingFactory* wic, const TexDumpJob& j) {
    IWICStream* stream = nullptr; IWICBitmapEncoder* enc = nullptr; IWICBitmapFrameEncode* frame = nullptr;
    bool ok = SUCCEEDED(wic->CreateStream(&stream)) &&
        SUCCEEDED(stream->InitializeFromFilename(j.path.c_str(), GENERIC_WRITE)) &&
        SUCCEEDED(wic->CreateEncoder(GUID_ContainerFormatPng, nullptr, &enc)) &&
        SUCCEEDED(enc->Initialize(stream, WICBitmapEncoderNoCache)) &&
        SUCCEEDED(enc->CreateNewFrame(&frame, nullptr)) && SUCCEEDED(frame->Initialize(nullptr)) &&
        SUCCEEDED(frame->SetSize(j.w, j.h));
    if (ok) { WICPixelFormatGUID pf = GUID_WICPixelFormat32bppBGRA; ok = SUCCEEDED(frame->SetPixelFormat(&pf)) && pf == GUID_WICPixelFormat32bppBGRA; }
    ok = ok && SUCCEEDED(frame->WritePixels(j.h, j.w * 4, UINT(j.bgra.size()), const_cast<BYTE*>(j.bgra.data()))) &&
         SUCCEEDED(frame->Commit()) && SUCCEEDED(enc->Commit());
    if (frame) frame->Release(); if (enc) enc->Release(); if (stream) stream->Release();
    return ok;
}
static DWORD WINAPI Nv2aTexDumpWorker(void*) {
    if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED))) Nv2aGlUnknown("texture dump: COM initialisation failed");
    IWICImagingFactory* wic = nullptr;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic)))) Nv2aGlUnknown("texture dump: WIC is unavailable");
    for (;;) {
        WaitForSingleObject(g_texdump_wake, INFINITE);
        for (;;) {
            EnterCriticalSection(&g_texdump_lock);
            if (g_texdump_queue.empty()) { LeaveCriticalSection(&g_texdump_lock); break; }
            TexDumpJob j = std::move(g_texdump_queue.front()); g_texdump_queue.pop_front();
            LeaveCriticalSection(&g_texdump_lock);
            if (j.mask) {   // what the shader samples, not the raw storage
                const GLint* m = j.mask;
                for (size_t i = 0; i < j.bgra.size(); i += 4) {
                    uint8_t rgba[4] = {j.bgra[i + 2], j.bgra[i + 1], j.bgra[i], j.bgra[i + 3]}, out[4];
                    for (int c = 0; c < 4; ++c)
                        out[c] = m[c] == GL_RED ? rgba[0] : m[c] == GL_GREEN ? rgba[1] : m[c] == GL_BLUE ? rgba[2] : m[c] == GL_ALPHA ? rgba[3] : m[c] == GL_ONE ? 255 : 0;
                    j.bgra[i] = out[2]; j.bgra[i + 1] = out[1]; j.bgra[i + 2] = out[0]; j.bgra[i + 3] = out[3];
                }
            }
            if (Nv2aWritePng(wic, j)) ++g_texdump_written;
            else { static int warned = 0; if (warned++ < 5) Nv2aGlLog("texture dump: could not write %ls", NameOnly(j.path)); }
        }
    }
}
static bool Nv2aTexDumpEnabled() {
    if (g_texdump_state) return g_texdump_state == 1;
    wchar_t dir[MAX_PATH] = {};
    DWORD n = GetEnvironmentVariableW(L"GH_TEXTURE_DUMP", dir, MAX_PATH);
    g_texdump_state = 2;
    if (!n || n >= MAX_PATH) return false;
    g_texdump_dir = dir;
    DWORD attr = GetFileAttributesW(dir);
    if ((attr == INVALID_FILE_ATTRIBUTES || !(attr & FILE_ATTRIBUTE_DIRECTORY)) && !CreateDirectoryW(dir, nullptr))
        Nv2aGlUnknown("texture dump folder cannot be created (%lu)", GetLastError());
    InitializeCriticalSection(&g_texdump_lock);
    g_texdump_wake = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (!g_texdump_wake || !Nv2aStartHelperThread(Nv2aTexDumpWorker)) Nv2aGlUnknown("texture dump thread cannot start");
    Nv2aGlLog("texture dump: saving new textures as PNG to the dump folder");
    g_texdump_state = 1;
    return true;
}
// Called right after generate_texture uploaded `binding` (still bound to the active unit).
static void Nv2aTextureDump(const TextureShape& s, const TextureBinding* binding, const uint8_t* data, const uint8_t* palette, size_t palette_bytes) {
    if (!Nv2aTexDumpEnabled()) return;
    const ColorFormatInfo& f = kelvin_color_format_map[s.color_format];
    if (s.cubemap || s.dimensionality != 2 || binding->gl_target != GL_TEXTURE_2D || s.width < 4 || s.height < 4 || s.width > 4096 || s.height > 4096) return;
    if (f.gl_format == GL_DEPTH_COMPONENT || f.gl_format == GL_DEPTH_STENCIL) return;
    if (s.color_format == NV097_SET_TEXTURE_FORMAT_COLOR_LC_IMAGE_CR8YB8CB8YA8 || s.color_format == NV097_SET_TEXTURE_FORMAT_COLOR_LC_IMAGE_YB8CR8YA8CB8) return;   // video frames
    static std::unordered_set<uint64_t> seen;
    static std::unordered_map<const uint8_t*, unsigned> per_address;
    if (seen.size() >= 100000) return;
    uint64_t hash = Nv2aTexturePackHash(s, data, palette, palette_bytes);
    if (seen.count(hash)) return;
    // An address that keeps producing new content is animated or CPU-drawn
    // (movies, render targets): keep its first few versions only.
    unsigned& versions = per_address[data];
    if (versions >= 8) { ++g_texdump_dynamic_skips; return; }
    ++versions; seen.insert(hash);
    // Asynchronous read-back: a pixel buffer and a fence now, the copy when the
    // GPU has finished (Nv2aTextureDumpPoll). A synchronous glGetTexImage
    // stalled the GPU thread for up to ~300 ms while the title was booting.
    TexDumpPending p; p.w = s.width; p.h = s.height; p.mask = f.gl_swizzle_mask;
    wchar_t name[96]; swprintf(name, 96, L"\\%016llx_%ux%u_%02x.png", (unsigned long long)hash, s.width, s.height, s.color_format);
    p.path = g_texdump_dir + name;
    GLint align = 4, row = 0, skip_rows = 0, skip_pixels = 0, pbo = 0;
    glGetIntegerv(GL_PACK_ALIGNMENT, &align); glGetIntegerv(GL_PACK_ROW_LENGTH, &row); glGetIntegerv(GL_PIXEL_PACK_BUFFER_BINDING, &pbo);
    glGetIntegerv(GL_PACK_SKIP_ROWS, &skip_rows); glGetIntegerv(GL_PACK_SKIP_PIXELS, &skip_pixels);
    glGenBuffers(1, &p.pbo); glBindBuffer(GL_PIXEL_PACK_BUFFER, p.pbo);
    glBufferData(GL_PIXEL_PACK_BUFFER, GLsizeiptr(size_t(s.width) * s.height * 4), nullptr, GL_STREAM_READ);
    glPixelStorei(GL_PACK_ALIGNMENT, 1); glPixelStorei(GL_PACK_ROW_LENGTH, 0); glPixelStorei(GL_PACK_SKIP_ROWS, 0); glPixelStorei(GL_PACK_SKIP_PIXELS, 0);
    glGetTexImage(GL_TEXTURE_2D, 0, GL_BGRA, GL_UNSIGNED_BYTE, nullptr);
    GLenum e = glGetError();
    glPixelStorei(GL_PACK_ALIGNMENT, align); glPixelStorei(GL_PACK_ROW_LENGTH, row);
    glPixelStorei(GL_PACK_SKIP_ROWS, skip_rows); glPixelStorei(GL_PACK_SKIP_PIXELS, skip_pixels); glBindBuffer(GL_PIXEL_PACK_BUFFER, pbo);
    if (e != GL_NO_ERROR) {
        glDeleteBuffers(1, &p.pbo);
        static int warned = 0; if (warned++ < 5) Nv2aGlLog("texture dump: read-back of format %#x %ux%u failed (GL %#x), skipped", s.color_format, s.width, s.height, e);
        return;
    }
    p.fence = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
    g_texdump_pending.push_back(std::move(p));
}
// GPU thread: hands finished read-backs to the PNG worker (never waits).
static void Nv2aTextureDumpPoll() {
    if (g_texdump_pending.empty()) return;
    for (size_t k = 0; k < g_texdump_pending.size();) {
        TexDumpPending& p = g_texdump_pending[k];
        GLenum r = glClientWaitSync(p.fence, 0, 0);
        if (r != GL_ALREADY_SIGNALED && r != GL_CONDITION_SATISFIED) { ++k; continue; }
        glDeleteSync(p.fence);
        TexDumpJob j; j.w = p.w; j.h = p.h; j.path = std::move(p.path); j.mask = p.mask; j.bgra.resize(size_t(p.w) * p.h * 4);
        GLint old = 0; glGetIntegerv(GL_PIXEL_PACK_BUFFER_BINDING, &old);
        glBindBuffer(GL_PIXEL_PACK_BUFFER, p.pbo);
        if (void* m = glMapBufferRange(GL_PIXEL_PACK_BUFFER, 0, GLsizeiptr(j.bgra.size()), GL_MAP_READ_BIT)) { memcpy(j.bgra.data(), m, j.bgra.size()); glUnmapBuffer(GL_PIXEL_PACK_BUFFER); }
        else j.bgra.clear();
        glBindBuffer(GL_PIXEL_PACK_BUFFER, old);
        glDeleteBuffers(1, &p.pbo);
        g_texdump_pending.erase(g_texdump_pending.begin() + k);
        if (j.bgra.empty()) continue;
        EnterCriticalSection(&g_texdump_lock); g_texdump_queue.push_back(std::move(j)); LeaveCriticalSection(&g_texdump_lock);
        SetEvent(g_texdump_wake);
    }
}

// ---- Texture packs: replacements (locally authored) ----
// GH_TEXTURE_REPLACE=<folder>: a PNG there whose name starts with a dumped
// texture's 16-digit hash replaces that texture. It must be the original size
// times a whole number (1x-8x, the same in both directions; 2x is the usual
// choice). Images are decoded on a worker thread; the original is shown until
// the replacement is ready, then the same GL texture is refilled (8-bit RGBA,
// a full mipmap chain when the original had mipmaps, identity channel swizzle
// because dumps already contain the sampled channels). Texel-addressed (linear)
// textures keep guest coordinates through the per-stage texScale uniform.
struct TexReplaceJob { uint64_t hash; std::wstring path; TextureBinding* binding; unsigned w0, h0, levels; bool linear; unsigned w = 0, h = 0; std::vector<uint8_t> bgra; bool ok = false;
    // Smooth path: what the worker needs to identify the texture by itself, and the finished smaller sizes.
    bool lookup = false, none = false; TextureShape shape{}; std::vector<uint8_t> raw, palette; std::vector<std::vector<uint8_t>> mips;
    struct TexStage* stage = nullptr; uint64_t check = 0; };
// Distillery: finished images used to be handed over from ordinary memory, and
// the driver copied all of it before returning: 3-36 ms in one frame, mostly
// when new enemies or a new room appeared. Workers now copy them into a buffer
// the card reads by itself, so the hand-over is only a command. Space is used in
// order and reused once the card has passed the upload: the frame's own fence tells
// (LimitQueuedFrames). A fence for each image made the driver hand over all queued
// work at once and wait, 3-13 ms however small the image. GH_TEXTURE_FENCES=1 restores it. GH_RC3_TEXTURE_STAGING=1 restores the direct upload.
static size_t g_texrep_live_bytes = 0;   // HD images held by textures; render thread only
static void Nv2aTexLive(TextureBinding* b, const TexReplaceJob& j) {
    size_t n = size_t(j.w) * j.h * 4; if (!j.mips.empty()) n += n / 3;
    g_texrep_live_bytes += n - b->hd_bytes; b->hd_bytes = n;
}
struct TexStage { size_t offset, size; enum { Filled, Sent, Free } state; GLsync fence; unsigned long long mark = 0; };
static const size_t kTexStageBytes = size_t(48) << 20;
// GH_STAGING_AUDIT=1 (slow): every staged image is read back from the card and
// compared with what the worker decoded. =2: fifty pictures later instead, when the
// buffer has been used again, which shows an image overwritten before the card read it.
static bool Nv2aStagingAudit() { static const bool on = [] { char v[2] = {}; return GetEnvironmentVariableA("GH_STAGING_AUDIT", v, sizeof v) == 1 && (v[0] == '1' || v[0] == '2'); }(); return on; }
static bool Nv2aStagingLate() { static const bool on = [] { char v[2] = {}; return GetEnvironmentVariableA("GH_STAGING_AUDIT", v, sizeof v) == 1 && v[0] == '2'; }(); return on; }
static uint64_t Nv2aStagingHash(uint64_t h, const uint8_t* p, size_t n) { for (size_t i = 0; i + 4 <= n; i += 4) { uint32_t v; memcpy(&v, p + i, 4); h = (h ^ v) * 1099511628211ull; } return h; }
static uint8_t* g_texstage_ptr = nullptr; static GLuint g_texstage_buffer = 0;
static CRITICAL_SECTION g_texrep_lock;
static std::deque<TexStage*> g_texstage; static std::atomic<bool> g_texstage_full{false};   // list under g_texrep_lock
extern "C" { unsigned long long g_texrep_uploads = 0; double g_texrep_ms = 0, g_texrep_worst = 0; }
static void Nv2aTexStageInit() {   // render thread, before the workers start
    char v[2] = {};
    if (GetEnvironmentVariableA("GH_RC3_TEXTURE_STAGING", v, sizeof v) == 1 && v[0] == '1') return;
    const GLbitfield flags = GL_MAP_WRITE_BIT | GL_MAP_PERSISTENT_BIT | GL_MAP_COHERENT_BIT;
    glGenBuffers(1, &g_texstage_buffer); glBindBuffer(GL_PIXEL_UNPACK_BUFFER, g_texstage_buffer);
    glBufferStorage(GL_PIXEL_UNPACK_BUFFER, kTexStageBytes, nullptr, flags);
    g_texstage_ptr = (uint8_t*)glMapBufferRange(GL_PIXEL_UNPACK_BUFFER, 0, kTexStageBytes, flags);
    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
    if (!g_texstage_ptr) { glDeleteBuffers(1, &g_texstage_buffer); g_texstage_buffer = 0; while (glGetError() != GL_NO_ERROR) {} Nv2aGlLog("texture staging: no buffer, images are uploaded directly"); }
}
static TexStage* Nv2aTexStageTake(size_t size) {   // under g_texrep_lock; the used part runs from the oldest entry to the newest, wrapping once
    size = (size + 255) & ~size_t(255);
    while (!g_texstage.empty() && g_texstage.front()->state == TexStage::Free) { delete g_texstage.front(); g_texstage.pop_front(); }
    size_t at = 0;
    if (!g_texstage.empty()) {
        const size_t oldest = g_texstage.front()->offset, end = g_texstage.back()->offset + g_texstage.back()->size;
        if (g_texstage.back()->offset >= oldest) { if (end + size <= kTexStageBytes) at = end; else if (size < oldest) at = 0; else return nullptr; }
        else if (end + size < oldest) at = end; else return nullptr;
    }
    auto* s = new TexStage{at, size, TexStage::Filled, nullptr}; g_texstage.push_back(s); return s;
}
static void Nv2aTexStageReap() {   // render thread, when a worker found no room
    if (!g_texstage_full.exchange(false)) return;
    EnterCriticalSection(&g_texrep_lock);
    for (TexStage* s : g_texstage) {
        if (s->state != TexStage::Sent) continue;
        if (!s->fence) { if (s->mark > g_frame_passed) break; s->state = TexStage::Free; continue; }
        const GLenum r = glClientWaitSync(s->fence, GL_SYNC_FLUSH_COMMANDS_BIT, 0);
        if (r == GL_WAIT_FAILED) Nv2aGlUnknown("texture staging fence failed (GL %#x)", glGetError());
        if (r == GL_TIMEOUT_EXPIRED) break;   // later ones are not done either
        glDeleteSync(s->fence); s->fence = nullptr; s->state = TexStage::Free;
    }
    LeaveCriticalSection(&g_texrep_lock);
}
// The render thread only copies the guest bytes and later hands finished images
// to OpenGL, about 1 ms per frame. Identifying, decoding and shrinking happen on
// workers, and no driver query makes the render thread wait for queued work.
// GH_RC3_TEXTURE_UPLOADS=1 restores RC3's way (all of it on the render thread).
static bool Nv2aSmoothTextures() { static const bool on = [] { const char* v = getenv("GH_RC3_TEXTURE_UPLOADS"); return !(v && *v == '1') && Nv2aQuietHandoff(); }(); return on; }
static const double kTexRefillBudgetMs = 1.0;
static const size_t kTexRefillBudgetBytes = size_t(8) << 20;   // for the card, which copies them during the frame
static const size_t kTexReadyLimit = size_t(48) << 20;      // decoded images waiting for the render thread (32-bit address space)
static std::atomic<size_t> g_texrep_ready_bytes{0};
static std::unordered_map<uint64_t, std::wstring> g_texrep_index;
static int g_texrep_state = 0;   // 0 unknown, 1 on, 2 off
static HANDLE g_texrep_wake = nullptr;
static std::deque<TexReplaceJob*> g_texrep_todo, g_texrep_done, g_texrep_trash;
static std::atomic<bool> g_texrep_ready{false};
extern "C" unsigned long long g_texrep_applied = 0, g_texrep_rejected = 0;

static bool Nv2aDecodePng(IWICImagingFactory* wic, TexReplaceJob& j) {
    IWICBitmapDecoder* dec = nullptr; IWICBitmapFrameDecode* frame = nullptr; IWICFormatConverter* conv = nullptr;
    bool ok = SUCCEEDED(wic->CreateDecoderFromFilename(j.path.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &dec)) &&
              SUCCEEDED(dec->GetFrame(0, &frame)) && SUCCEEDED(frame->GetSize(&j.w, &j.h)) && j.w && j.h && j.w <= 8192 && j.h <= 8192 &&
              SUCCEEDED(wic->CreateFormatConverter(&conv)) &&
              SUCCEEDED(conv->Initialize(frame, GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom));
    if (ok) { j.bgra.resize(size_t(j.w) * j.h * 4); ok = SUCCEEDED(conv->CopyPixels(nullptr, j.w * 4, UINT(j.bgra.size()), j.bgra.data())); }
    if (conv) conv->Release(); if (frame) frame->Release(); if (dec) dec->Release();
    return ok;
}
// Box-filtered smaller sizes, down to 1x1 (same arithmetic as RC3's render-thread loop).
static void Nv2aBuildMips(TexReplaceJob& j) {
    unsigned w = j.w, h = j.h; const std::vector<uint8_t>* cur = &j.bgra;
    unsigned count = 0; for (unsigned a = w, b = h; a > 1 || b > 1; a = std::max(1u, a / 2), b = std::max(1u, b / 2)) ++count;
    j.mips.resize(count);
    for (auto& next : j.mips) {
        unsigned nw = std::max(1u, w / 2), nh = std::max(1u, h / 2);
        next.resize(size_t(nw) * nh * 4);
        for (unsigned y = 0; y < nh; ++y) {
            const uint8_t* r0 = cur->data() + size_t(std::min(h - 1, 2 * y)) * w * 4; const uint8_t* r1 = cur->data() + size_t(std::min(h - 1, 2 * y + 1)) * w * 4;
            uint8_t* o = next.data() + size_t(y) * nw * 4;
            for (unsigned x = 0; x < nw; ++x) {
                const unsigned x0 = std::min(w - 1, 2 * x) * 4, x1 = std::min(w - 1, 2 * x + 1) * 4;
                for (unsigned c = 0; c < 4; ++c) *o++ = uint8_t((r0[x0 + c] + r0[x1 + c] + r1[x0 + c] + r1[x1 + c] + 2) / 4);
            }
        }
        w = nw; h = nh; cur = &next;
    }
}
static size_t Nv2aTexJobBytes(const TexReplaceJob& j) { size_t n = j.bgra.size(); for (auto& m : j.mips) n += m.size(); return n; }
static DWORD WINAPI Nv2aTexReplaceWorker(void*) {
    if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED))) Nv2aGlUnknown("texture replacement: COM initialisation failed");
    IWICImagingFactory* wic = nullptr;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic)))) Nv2aGlUnknown("texture replacement: WIC is unavailable");
    for (;;) {
        WaitForSingleObject(g_texrep_wake, INFINITE);
        for (;;) {
            std::deque<TexReplaceJob*> trash;
            EnterCriticalSection(&g_texrep_lock); trash.swap(g_texrep_trash); LeaveCriticalSection(&g_texrep_lock);
            for (TexReplaceJob* used : trash) delete used;   // freeing megabytes takes time too
            trash.clear();
            if (Nv2aSmoothTextures() && g_texrep_ready_bytes.load() > kTexReadyLimit) { Sleep(2); continue; }
            EnterCriticalSection(&g_texrep_lock);
            if (g_texrep_todo.empty()) { LeaveCriticalSection(&g_texrep_lock); break; }
            TexReplaceJob* j = g_texrep_todo.front(); g_texrep_todo.pop_front();
            LeaveCriticalSection(&g_texrep_lock);
            if (j->lookup) {
                j->hash = Nv2aTexturePackHash(j->shape, j->raw.data(), j->palette.empty() ? nullptr : j->palette.data(), j->palette.size());
                std::vector<uint8_t>().swap(j->raw);
                auto it = g_texrep_index.find(j->hash);   // never changes after start-up
                if (it == g_texrep_index.end()) j->none = true; else j->path = it->second;
            }
            j->ok = !j->none && Nv2aDecodePng(wic, *j);
            if (j->none) {}
            else if (j->ok) {
                unsigned k = j->w / j->w0;
                if (k < 1 || k > 8 || j->w != j->w0 * k || j->h != j->h0 * k) {
                    j->ok = false;
                    static int warned = 0;
                    if (warned++ < 20) Nv2aGlLog("texture replacement %ls is %ux%u; it must be %ux%u times a whole number (1-8), ignored", NameOnly(j->path), j->w, j->h, j->w0, j->h0);
                }
            } else { static int warned = 0; if (warned++ < 20) Nv2aGlLog("texture replacement %ls could not be read as an image, ignored", NameOnly(j->path)); }
            if (!j->ok) { j->bgra.clear(); j->bgra.shrink_to_fit(); }
            else if (Nv2aSmoothTextures()) {
                if (j->levels > 1 && !j->linear) Nv2aBuildMips(*j);
                const size_t bytes = Nv2aTexJobBytes(*j);
                if (g_texstage_ptr && bytes <= kTexStageBytes / 2) {
                    for (;;) {
                        EnterCriticalSection(&g_texrep_lock); j->stage = Nv2aTexStageTake(bytes); LeaveCriticalSection(&g_texrep_lock);
                        if (j->stage) break;
                        g_texstage_full = true; Sleep(2);
                    }
                    if (Nv2aStagingAudit()) { j->check = Nv2aStagingHash(1469598103934665603ull, j->bgra.data(), j->bgra.size()); for (auto& m : j->mips) j->check = Nv2aStagingHash(j->check, m.data(), m.size()); }
                    uint8_t* to = g_texstage_ptr + j->stage->offset;
                    memcpy(to, j->bgra.data(), j->bgra.size()); to += j->bgra.size(); std::vector<uint8_t>().swap(j->bgra);
                    for (auto& m : j->mips) { memcpy(to, m.data(), m.size()); to += m.size(); std::vector<uint8_t>().swap(m); }   // the count of sizes stays
                } else g_texrep_ready_bytes += bytes;
            }
            EnterCriticalSection(&g_texrep_lock); g_texrep_done.push_back(j); LeaveCriticalSection(&g_texrep_lock);
            g_texrep_ready.store(true, std::memory_order_release);
        }
    }
}
static unsigned g_texture_reload = 0;   // raised to have every texture loaded again
static bool Nv2aHdTextures() {   // GH_HD_TEXTURES=0: a folder is there, but starts switched off
    static const bool start = GetEnvironmentVariableW(L"GH_TEXTURE_REPLACE", nullptr, 0) && ![] { const char* v = getenv("GH_HD_TEXTURES"); return v && *v == '0'; }();
    return live::Now(live::HdTextures, start) != 0;
}
static bool Nv2aTexReplaceEnabled() {
    if (!Nv2aHdTextures()) return false;
    if (g_texrep_state) return g_texrep_state == 1;
    g_texrep_state = 2;
    wchar_t dir[MAX_PATH] = {};
    DWORD n = GetEnvironmentVariableW(L"GH_TEXTURE_REPLACE", dir, MAX_PATH);
    if (!n || n >= MAX_PATH) return false;
    std::wstring base = dir;
    WIN32_FIND_DATAW fd; HANDLE h = FindFirstFileW((base + L"\\*.png").c_str(), &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
            uint64_t hash = 0; int digits = 0;
            for (; digits < 16 && fd.cFileName[digits]; ++digits) {
                wchar_t c = fd.cFileName[digits]; unsigned v;
                if (c >= L'0' && c <= L'9') v = c - L'0'; else if (c >= L'a' && c <= L'f') v = c - L'a' + 10; else if (c >= L'A' && c <= L'F') v = c - L'A' + 10; else break;
                hash = (hash << 4) | v;
            }
            if (digits == 16) g_texrep_index[hash] = base + L"\\" + fd.cFileName;
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    Nv2aGlLog("texture replacement: %zu replacement images indexed", g_texrep_index.size());
    if (g_texrep_index.empty()) return false;
    InitializeCriticalSection(&g_texrep_lock);
    g_texrep_wake = CreateSemaphoreW(nullptr, 0, 0x7FFFFFFF, nullptr);
    if (Nv2aSmoothTextures()) Nv2aTexStageInit();
    if (!g_texrep_wake || !Nv2aStartHelperThread(Nv2aTexReplaceWorker)) Nv2aGlUnknown("texture replacement thread cannot start");
    // Two more workers when the PC has the cores, so images arrive sooner.
    SYSTEM_INFO si; GetSystemInfo(&si);
    if (Nv2aSmoothTextures() && si.dwNumberOfProcessors >= 8) for (int i = 0; i < 2; ++i) if (!Nv2aStartHelperThread(Nv2aTexReplaceWorker)) Nv2aGlUnknown("texture replacement thread cannot start");
    g_texrep_state = 1;
    return true;
}
// The graphics driver keeps a copy of every texture in this process, which has
// only 4 GB of addresses, and the cache used to let go of nothing until it held
// 4096 textures. HD images of rooms long left filled the lower half. Now twice a
// second: a texture whose memory the title has since written to is released once
// it has gone unused for two seconds (it could only ever be loaded anew), and
// above the budget the longest unused ones go too, after twenty seconds.
// GH_RC3_TEXTURE_KEEP=1 restores keeping everything.
static const size_t kTexBudget = size_t(384) << 20;
template <class Cache> static void Nv2aTextureSweep(Cache& cache, size_t& count, uint8_t* vram) {
    static const bool keep = Nv2aRc3Flag("GH_RC3_TEXTURE_KEEP");
    static DWORD last = GetTickCount(), told = last; static unsigned long long outdated = 0, unused = 0; static size_t most = 0; static double worst = 0;
    const DWORD now = GetTickCount();
    if (now - last < 500) return;
    last = now; most = std::max(most, g_texrep_live_bytes);
    LARGE_INTEGER fq, t0, t1; QueryPerformanceFrequency(&fq); QueryPerformanceCounter(&t0);
    struct Old { DWORD age; uint64_t key; TextureBinding* binding; };
    static std::vector<Old> old; old.clear(); unsigned freed = 0; const unsigned limit = keep ? 0 : 48;   // a few at a time: releasing costs a little as well
    for (auto it = cache.begin(); it != cache.end() && freed < limit;) {
        auto& list = it->second;
        for (size_t i = 0; i < list.size() && freed < limit;) {
            auto& c = list[i]; const DWORD age = now - c.last_use; bool gone = false;
            if (age > 2000 && c.binding->refcnt == 1) {   // neither bound nor waiting for its HD image
                gone = Nv2aGlRangeGeneration(uint32_t(c.data - vram), uint32_t(c.length)) > c.gen ||
                    (c.palette && Nv2aGlRangeGeneration(uint32_t(c.palette - vram), uint32_t(c.palette_bytes)) > c.gen);
                if (!gone && age > 20000 && c.binding->hd_bytes) old.push_back({age, it->first, c.binding});
            }
            if (gone) { texture_binding_destroy(c.binding); --count; ++freed; ++outdated; list.erase(list.begin() + i); } else ++i;
        }
        if (list.empty()) it = cache.erase(it); else ++it;
    }
    if (g_texrep_live_bytes > kTexBudget && freed < limit) {
        std::sort(old.begin(), old.end(), [](const Old& a, const Old& b) { return a.age > b.age; });
        for (const Old& o : old) {
            if (g_texrep_live_bytes <= kTexBudget || freed >= limit) break;
            auto it = cache.find(o.key); if (it == cache.end()) continue;
            for (size_t i = 0; i < it->second.size(); ++i) if (it->second[i].binding == o.binding) {
                texture_binding_destroy(o.binding); --count; ++freed; ++unused; it->second.erase(it->second.begin() + i); break;
            }
        }
    }
    QueryPerformanceCounter(&t1); worst = std::max(worst, (t1.QuadPart - t0.QuadPart) * 1000.0 / fq.QuadPart);
    if (now - told > 15000) { told = now; Nv2aGlLog("texture cache: %zu textures, HD images %zu MiB (most %zu); released %llu outdated, %llu long unused; longest sweep %.2f ms", count, g_texrep_live_bytes >> 20, most >> 20, outdated, unused, worst); }
}
// Called right after generate_texture uploaded `binding`.
static void Nv2aTextureReplaceRequest(const TextureShape& s, TextureBinding* binding, const uint8_t* data, const uint8_t* palette, size_t palette_bytes) {
    if (!Nv2aTexReplaceEnabled()) return;
    if (s.cubemap || s.dimensionality != 2 || binding->gl_target != GL_TEXTURE_2D || s.min_mipmap_level != 0) return;
    if (Nv2aSmoothTextures()) {
        SlowScope slow(kSlowPackHash);
        const ColorFormatInfo& cf = kelvin_color_format_map[s.color_format];
        const size_t bytes = cf.encoding == compressed ? size_t((s.width + 3) / 4) * ((s.height + 3) / 4) * (cf.gl_internal_format == GL_COMPRESSED_RGBA_S3TC_DXT1_EXT ? 8 : 16)
            : cf.encoding == linear ? size_t(s.height - 1) * s.pitch + size_t(s.width) * cf.bytes_per_pixel : size_t(s.width) * s.height * cf.bytes_per_pixel;
        auto* j = new TexReplaceJob{0, std::wstring(), binding, s.width, s.height, s.levels, cf.encoding == linear};
        j->lookup = true; j->shape = s; j->raw.assign(data, data + bytes);
        if (palette && palette_bytes) j->palette.assign(palette, palette + palette_bytes);
        binding->refcnt++;
        EnterCriticalSection(&g_texrep_lock); g_texrep_todo.push_back(j); LeaveCriticalSection(&g_texrep_lock);
        ReleaseSemaphore(g_texrep_wake, 1, nullptr);
        return;
    }
    uint64_t pack_hash; { SlowScope slow(kSlowPackHash); pack_hash = Nv2aTexturePackHash(s, data, palette, palette_bytes); }
    auto it = g_texrep_index.find(pack_hash);
    if (it == g_texrep_index.end()) return;
    const ColorFormatInfo& f = kelvin_color_format_map[s.color_format];
    auto* j = new TexReplaceJob{it->first, it->second, binding, s.width, s.height, s.levels, f.encoding == linear};
    binding->refcnt++;   // kept alive until the job is applied or dropped (Nv2aTextureReplacePoll)
    EnterCriticalSection(&g_texrep_lock); g_texrep_todo.push_back(j); LeaveCriticalSection(&g_texrep_lock);
    ReleaseSemaphore(g_texrep_wake, 1, nullptr);
}
// The bound texture, read back and compared (GH_STAGING_AUDIT).
static void Nv2aStagingCompare(uint64_t want, unsigned aw, unsigned ah, size_t smaller, const std::wstring& path) {
    static unsigned long long good = 0, bad = 0;
    uint64_t h64 = 1469598103934665603ull; std::vector<uint8_t> back;
    const GLenum err = glGetError(); GLint pack = 0; glGetIntegerv(GL_PIXEL_PACK_BUFFER_BINDING, &pack); glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
    for (size_t l = 0; l <= smaller; ++l) {
        back.assign(size_t(aw) * ah * 4, 0); glGetTexImage(GL_TEXTURE_2D, GLint(l), GL_BGRA, GL_UNSIGNED_BYTE, back.data());
        h64 = Nv2aStagingHash(h64, back.data(), back.size()); aw = std::max(1u, aw / 2); ah = std::max(1u, ah / 2);
    }
    glBindBuffer(GL_PIXEL_PACK_BUFFER, pack);
    if (h64 == want && !err) ++good; else { ++bad; Nv2aGlLog("staging audit: %ls DIFFERS (GL %#x)", NameOnly(path), err); }
    if ((good + bad) % 250 == 0) Nv2aGlLog("staging audit: %llu images equal, %llu different", good, bad);
}
struct StagingLate { TextureBinding* b; uint64_t check; unsigned w, h; size_t smaller; unsigned long long epoch; std::wstring path; };
static std::deque<StagingLate> g_staging_late;
static void Nv2aStagingLateCheck() {
    while (!g_staging_late.empty() && g_nv2a_present_epoch - g_staging_late.front().epoch >= 50) {
        StagingLate& l = g_staging_late.front(); Nv2aForeignBindTexture(GL_TEXTURE_2D, l.b->gl_texture);
        Nv2aStagingCompare(l.check, l.w, l.h, l.smaller, l.path); texture_binding_destroy(l.b); g_staging_late.pop_front();
    }
}
// The smooth counterpart of Nv2aTextureReplacePoll below.
static void Nv2aTextureRefill() {
    static unsigned long long frame = ~0ull; static double spent = 0; static size_t sent_bytes = 0;
    if (frame != g_nv2a_present_epoch) { frame = g_nv2a_present_epoch; spent = 0; sent_bytes = 0; }
    if (g_texstage_full.load(std::memory_order_relaxed)) Nv2aTexStageReap();
    if (!g_staging_late.empty()) Nv2aStagingLateCheck();
    if (spent >= kTexRefillBudgetMs || sent_bytes >= kTexRefillBudgetBytes || !g_texrep_ready.load(std::memory_order_acquire)) return;
    SlowScope slow(kSlowRefill);
    LARGE_INTEGER fq, t0, t; QueryPerformanceFrequency(&fq); QueryPerformanceCounter(&t0);
    const double before = spent;
    static const bool own = getenv("GH_TEXTURE_FENCES") != nullptr;
    while (spent < kTexRefillBudgetMs && sent_bytes < kTexRefillBudgetBytes) {
        EnterCriticalSection(&g_texrep_lock);
        TexReplaceJob* j = nullptr;
        if (g_texrep_done.empty()) g_texrep_ready.store(false, std::memory_order_relaxed);
        else { j = g_texrep_done.front(); g_texrep_done.pop_front(); }
        LeaveCriticalSection(&g_texrep_lock);
        if (!j) break;
        TextureBinding* b = j->binding;
        if (j->ok && !j->stage) g_texrep_ready_bytes -= Nv2aTexJobBytes(*j);
        const unsigned tw = j->w, th = j->h; const size_t tm = j->mips.size();
        bool sent = false; LARGE_INTEGER u0; QueryPerformanceCounter(&u0);
        if (j->ok && b->refcnt > 1) {   // still referenced besides this job
            Nv2aForeignBindTexture(GL_TEXTURE_2D, b->gl_texture);
            static const GLint identity[4] = {GL_RED, GL_GREEN, GL_BLUE, GL_ALPHA};
            glTexParameteriv(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_RGBA, identity);
            // Every upload on this thread leaves the unpack state at these defaults;
            // setting them again costs nothing, asking for them would wait.
            glBindBuffer(GL_PIXEL_UNPACK_BUFFER, j->stage ? g_texstage_buffer : 0); glPixelStorei(GL_UNPACK_ALIGNMENT, 4); glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
            size_t at = j->stage ? j->stage->offset : 0;
            // Storage reserved at once and the card's own pixel layout (the same bytes):
            // with the ordinary calls the driver read the buffer back on the CPU, up to 98 ms.
            if (j->stage) {
                glTexStorage2D(GL_TEXTURE_2D, GLsizei(j->mips.size() + 1), GL_RGBA8, j->w, j->h);
                glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, j->w, j->h, GL_BGRA, GL_UNSIGNED_INT_8_8_8_8_REV, (const void*)at);
            } else glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, j->w, j->h, 0, GL_BGRA, GL_UNSIGNED_BYTE, j->bgra.data());
            unsigned w = j->w, h = j->h; at += size_t(w) * h * 4;
            for (size_t l = 0; l < j->mips.size(); ++l) {
                w = std::max(1u, w / 2); h = std::max(1u, h / 2);
                if (j->stage) glTexSubImage2D(GL_TEXTURE_2D, GLint(l + 1), 0, 0, w, h, GL_BGRA, GL_UNSIGNED_INT_8_8_8_8_REV, (const void*)at);
                else glTexImage2D(GL_TEXTURE_2D, GLint(l + 1), GL_RGBA8, w, h, 0, GL_BGRA, GL_UNSIGNED_BYTE, j->mips[l].data());
                at += size_t(w) * h * 4;
            }
            if (j->stage) { 
                glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0); sent = true; sent_bytes += j->stage->size;
                if (own || !g_frame_marked) j->stage->fence = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0); else j->stage->mark = g_frame_marked + 1;
            }
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_BASE_LEVEL, 0);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, GLint(j->mips.size()));
            if (j->stage && Nv2aStagingLate()) { b->refcnt++; g_staging_late.push_back({b, j->check, j->w, j->h, j->mips.size(), g_nv2a_present_epoch, j->path}); }
            else if (j->stage && Nv2aStagingAudit()) Nv2aStagingCompare(j->check, j->w, j->h, j->mips.size(), j->path);
            Nv2aTexLive(b, *j);
            if (j->linear) b->scale = j->w / j->w0;   // guest texel coordinates (texScale)
            if (Nv2aGlDebugChecks()) { GLenum e = glGetError(); if (e != GL_NO_ERROR) Nv2aGlUnknown("texture replacement upload failed (GL %#x, %ux%u)", e, j->w, j->h); }
            if (++g_texrep_applied <= 3 || g_texrep_applied % 500 == 0) Nv2aGlLog("texture replacement: %llu applied (%ls, %ux%u)", g_texrep_applied, NameOnly(j->path), j->w, j->h);
        } else if (!j->ok && !j->none) ++g_texrep_rejected;
        if (j->stage) { EnterCriticalSection(&g_texrep_lock); j->stage->state = sent ? TexStage::Sent : TexStage::Free; LeaveCriticalSection(&g_texrep_lock); }
        texture_binding_destroy(b);   // the job's reference
        const bool big = !j->bgra.empty();
        if (big) { EnterCriticalSection(&g_texrep_lock); g_texrep_trash.push_back(j); LeaveCriticalSection(&g_texrep_lock); ReleaseSemaphore(g_texrep_wake, 1, nullptr); }
        else delete j;
        QueryPerformanceCounter(&t); spent = before + (t.QuadPart - t0.QuadPart) * 1000.0 / fq.QuadPart;
        { const double ms = (t.QuadPart - u0.QuadPart) * 1000.0 / fq.QuadPart; ++g_texrep_uploads; g_texrep_ms += ms; if (ms > g_texrep_worst) g_texrep_worst = ms;
          static unsigned lines = 0; if (ms > 3 && lines < 40) { ++lines; Nv2aGlLog("HD texture hand-over took %.1f ms (%ux%u, %zu smaller sizes, %s), frame %llu", ms, tw, th, tm, sent ? "staged" : "direct", g_nv2a_present_epoch); } }
    }
}
// GPU thread, before binding textures for a draw: refill textures whose replacement is decoded.
static void Nv2aTextureReplacePoll() {
    if (!g_texrep_ready.load(std::memory_order_acquire)) return;
    std::deque<TexReplaceJob*> done;
    EnterCriticalSection(&g_texrep_lock); done.swap(g_texrep_done); g_texrep_ready.store(false, std::memory_order_relaxed); LeaveCriticalSection(&g_texrep_lock);
    for (TexReplaceJob* j : done) {
        TextureBinding* b = j->binding;
        if (j->ok && b->refcnt > 1) {   // still referenced besides this job
            Nv2aForeignBindTexture(GL_TEXTURE_2D, b->gl_texture);
            static const GLint identity[4] = {GL_RED, GL_GREEN, GL_BLUE, GL_ALPHA};
            glTexParameteriv(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_RGBA, identity);
            GLint ua = 4, ur = 0, ub = 0; glGetIntegerv(GL_UNPACK_ALIGNMENT, &ua); glGetIntegerv(GL_UNPACK_ROW_LENGTH, &ur); glGetIntegerv(GL_PIXEL_UNPACK_BUFFER_BINDING, &ub);
            glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0); glPixelStorei(GL_UNPACK_ALIGNMENT, 4); glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
            // Level 0, then a box-filtered chain built from it when the guest texture had mipmaps.
            unsigned max_level = 0;
            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, j->w, j->h, 0, GL_BGRA, GL_UNSIGNED_BYTE, j->bgra.data());
            if (j->levels > 1 && !j->linear) {
                unsigned w = j->w, h = j->h; std::vector<uint8_t> cur = std::move(j->bgra), next;
                while (w > 1 || h > 1) {
                    unsigned nw = std::max(1u, w / 2), nh = std::max(1u, h / 2);
                    next.assign(size_t(nw) * nh * 4, 0);
                    for (unsigned y = 0; y < nh; ++y) for (unsigned x = 0; x < nw; ++x) for (unsigned c = 0; c < 4; ++c) {
                        unsigned x0 = std::min(w - 1, 2 * x), x1 = std::min(w - 1, 2 * x + 1), y0 = std::min(h - 1, 2 * y), y1 = std::min(h - 1, 2 * y + 1);
                        unsigned sum = cur[(size_t(y0) * w + x0) * 4 + c] + cur[(size_t(y0) * w + x1) * 4 + c] + cur[(size_t(y1) * w + x0) * 4 + c] + cur[(size_t(y1) * w + x1) * 4 + c];
                        next[(size_t(y) * nw + x) * 4 + c] = uint8_t((sum + 2) / 4);
                    }
                    ++max_level; w = nw; h = nh; cur.swap(next);
                    glTexImage2D(GL_TEXTURE_2D, max_level, GL_RGBA8, w, h, 0, GL_BGRA, GL_UNSIGNED_BYTE, cur.data());
                }
            }
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_BASE_LEVEL, 0);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, max_level);
            glPixelStorei(GL_UNPACK_ALIGNMENT, ua); glPixelStorei(GL_UNPACK_ROW_LENGTH, ur); glBindBuffer(GL_PIXEL_UNPACK_BUFFER, ub);
            Nv2aTexLive(b, *j);
            if (j->linear) b->scale = j->w / j->w0;   // guest texel coordinates (texScale)
            GLenum e = glGetError();
            if (e != GL_NO_ERROR) Nv2aGlUnknown("texture replacement upload failed (GL %#x, %ux%u)", e, j->w, j->h);
            if (++g_texrep_applied <= 3 || g_texrep_applied % 500 == 0) Nv2aGlLog("texture replacement: %llu applied (%ls, %ux%u)", g_texrep_applied, NameOnly(j->path), j->w, j->h);
        } else if (!j->ok) ++g_texrep_rejected;
        texture_binding_destroy(b);   // the job's reference
        delete j;
    }
}
