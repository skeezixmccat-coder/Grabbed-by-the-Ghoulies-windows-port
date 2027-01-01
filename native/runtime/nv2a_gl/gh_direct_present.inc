// WGL window handoff adapted from Sega GT t10 DirectWindow; no Vulkan or new
// swap backend dependency. Uses the same final Ghoulies post stack texture.
#ifdef NV2A_SYNTHETIC_TEST
static void (*g_direct_before_swap)(unsigned,unsigned)=nullptr;
#endif
#include "gh_direct_overlay.inc"
class GhDirectWindow {
    HDC dc=nullptr;
    HWND hwnd=nullptr;
    GLuint source_fbo=0;
    PostTarget retained{};
    GhDirectOverlay overlay;
    GhMenuPanel menu_panel;
    bool disabled=false, valid=false;
    uint64_t retained_epoch=0;
    unsigned paced=0; int refresh=0, interval=0;
    BOOL (WINAPI* set_interval)(int)=nullptr;
    bool vrr=false; unsigned sample_n=0; int64_t sample_at=0, due=0; uint32_t sample_made=0; HANDLE beat=nullptr;
public:
    bool Fail(const char* phase) {
        if(!disabled){
            disabled=true;
            ++direct::soft_failures;
            Nv2aGlLog("direct WGL: %s; using legacy GDI delivery",phase);
        }
        if(dc){
            if(!wglMakeCurrent(g_gl_present_dc,g_gl_present_rc))
                Nv2aGlUnknown("presenter could not restore its offscreen WGL context");
            ReleaseDC(hwnd,dc);dc=nullptr;
        }
        return false;
    }
    bool Attach() {
        if(disabled)return false;
        if(dc)return true;
        hwnd=direct::child.load(std::memory_order_acquire);
        if(!hwnd)return false;
        dc=GetDC(hwnd);if(!dc)return Fail("child DC unavailable");
        int fmt=GetPixelFormat(g_gl_present_dc);
        PIXELFORMATDESCRIPTOR p{};
        if(!fmt || !DescribePixelFormat(dc,fmt,sizeof p,&p) ||
           !(p.dwFlags&PFD_DOUBLEBUFFER) || !(p.dwFlags&PFD_SUPPORT_OPENGL))
            return Fail("compatible double-buffered WGL format unavailable");
        const int old=GetPixelFormat(dc);
        if((old && old!=fmt) || (!old && !SetPixelFormat(dc,fmt,&p)) ||
           !wglMakeCurrent(dc,g_gl_present_rc))return Fail("setting WGL context failed");
        auto optional=[](const char* name)->PROC{
            PROC p=wglGetProcAddress(name);
            return !p || p==reinterpret_cast<PROC>(1) || p==reinterpret_cast<PROC>(2) ||
                   p==reinterpret_cast<PROC>(3) || p==reinterpret_cast<PROC>(-1) ? nullptr : p;
        };
        auto set=reinterpret_cast<BOOL(WINAPI*)(int)>(optional("wglSwapIntervalEXT"));
        auto get=reinterpret_cast<int(WINAPI*)()>(optional("wglGetSwapIntervalEXT"));
        if(!set || !get)return Fail("swap interval control unavailable");
        // A driver setting can keep V-Sync on whatever the game asks for (AMD "Always on").
        // That is no reason to leave OpenGL: the slow GDI path then arrives unevenly, and
        // overlays and frame rate tools cannot see it at all. The swap just waits.
        const bool free_running=set(0) && get()==0;
        set_interval=free_running?set:nullptr; interval=free_running?0:1;
        glGenFramebuffers(1,&source_fbo);
        if(!source_fbo || glGetError()!=GL_NO_ERROR)return Fail("read framebuffer initialization failed");
        overlay.Prepare();
        Nv2aGlLog("direct WGL: child context ready, swap interval %d%s; swap is not monitor delivery",interval,free_running?"":" (kept on by the driver)");
        return true;
    }
    bool Blit(unsigned cw,unsigned ch,RECT picture) {
        glBindFramebuffer(GL_READ_FRAMEBUFFER,retained.fbo);
        glReadBuffer(GL_COLOR_ATTACHMENT0);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER,0);
        glDrawBuffer(GL_BACK);
        glDisable(GL_SCISSOR_TEST);glDisable(GL_FRAMEBUFFER_SRGB);
        glColorMask(GL_TRUE,GL_TRUE,GL_TRUE,GL_TRUE);
        glClearColor(0,0,0,1);glClear(GL_COLOR_BUFFER_BIT);
        // The post texture uses row 0 as top. Reverse destination Y exactly
        // once instead of flipping/transforming the texture or final effects.
        glBlitFramebuffer(0,0,retained.w,retained.h,picture.left,ch-picture.top,
                          picture.right,ch-picture.bottom,GL_COLOR_BUFFER_BIT,GL_NEAREST);
        glBindFramebuffer(GL_FRAMEBUFFER,0);
        return glGetError()==GL_NO_ERROR;
    }
    // Distillery: when the game runs faster than the monitor, a swap per frame
    // fills the driver's queue and the driver then blocks the whole shared GL
    // context at the refresh rate, renderer included. Swap once per desktop
    // refresh instead and take the newest finished frame each time. Rates at or
    // below the refresh rate keep RC3 behaviour. GH_RC3_PRESENT_WAIT=1 restores RC3.
    // At or below the refresh rate nothing kept a swap from landing in the middle of a
    // scan. Variable refresh hides that only below the monitor's maximum: a 165 cap on a
    // 165 Hz screen tore all the time. There the swap now waits for the refresh. Above it
    // PaceToDisplay already swaps once per refresh. GH_SWAP_INTERVAL=0 or 1 forces it.
    void ChooseInterval() {
        static const int forced=[]{ const char* v=getenv("GH_SWAP_INTERVAL"); return v && (*v=='0'||*v=='1') ? *v-'0' : -1; }();
        static const int target=[]{ const char* v=getenv("GH_FRAME_RATE"); return v ? atoi(v) : 60; }();
        const int want=forced>=0 ? forced : refresh>1 && target<=refresh+1 ? 1 : 0;
        if(want==interval || !set_interval)return;
        if(!set_interval(want)){ set_interval=nullptr; Nv2aGlLog("direct WGL: swap interval %d refused, staying at %d",want,interval); return; }
        interval=want; Nv2aGlLog("direct WGL: swap interval %d (display %d Hz, target %d FPS)",interval,refresh,target);
    }
    void PaceToDisplay() {
        static const int target=[]{ char v[8]={}; DWORD n=GetEnvironmentVariableA("GH_FRAME_RATE",v,sizeof v);
            return n && n<sizeof v && !getenv("GH_RC3_PRESENT_WAIT") ? atoi(v) : 0; }();
        if(!(paced++&255)){   // the window can move to another monitor
            const int before=refresh;
            MONITORINFOEXA mi{}; mi.cbSize=sizeof mi; DEVMODEA mode{}; mode.dmSize=sizeof mode;
            refresh=GetMonitorInfoA(MonitorFromWindow(hwnd,MONITOR_DEFAULTTONEAREST),&mi) &&
                    EnumDisplaySettingsA(mi.szDevice,ENUM_CURRENT_SETTINGS,&mode) ? int(mode.dmDisplayFrequency) : 0;
            if(refresh!=before){vrr=false;sample_n=0;}
            if(paced==1)Nv2aGlLog("direct WGL: display %d Hz, target %d FPS, %s",refresh,target,
                refresh>1 && target>refresh+1 ? "newest frame per refresh" : "every frame");
        }
        if(refresh<=1 || target<=refresh+1)return;
        direct::panel_rate.store(unsigned(refresh),std::memory_order_relaxed);
        LARGE_INTEGER hz,now; QueryPerformanceFrequency(&hz); QueryPerformanceCounter(&now);
        // With variable refresh (G-SYNC, FreeSync) the monitor starts a scan when
        // it gets a picture, so waiting for the refresh first and only then
        // preparing the next picture adds that work to every refresh: 165 Hz
        // showed 139 new pictures. Recognise it (spare game frames, yet refreshes
        // come late) and keep a steady beat just under the maximum instead.
        if(!vrr){
            const uint32_t made=perfpanel::game_frames.load(std::memory_order_relaxed);
            if(!sample_n){sample_at=now.QuadPart;sample_made=made;}
            else if(sample_n==96){
                const double per=double(now.QuadPart-sample_at)/hz.QuadPart/96;
                if(per*refresh>1.07 && per<0.05 && made-sample_made>96*1.2){
                    vrr=true; Nv2aGlLog("direct WGL: variable refresh (%.1f Hz while waiting), steady beat at %.1f Hz",1/per,refresh*0.985);
                }
                sample_n=0;sample_at=now.QuadPart;sample_made=made;
            }
            ++sample_n;
        }
        if(vrr){
            const int64_t step=int64_t(hz.QuadPart/(refresh*0.985));
            due+=step; if(due<now.QuadPart-step || due>now.QuadPart+step)due=now.QuadPart;
            if(!beat)beat=CreateWaitableTimerExW(nullptr,nullptr,CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,TIMER_ALL_ACCESS);
            const int64_t left=(due-now.QuadPart)*10000000/hz.QuadPart;
            if(beat && left>0){ LARGE_INTEGER t; t.QuadPart=-left; if(SetWaitableTimer(beat,&t,0,nullptr,nullptr,FALSE))WaitForSingleObject(beat,20); }
            return;
        }
        using Flush=HRESULT(WINAPI*)();
        static const auto flush=[]{ HMODULE m=LoadLibraryExA("dwmapi.dll",nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);
            return m?reinterpret_cast<Flush>(GetProcAddress(m,"DwmFlush")):nullptr; }();
        if(flush)flush();
    }
    bool Show(GLuint final_tex,unsigned w,unsigned h,pace::Transfer timing,bool fresh) {
        if(!Attach())return false;
        ChooseInterval();
        RECT view{};
        if(!GetClientRect(hwnd,&view))return Fail("client extent unavailable");
        unsigned cw=view.right,ch=view.bottom;
        const RECT picture=direct::Picture(cw,ch,direct::wide);
        if(picture.right<=picture.left || picture.bottom<=picture.top)return false;
        if(fresh){
            if(!PostEnsure(retained,w,h,GL_RGBA8,GL_RGBA,true))return Fail("retained texture unavailable");
            glBindFramebuffer(GL_READ_FRAMEBUFFER,source_fbo);
            glFramebufferTexture2D(GL_READ_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,final_tex,0);
            if(glCheckFramebufferStatus(GL_READ_FRAMEBUFFER)!=GL_FRAMEBUFFER_COMPLETE){
                glFramebufferTexture2D(GL_READ_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,0,0);
                glBindFramebuffer(GL_FRAMEBUFFER,0); return Fail("final texture attachment unavailable");
            }
            glReadBuffer(GL_COLOR_ATTACHMENT0);
            glBindFramebuffer(GL_DRAW_FRAMEBUFFER,retained.fbo);
            glDisable(GL_SCISSOR_TEST);glDisable(GL_FRAMEBUFFER_SRGB);
            glBlitFramebuffer(0,0,w,h,0,0,w,h,GL_COLOR_BUFFER_BIT,GL_NEAREST);
            glFramebufferTexture2D(GL_READ_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,0,0);
        }else if(!valid || !direct::Active())return false;
        if(!Blit(cw,ch,picture))return Fail("backbuffer blit failed");
        // Only the initial frame needs a CPU completion check for Ghoulies'
        // original first-visible-frame gate. Per-frame slot reuse is fenced
        // separately on the producer, not here and not via glFinish.
        if(!valid) {
            GLsync done=glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE,0);
            if(!done)return Fail("first-frame fence unavailable");
            glFlush();
            GLenum state=glClientWaitSync(done,GL_SYNC_FLUSH_COMMANDS_BIT,200000000ull);
            glDeleteSync(done);
            if(state!=GL_ALREADY_SIGNALED && state!=GL_CONDITION_SATISFIED)
                return Fail("first-frame completion unavailable");
        }
        const bool panel_drawn=overlay.Draw(picture,int(ch),direct::overlay_mode.load(std::memory_order_acquire));
        menu_panel.Draw(picture,int(ch));
        const auto pre=pace::Open()?pace::Qpc():0;
#ifdef NV2A_SYNTHETIC_TEST
        if(g_direct_before_swap)g_direct_before_swap(cw,ch);
#endif
        if(!SwapBuffers(dc))return Fail("SwapBuffers failed");
        if(fresh){
            retained_epoch=timing.epoch;valid=true;
            ++direct::swaps;
            rateprobe::Swap(timing.authored_content);
            if(panel_drawn)overlay.Presented(timing.authored_content);
        }else ++direct::repaints;
        if(pre)pace::RecordSwap(fresh?timing.epoch:retained_epoch,timing,pre,
                picture.right-picture.left,picture.bottom-picture.top,fresh);
        return true;
    }
};
