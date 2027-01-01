#pragma once
#include <windows.h>
#include <atomic>
#include <cstdint>

// Only the owned presentation child uses WGL. Parent keeps its original GDI DC.
namespace direct {
inline constexpr UINT Changed = WM_APP+0x47;
inline std::atomic<HWND> child{nullptr}, parent{nullptr};
inline std::atomic<HANDLE> wake{nullptr};
inline std::atomic<uint64_t> newest{0}; // (source epoch << 1) | direct
inline std::atomic<bool> retry_paint{false};
// Low bit enables the overlay; the full generation resets stale samples on F8.
inline std::atomic<unsigned> overlay_mode{0}, panel_rate{30};
inline std::atomic<unsigned> panel_presented{0}, panel_updates{0}, panel_failures{0};
inline bool wide=true; // published before "child"
inline std::atomic<unsigned> swaps{0}, repaints{0}, readbacks{0}, soft_failures{0}, legacy_frames{0};
inline RECT Picture(int w,int h,bool widescreen) {
    if(w<=0 || h<=0 || w>16384 || h>16384) return {};
    const int aw=widescreen?16:4, ah=widescreen?9:3;
    int pw=w, ph=w*ah/aw;
    if(ph>h){ph=h;pw=h*aw/ah;}
    return {(w-pw)/2,(h-ph)/2,(w+pw)/2,(h+ph)/2};
}
inline bool Active(){return (newest.load(std::memory_order_acquire)&1)!=0;}
inline void Publish(uint64_t epoch,bool direct_mode) {
    if(!child.load(std::memory_order_acquire))return;
    uint64_t old=newest.load(std::memory_order_acquire), next=(epoch<<1)|unsigned(direct_mode);
    while((old>>1)<=epoch) {
        if(old==next)return;
        if(newest.compare_exchange_weak(old,next,std::memory_order_acq_rel)) {
            if((old&1)!=(next&1) || old==0)
                if(HWND w=parent.load(std::memory_order_acquire))PostMessageW(w,Changed,0,0);
            return;
        }
    }
}
inline void Repaint() {
    retry_paint.store(true,std::memory_order_release);
    if(HANDLE e=wake.load(std::memory_order_acquire))SetEvent(e);
}
}
