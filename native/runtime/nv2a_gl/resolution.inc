#include <string>
#include <atomic>
// Locally authored host rendering scale. Guest dimensions, pitches, shader
// coordinates and RAM layouts stay in Xbox pixels. Only GL raster storage
// and host presentation grow. Restart the process to change scale.
static unsigned g_render_scale = 1;
extern "C" unsigned Nv2aGlRenderScale() { return g_render_scale; }
static void Nv2aResolutionInit() {
    char value[16] = {};
    DWORD n = GetEnvironmentVariableA("GH_RENDER_SCALE", value, sizeof value);
    if (!n) { g_render_scale = 1; return; }
    // 8, 10 and 12 are supersampling: more than a 4K screen shows, averaged down.
    for (unsigned s : {1u, 2u, 3u, 4u, 5u, 6u, 8u, 10u, 12u})
        if (n < sizeof value && std::to_string(s) == value) { g_render_scale = s; return; }
    Nv2aGlUnknown("GH_RENDER_SCALE must be 1 to 6, 8, 10 or 12 (restart required)");
}

// Experimental compact depth upload. The native Z24S8 words are uploaded once
// and expanded by an unfiltered depth/stencil framebuffer blit. This keeps
// every guest word, including the rows that a later partial clear will not
// touch. An unsupported framebuffer/blit falls back to the existing CPU path.
// Shared local work from Sega commit 12e7596; only the Ghoulies partial-clear upload may call this in production.
static unsigned long long g_gpu_depth_uploads = 0, g_gpu_depth_upload_fallbacks = 0;
static unsigned long long g_compact_depth_eligible = 0;
static bool Nv2aRc3Flag(const char* name) {
    char value[8]={};
    return GetEnvironmentVariableA(name,value,sizeof value)==1 && value[0]=='1';
}
static bool Nv2aCompactDepthEnabled() {
    static const bool enabled = Nv2aRc3Flag("GH_RC3_COMPACT_DEPTH");
    return enabled;
}
static bool Nv2aCompactDepthProfile() {
    static const bool enabled = Nv2aRc3Flag("GH_RC3_DEPTH_PROFILE");
    return enabled;
}
#ifdef NV2A_SYNTHETIC_TEST
static bool g_force_gpu_depth_upload_failure = false;
#endif
static bool Nv2aGpuDepthSurfaceImage(unsigned w, unsigned h, const uint8_t* data) {
    struct Scratch { GLuint tex=0, fb[2]={0,0}; unsigned w=0,h=0; bool unsupported=false; };
    static thread_local Scratch scratch;
    if (scratch.unsupported || !data || g_render_scale <= 1) return false;
    GLint target=0, read=0, draw=0, pbo=0, row=0, align=0, skip_rows=0, skip_pixels=0, swap=0;
    glGetIntegerv(GL_TEXTURE_BINDING_2D,&target);
    if (!target) return false;
    glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING,&read); glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING,&draw);
    glGetIntegerv(GL_PIXEL_UNPACK_BUFFER_BINDING,&pbo); glGetIntegerv(GL_UNPACK_ROW_LENGTH,&row);
    glGetIntegerv(GL_UNPACK_ALIGNMENT,&align); glGetIntegerv(GL_UNPACK_SKIP_ROWS,&skip_rows);
    glGetIntegerv(GL_UNPACK_SKIP_PIXELS,&skip_pixels); glGetIntegerv(GL_UNPACK_SWAP_BYTES,&swap);
    GLboolean scissor=glIsEnabled(GL_SCISSOR_TEST);
    glBindBuffer(GL_PIXEL_UNPACK_BUFFER,0); glPixelStorei(GL_UNPACK_ROW_LENGTH,0); glPixelStorei(GL_UNPACK_ALIGNMENT,1);
    glPixelStorei(GL_UNPACK_SKIP_ROWS,0); glPixelStorei(GL_UNPACK_SKIP_PIXELS,0); glPixelStorei(GL_UNPACK_SWAP_BYTES,GL_FALSE);
    if (!scratch.tex) {
        glGenTextures(1,&scratch.tex); glGenFramebuffers(2,scratch.fb);
        Nv2aForeignBindTexture(GL_TEXTURE_2D,scratch.tex);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_BASE_LEVEL,0); glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAX_LEVEL,0);
    } else Nv2aForeignBindTexture(GL_TEXTURE_2D,scratch.tex);
    if (scratch.w!=w || scratch.h!=h) {
        glTexImage2D(GL_TEXTURE_2D,0,GL_DEPTH24_STENCIL8,w,h,0,GL_DEPTH_STENCIL,GL_UNSIGNED_INT_24_8,data);
        scratch.w=w; scratch.h=h;
    } else {
        glTexSubImage2D(GL_TEXTURE_2D,0,0,0,w,h,GL_DEPTH_STENCIL,GL_UNSIGNED_INT_24_8,data);
    }
    Nv2aForeignBindTexture(GL_TEXTURE_2D,(GLuint)target);
    glTexImage2D(GL_TEXTURE_2D,0,GL_DEPTH24_STENCIL8,w*g_render_scale,h*g_render_scale,0,GL_DEPTH_STENCIL,GL_UNSIGNED_INT_24_8,nullptr);
    if (scissor) glDisable(GL_SCISSOR_TEST);
    glBindFramebuffer(GL_READ_FRAMEBUFFER,scratch.fb[0]);
    glFramebufferTexture2D(GL_READ_FRAMEBUFFER,GL_DEPTH_STENCIL_ATTACHMENT,GL_TEXTURE_2D,scratch.tex,0); glReadBuffer(GL_NONE);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER,scratch.fb[1]);
    glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER,GL_DEPTH_STENCIL_ATTACHMENT,GL_TEXTURE_2D,(GLuint)target,0); glDrawBuffer(GL_NONE);
    GLenum rs=glCheckFramebufferStatus(GL_READ_FRAMEBUFFER), ds=glCheckFramebufferStatus(GL_DRAW_FRAMEBUFFER);
#ifdef NV2A_SYNTHETIC_TEST
    if (g_force_gpu_depth_upload_failure) rs=GL_FRAMEBUFFER_UNSUPPORTED;
#endif
    if (rs==GL_FRAMEBUFFER_COMPLETE && ds==GL_FRAMEBUFFER_COMPLETE)
        glBlitFramebuffer(0,0,w,h,0,0,w*g_render_scale,h*g_render_scale,GL_DEPTH_BUFFER_BIT|GL_STENCIL_BUFFER_BIT,GL_NEAREST);
    GLenum error=glGetError();
    glFramebufferTexture2D(GL_READ_FRAMEBUFFER,GL_DEPTH_STENCIL_ATTACHMENT,GL_TEXTURE_2D,0,0);
    glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER,GL_DEPTH_STENCIL_ATTACHMENT,GL_TEXTURE_2D,0,0);
    glBindFramebuffer(GL_READ_FRAMEBUFFER,(GLuint)read); glBindFramebuffer(GL_DRAW_FRAMEBUFFER,(GLuint)draw);
    if (scissor) glEnable(GL_SCISSOR_TEST);
    glPixelStorei(GL_UNPACK_ROW_LENGTH,row); glPixelStorei(GL_UNPACK_ALIGNMENT,align);
    glPixelStorei(GL_UNPACK_SKIP_ROWS,skip_rows); glPixelStorei(GL_UNPACK_SKIP_PIXELS,skip_pixels); glPixelStorei(GL_UNPACK_SWAP_BYTES,swap);
    glBindBuffer(GL_PIXEL_UNPACK_BUFFER,(GLuint)pbo);
    GLenum restore_error=glGetError();
    if (restore_error!=GL_NO_ERROR) Nv2aGlUnknown("compact depth upload GL state restore error %#x",restore_error);
    if (error!=GL_NO_ERROR || rs!=GL_FRAMEBUFFER_COMPLETE || ds!=GL_FRAMEBUFFER_COMPLETE) {
        scratch.unsupported=true; ++g_gpu_depth_upload_fallbacks;
        Nv2aGlLog("compact depth upload unavailable; using CPU fallback (GL %#x/%#x, FBO %#x/%#x)",error,restore_error,rs,ds);
        return false;
    }
    ++g_gpu_depth_uploads;
    return true;
}

static void Nv2aSurfaceImage(GLint internal, unsigned w, unsigned h, GLenum format, GLenum type,
                             unsigned bpp, const uint8_t* data) {
    if (g_render_scale == 1) { glTexImage2D(GL_TEXTURE_2D, 0, internal, w, h, 0, format, type, data); return; }
    // Uploads are rare and must reproduce the guest texels exactly, including
    // packed depth/stencil. Replication avoids filtering depth or alpha.
    // Build each scaled row once, then duplicate it (the per-texel memcpy
    // version cost tens of ms per 640x480 upload at 3x).
    const unsigned s = g_render_scale;
    const size_t row_bytes = size_t(w) * s * bpp;
    std::vector<uint8_t> expanded(row_bytes * h * s);
    for (unsigned y = 0; y < h; ++y) {
        uint8_t* out = expanded.data() + size_t(y) * s * row_bytes;
        const uint8_t* in = data + size_t(y) * w * bpp;
        if (bpp == 4) {
            uint32_t* o = reinterpret_cast<uint32_t*>(out);
            for (unsigned x = 0; x < w; ++x) { uint32_t v; memcpy(&v, in + size_t(x) * 4, 4); for (unsigned k = 0; k < s; ++k) *o++ = v; }
        } else {
            for (unsigned x = 0; x < w; ++x) for (unsigned k = 0; k < s; ++k) memcpy(out + (size_t(x) * s + k) * bpp, in + size_t(x) * bpp, bpp);
        }
        for (unsigned k = 1; k < s; ++k) memcpy(out + k * row_bytes, out, row_bytes);
    }
    glTexImage2D(GL_TEXTURE_2D, 0, internal, w * g_render_scale, h * g_render_scale, 0, format, type, expanded.data());
}

// Resolve into the original format/size before guest visibility. Each GL
// context owns its FBOs (the download worker uses a shared second context).
// NEAREST also supports integer packed depth/stencil without inventing values.
static void Nv2aReadSurface(GLuint tex, unsigned w, unsigned h, GLenum format, GLenum type,
                            unsigned bpp, void* pixels) {
    GLuint source = tex;
    if (g_render_scale > 1) {
        GLint old_tex, read, draw;
        glGetIntegerv(GL_TEXTURE_BINDING_2D, &old_tex);
        glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &read); glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &draw);
        Nv2aForeignBindTexture(GL_TEXTURE_2D, tex);
        GLint internal = 0; glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_INTERNAL_FORMAT, &internal);
        bool depth = format == GL_DEPTH_COMPONENT || format == GL_DEPTH_STENCIL;
        GLenum attachment = format == GL_DEPTH_STENCIL ? GL_DEPTH_STENCIL_ATTACHMENT : depth ? GL_DEPTH_ATTACHMENT : GL_COLOR_ATTACHMENT0;
        GLbitfield mask = depth ? GL_DEPTH_BUFFER_BIT : GL_COLOR_BUFFER_BIT;
        if (format == GL_DEPTH_STENCIL) mask |= GL_STENCIL_BUFFER_BIT;
        struct Resolve { unsigned w, h; GLint internal; GLuint texture, fb[2]; };
        static thread_local std::vector<Resolve> cache;
        Resolve* r = nullptr;
        for (auto& c : cache) if (c.w == w && c.h == h && c.internal == internal) r = &c;
        if (!r) {
            if (cache.size() >= 64) Nv2aGlUnknown("more than 64 surface resolve shapes");
            Resolve c{w, h, internal, 0, {0, 0}};
            glGenTextures(1, &c.texture); Nv2aForeignBindTexture(GL_TEXTURE_2D, c.texture);
            glTexImage2D(GL_TEXTURE_2D, 0, internal, w, h, 0, format, type, nullptr);
            glGenFramebuffers(2, c.fb);
            cache.push_back(c); r = &cache.back();
        }
        GLboolean scissor = glIsEnabled(GL_SCISSOR_TEST); if (scissor) glDisable(GL_SCISSOR_TEST);
        glBindFramebuffer(GL_READ_FRAMEBUFFER, r->fb[0]);
        glFramebufferTexture2D(GL_READ_FRAMEBUFFER, attachment, GL_TEXTURE_2D, tex, 0);
        glReadBuffer(depth ? GL_NONE : GL_COLOR_ATTACHMENT0);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, r->fb[1]);
        glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, attachment, GL_TEXTURE_2D, r->texture, 0);
        glDrawBuffer(depth ? GL_NONE : GL_COLOR_ATTACHMENT0);
        if (glCheckFramebufferStatus(GL_READ_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE ||
            glCheckFramebufferStatus(GL_DRAW_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
            Nv2aGlUnknown("incomplete framebuffer resolving scaled surface");
        glBlitFramebuffer(0, 0, w * g_render_scale, h * g_render_scale, 0, 0, w, h, mask, GL_NEAREST);
        glFramebufferTexture2D(GL_READ_FRAMEBUFFER, attachment, GL_TEXTURE_2D, 0, 0);
        glBindFramebuffer(GL_READ_FRAMEBUFFER, read); glBindFramebuffer(GL_DRAW_FRAMEBUFFER, draw);
        if (scissor) glEnable(GL_SCISSOR_TEST);
        Nv2aForeignBindTexture(GL_TEXTURE_2D, old_tex);
        source = r->texture;
    }
    glGetTextureSubImage(source, 0, 0, 0, 0, w, h, 1, format, type, GLsizei(size_t(w) * h * bpp), pixels);
}

// A scan-out may already have been downloaded in synchronous mode. Retain
// its GL texture identity while it exists, and reject it after guest writes.
struct ScaledScanout { GLuint tex; uint32_t addr, w, h, pitch; uint64_t gen, authored_content, draw_serial; };
static std::vector<ScaledScanout> g_scaled_scanouts;
static void Nv2aRememberScanout(GLuint tex, uint32_t addr, uint32_t w, uint32_t h, uint32_t pitch, uint64_t gen, uint64_t draw_serial=0) {
    if (g_render_scale == 1 || w != 640 || h != 480 || pitch != 2560) return;
    for (auto& s : g_scaled_scanouts) if (s.tex == tex) {
        // Content identity belongs to presentation, even without the developer rate-log flag.
        const auto content = draw_serial && (s.addr!=addr || s.draw_serial!=draw_serial)?
            ++rateprobe::contentSerial:s.authored_content;
        s = {tex, addr, w, h, pitch, gen,content,draw_serial}; return;
    }
    g_scaled_scanouts.push_back({tex, addr, w, h, pitch, gen,
        draw_serial?++rateprobe::contentSerial:0,draw_serial});
}
static void Nv2aForgetScanout(GLuint tex) {
    for (size_t i = 0; i < g_scaled_scanouts.size();)
        if (g_scaled_scanouts[i].tex == tex) g_scaled_scanouts.erase(g_scaled_scanouts.begin() + i); else ++i;
}
// Returns bottom-up BGRA. False means the scan-out is CPU supplied (e.g. a
// movie/upload), so its actual native pixels must be presented instead.
extern "C" bool Nv2aGlReadScaledScanout(uint32_t addr, uint32_t pitch, uint32_t* pixels) {
    if (g_render_scale == 1) return false;
    Nv2aGlHarvestRange(addr, pitch * 480);
    for (auto& s : g_scaled_scanouts) if (s.addr == addr && s.pitch == pitch &&
        Nv2aGlRangeGeneration(addr, pitch * 480) <= s.gen) {
        GLint align, row, pbo; glGetIntegerv(GL_PACK_ALIGNMENT, &align); glGetIntegerv(GL_PACK_ROW_LENGTH, &row);
        glGetIntegerv(GL_PIXEL_PACK_BUFFER_BINDING, &pbo);
        glBindBuffer(GL_PIXEL_PACK_BUFFER, 0); glPixelStorei(GL_PACK_ALIGNMENT, 1); glPixelStorei(GL_PACK_ROW_LENGTH, 0);
        unsigned w = 640 * g_render_scale, h = 480 * g_render_scale;
        glGetTextureSubImage(s.tex, 0, 0, 0, 0, w, h, 1, GL_BGRA, GL_UNSIGNED_BYTE, w * h * 4, pixels);
        GLenum error = glGetError();
        glPixelStorei(GL_PACK_ALIGNMENT, align); glPixelStorei(GL_PACK_ROW_LENGTH, row); glBindBuffer(GL_PIXEL_PACK_BUFFER, pbo);
        if (error != GL_NO_ERROR) Nv2aGlUnknown("scaled scan-out read failed (GL %#x)", error);
        return true;
    }
    return false;
}

// ---- Asynchronous high-resolution presentation ----
// At each flip the GPU thread copies the scan-out (rows flipped to top-down)
// into one of two present textures and fences it; a presenter thread with its
// own shared context waits for the fence and reads the pixels back. The GPU
// thread no longer waits for the host GPU to finish the frame nor for an
// 11 MiB read at every flip (~3 ms of each 33 ms frame at 3x). A frame is
// dropped from the display only if the presenter is still busy with two.
extern HDC g_gl_present_dc; extern HGLRC g_gl_present_rc;
typedef void (*Nv2aPresentSink)(const uint32_t* top_down, unsigned w, unsigned h, const pace::Transfer&);

// ---- Bloom only on 3D world frames (GH_BLOOM) ----
// Bloom suits the game world but smears the menus and the storybook pages
// (comic panels and character dialog), which are bright flat artwork. Both
// kinds of frame are drawn as depth-tested geometry, so they are told apart
// by what they draw into the scan-out surface: the world is mostly
// depth-writing geometry with mipmapped textures (hundreds of such draws a
// frame in measured gameplay), while menu and storybook art uses
// single-level textures (0-3 such draws a frame). The guest-visible surface
// is never changed. GH_BLOOM_WHOLE_FRAME=1 blooms every frame (A/B).
struct SceneTrack { GLuint src = 0; unsigned world = 0, view = 0, solid = 0, age = 0; bool done = false; int last_mode = 0; };
static SceneTrack g_scene_tracks[8];
static unsigned g_scene_clock = 0;
static const unsigned kSceneWorldDraws = 24;
// Close to a wall most of a room is out of view and few such draws are left (17
// measured in the wood shed). A room begins at 12 and lasts until fewer than 6.
static const unsigned kRoomBegins = 12, kRoomLasts = 6;
static bool Nv2aRoomFew() {   // GH_LEGACY_ROOM_TEST=1: always 24, as before
    static const bool on = getenv("GH_LEGACY_ROOM_TEST") == nullptr; return on;
}
static unsigned Nv2aRoomNeeds(bool was_room) { return !Nv2aRoomFew() ? kSceneWorldDraws : was_room ? kRoomLasts : kRoomBegins; }
// The pictures shown last. Helper pictures (candlelight, mirrors) are never among them.
static GLuint g_shown_tex[4] = {};
static void Nv2aShown(GLuint tex) {
    static unsigned at = 0;
    for (GLuint t : g_shown_tex) if (t == tex) return;
    g_shown_tex[at++ % 4] = tex;
}
static bool Nv2aWasShown(GLuint tex) { for (GLuint t : g_shown_tex) if (t && t == tex) return true; return false; }
extern "C" unsigned long long g_scene_frames[3] = {};
static int Nv2aSceneMode() {   // 0 off, 1 classify frames, 2 every frame
    static const int mode = [] { char v[8] = {}; DWORD n = GetEnvironmentVariableA("GH_BLOOM", v, sizeof v);
        return n && n < sizeof v && atoi(v) > 0 ? 1 : 0; }();
    static const int kind = getenv("GH_BLOOM_WHOLE_FRAME") ? 2 : 1;
    return g_render_scale > 1 && (mode || live::touched.load(std::memory_order_relaxed)) ? kind : 0;
}
static SceneTrack* Nv2aSceneFind(GLuint tex, bool create) {
    SceneTrack* oldest = &g_scene_tracks[0];
    for (auto& t : g_scene_tracks) { if (t.src == tex) { t.age = ++g_scene_clock; return &t; } if (t.age < oldest->age) oldest = &t; }
    if (!create) return nullptr;
    *oldest = SceneTrack{}; oldest->src = tex; oldest->age = ++g_scene_clock;
    return oldest;
}
// Called for each draw into a linear colour surface.
static void Nv2aSceneDraw(GLuint tex, bool world_draw, bool solid, bool view) {
    if (!tex || Nv2aSceneMode() != 1) return;
    SceneTrack* t = Nv2aSceneFind(tex, true);
    if (t->done) { t->done = false; t->world = t->view = t->solid = 0; }   // first draw of the next frame
    if (world_draw) ++t->world;
    if (solid) ++t->solid;
    if (view) ++t->view;
}

struct PresentSlot { GLuint tex = 0; unsigned w = 0, h = 0; int scene_mode = 0; pace::Transfer transfer{}; GLsync fence = nullptr, release = nullptr; std::atomic<bool> busy{false}; };
static PresentSlot g_present_slots[2];
static HANDLE g_present_wake = nullptr;
static std::atomic<int> g_present_queued{-1};
static Nv2aPresentSink g_present_sink = nullptr;
extern "C" unsigned long long g_present_async = 0, g_present_dropped = 0;
// Where the graphics card is behind, a finished picture used to be thrown away whenever
// the one before was not on the screen yet: the work was done, but not seen, and the
// frames came unevenly. Now the renderer waits for the presenter. It does not wait while
// the presenter only waits for the monitor: then the game is meant to run faster and the
// newest picture is the one to show. GH_LEGACY_DROPS=1 = before.
static unsigned long long g_present_why[4] = {};   // presenter resting, waited for a slot, waited in vain, not yet taken
static HANDLE g_present_freed = nullptr;
static std::atomic<bool> g_present_resting{false};
#include "present_post.inc"
#include "gh_direct_present.inc"
static PFNGLWAITSYNCPROC DirectServerWait() {
    // Load on either current WGL context before admitting a direct frame.
    static const auto fn=[]{
        PROC p=wglGetProcAddress("glWaitSync");
        if(!p || p==reinterpret_cast<PROC>(1) || p==reinterpret_cast<PROC>(2) ||
           p==reinterpret_cast<PROC>(3) || p==reinterpret_cast<PROC>(-1))p=nullptr;
        return reinterpret_cast<PFNGLWAITSYNCPROC>(p);
    }();
    return fn;
}
// GH_RC3_HANDOFF=1 restores RC3's per-frame driver queries.
static bool Nv2aQuietHandoff() {
    static const bool on = [] { char v[2] = {}; return !(GetEnvironmentVariableA("GH_RC3_HANDOFF", v, sizeof v) == 1 && v[0] == '1') &&
        __glewCreateFramebuffers && __glewNamedFramebufferTexture && __glewBlitNamedFramebuffer; }();
    return on;
}
static DWORD WINAPI Nv2aPresentWorker(void*) {
    if (!wglMakeCurrent(g_gl_present_dc, g_gl_present_rc)) Nv2aGlUnknown("presenter GL context cannot be made current");
    glPixelStorei(GL_PACK_ALIGNMENT, 4); glPixelStorei(GL_PACK_ROW_LENGTH, 0);
    std::vector<uint32_t> pixels;
    GhDirectWindow window;
    for (;;) {
        WaitForSingleObject(g_present_wake, INFINITE);
        int i = g_present_queued.exchange(-1);
        if (i >= 0) SetEvent(g_present_freed);
        const bool repaint=direct::retry_paint.exchange(false,std::memory_order_acq_rel);
        if (i < 0) {
            if(repaint &&
               direct::Active())
                window.Show(0,0,0,{},false);
            continue;
        }
        PresentSlot& s = g_present_slots[i];
        auto transfer=s.transfer; // copy while this consumer owns the slot
        const bool measured=pace::Open() && transfer.queued!=0;
        if(measured) transfer.worker=pace::Qpc();
        GLenum r = glClientWaitSync(s.fence, GL_SYNC_FLUSH_COMMANDS_BIT, 5000000000ull);
        if (r != GL_ALREADY_SIGNALED && r != GL_CONDITION_SATISFIED) Nv2aGlUnknown("present fence wait failed (%#x)", r);
        glDeleteSync(s.fence); s.fence = nullptr;
        if(measured) transfer.fence=pace::Qpc();
        unsigned w = s.w, h = s.h;
        live::world.store(s.scene_mode != 0, std::memory_order_relaxed);
        if (live::shot.load(std::memory_order_acquire) == live::ShotWanted && live::shot_big.load(std::memory_order_relaxed)) {
            unsigned bw = s.w, bh = s.h; g_present_big = true;
            const GLuint big = PresentPostProcess(s.tex, s.w, s.h, &bw, &bh, s.scene_mode); g_present_big = false;
            PresentTakePicture(big, bw, bh);
        }
        GLuint final_tex = PresentPostProcess(s.tex, s.w, s.h, &w, &h, s.scene_mode);
        if (!live::shot_big.load(std::memory_order_relaxed)) PresentTakePicture(final_tex, w, h);   // a big one asked for just now waits for the next frame
        if(measured) transfer.post=pace::Qpc();
        const bool direct_eligible=direct::child.load(std::memory_order_acquire) &&
            (direct::newest.load(std::memory_order_acquire)>>1)<=transfer.epoch;
        const auto wait = direct_eligible ? DirectServerWait() : nullptr;
        if(direct_eligible && !wait)window.Fail("server-side fence wait unavailable");
        if(wait && window.Show(final_tex,w,h,transfer,true)){
            // Producer waits in GL before touching the slot again. Marking
            // CPU busy=false alone is unsafe now that pixels are not read back.
            s.release=glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE,0);
            if(s.release){
                glFlush();
                s.busy.store(false,std::memory_order_release);
                g_present_resting.store(true,std::memory_order_release); SetEvent(g_present_freed);
                direct::Publish(transfer.epoch,true);
                window.PaceToDisplay();   // the slot is already free
                g_present_resting.store(false,std::memory_order_release);
                continue;
            }
            window.Fail("slot release fence unavailable");
        }
        if(direct::child.load(std::memory_order_acquire))++direct::readbacks;
        pixels.resize(size_t(w) * h);
        glGetTextureSubImage(final_tex, 0, 0, 0, 0, w, h, 1, GL_BGRA, GL_UNSIGNED_BYTE, (GLsizei)(pixels.size() * 4), pixels.data());
        GLenum e = glGetError();
        if (e != GL_NO_ERROR) Nv2aGlUnknown("present read failed (GL %#x)", e);
        if(measured) transfer.read=pace::Qpc();
        s.busy.store(false, std::memory_order_release); SetEvent(g_present_freed);
        PresentPostMaybeDump(pixels.data(), w, h, g_present_async);
        g_present_sink(pixels.data(), w, h, transfer);
    }
}
extern "C" bool Nv2aGlQueueScaledScanout(uint32_t addr, uint32_t pitch, Nv2aPresentSink sink, uint64_t source_epoch = 0) {
    if (g_render_scale == 1 || !g_gl_present_rc) return false;
    Nv2aGlHarvestRange(addr, pitch * 480);
    ScaledScanout* m = nullptr;
    for (auto& s : g_scaled_scanouts) if (s.addr == addr && s.pitch == pitch && Nv2aGlRangeGeneration(addr, pitch * 480) <= s.gen) m = &s;
    if (!m) return false;
    if (!g_present_wake) {
        g_present_sink = sink;
        g_present_wake = CreateEventW(nullptr, FALSE, FALSE, nullptr); g_present_freed = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        if (!g_present_wake || !g_present_freed || !CreateThread(nullptr, 0x100000, Nv2aPresentWorker, nullptr, 0, nullptr)) Nv2aGlUnknown("cannot create the presenter thread");
        if(direct::child.load(std::memory_order_acquire))direct::wake.store(g_present_wake,std::memory_order_release);
    }
    int i = -1;
    for (int k = 0; k < 2 && i < 0; ++k) if (!g_present_slots[k].busy.load(std::memory_order_acquire)) i = k;
    static const bool drops = getenv("GH_LEGACY_DROPS") != nullptr;
    // A free slot is not enough: while a picture still waits to be taken, the next would replace it.
    if (!drops && (i < 0 || g_present_queued.load(std::memory_order_acquire) >= 0)) {
        if (g_present_resting.load(std::memory_order_acquire)) ++g_present_why[0];
        else {
            const ULONGLONG until = GetTickCount64() + 300;   // a presenter that is stuck must not stop the game
            while ((i < 0 || g_present_queued.load(std::memory_order_acquire) >= 0) && GetTickCount64() < until && !g_present_resting.load(std::memory_order_acquire)) {
                WaitForSingleObject(g_present_freed, 10);
                for (int k = 0; k < 2 && i < 0; ++k) if (!g_present_slots[k].busy.load(std::memory_order_acquire)) i = k;
            }
            ++g_present_why[i >= 0 && g_present_queued.load() < 0 ? 1 : g_present_resting.load() ? 0 : 2];
        }
    }
    if (i < 0) {   // both busy: one being read, one still queued -> replace the queued frame
        i = g_present_queued.exchange(-1);
        if (i < 0) { ++g_present_dropped; return true; }
        glDeleteSync(g_present_slots[i].fence); g_present_slots[i].fence = nullptr; ++g_present_dropped;
    }
    PresentSlot& s = g_present_slots[i];
    if(s.release){
        DirectServerWait()(s.release,0,GL_TIMEOUT_IGNORED);glDeleteSync(s.release);s.release=nullptr;
    }
    const unsigned w = 640 * g_render_scale, h = 480 * g_render_scale;
    if (!s.tex || s.w != w || s.h != h) {
        if (s.tex) Nv2aForeignDeleteTextures(1, &s.tex);
        glGenTextures(1, &s.tex); Nv2aForeignBindTexture(GL_TEXTURE_2D, s.tex);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_BASE_LEVEL, 0); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 0);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_BGRA, GL_UNSIGNED_BYTE, nullptr);
        s.w = w; s.h = h;
    }
    static GLuint fbo[2] = {};
    if (Nv2aQuietHandoff()) {
        // Asking the driver for its current state makes it finish everything it
        // has queued first. Named framebuffers need no question and no restore.
        if (!fbo[0]) glCreateFramebuffers(2, fbo);
        const GLboolean clipped = g_scissor_viewport_valid ? GL_TRUE : glIsEnabled(GL_SCISSOR_TEST);
        if (clipped) glDisable(GL_SCISSOR_TEST);
        glNamedFramebufferTexture(fbo[0], GL_COLOR_ATTACHMENT0, m->tex, 0);
        glNamedFramebufferTexture(fbo[1], GL_COLOR_ATTACHMENT0, s.tex, 0);
        glBlitNamedFramebuffer(fbo[0], fbo[1], 0, 0, w, h, 0, h, w, 0, GL_COLOR_BUFFER_BIT, GL_NEAREST);
        glNamedFramebufferTexture(fbo[0], GL_COLOR_ATTACHMENT0, 0, 0);
        glNamedFramebufferTexture(fbo[1], GL_COLOR_ATTACHMENT0, 0, 0);
        if (clipped) glEnable(GL_SCISSOR_TEST);
    } else {
    if (!fbo[0]) glGenFramebuffers(2, fbo);
    GLint read = 0, draw = 0; glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &read); glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &draw);
    GLboolean scissor = glIsEnabled(GL_SCISSOR_TEST); if (scissor) glDisable(GL_SCISSOR_TEST);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, fbo[0]); glFramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, m->tex, 0);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, fbo[1]); glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, s.tex, 0);
    glBlitFramebuffer(0, 0, w, h, 0, h, w, 0, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    glFramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, 0, 0);
    glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, 0, 0);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, read); glBindFramebuffer(GL_DRAW_FRAMEBUFFER, draw);
    if (scissor) glEnable(GL_SCISSOR_TEST);
    }
    // Whether this frame gets bloom (1) or not (0); see Nv2aSceneDraw.
    s.scene_mode = 1; Nv2aShown(m->tex);
    if (Nv2aSceneMode() == 1) {
        static bool was_room = false;
        SceneTrack* t = Nv2aSceneFind(m->tex, false);
        int mode = 0;
        if (t && t->done) mode = t->last_mode;   // presented again without new drawing
        else if (t) mode = t->world >= Nv2aRoomNeeds(was_room) ? 1 : 0;
        was_room = mode != 0;
        if (t) { t->done = true; t->last_mode = mode; }
        if (getenv("GH_BLOOM_TRACE") && (g_scene_frames[0] + g_scene_frames[1]) % 120 == 0) {
            char line[256]; int n = snprintf(line, sizeof line, "bloom trace: scanout tex %u track %d world %u mode %d |", m->tex, t ? 1 : 0, t ? t->world : 0, mode);
            for (auto& q : g_scene_tracks) n += snprintf(line + n, sizeof line - n, " %u:%u%s", q.src, q.world, q.done ? "d" : "");
            Nv2aGlLog("%s", line);
        }
        static const bool room_trace = getenv("GH_ROOM_TRACE") != nullptr;
        if (room_trace && t) { static unsigned was[3]; const unsigned is[3] = {t->world, t->view, t->solid};
            if (memcmp(was, is, sizeof is)) { memcpy(was, is, sizeof is); Nv2aGlLog("room trace: frame %llu world %u view %u solid %u mode %d", source_epoch, is[0], is[1], is[2], mode); } }
        s.scene_mode = mode; ++g_scene_frames[mode];
        if ((g_scene_frames[0] + g_scene_frames[1]) % 600 == 0)
            Nv2aGlLog("bloom: world frames %llu, menu/storybook frames %llu", g_scene_frames[1], g_scene_frames[0]);
    }
    s.fence = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0); glFlush();
    s.transfer=pace::Transfer{source_epoch,pace::Open()?pace::Qpc():0};
    s.transfer.authored_content=m->authored_content;
    rateprobe::Queue(m->authored_content);
    s.busy.store(true, std::memory_order_release);
    int old = g_present_queued.exchange(i);
    if (old >= 0) {   // the presenter had not taken it yet
        glDeleteSync(g_present_slots[old].fence); g_present_slots[old].fence = nullptr;
        g_present_slots[old].busy.store(false, std::memory_order_release); ++g_present_dropped; ++g_present_why[3];
    }
    ++g_present_async;
    SetEvent(g_present_wake);
    return true;
}
