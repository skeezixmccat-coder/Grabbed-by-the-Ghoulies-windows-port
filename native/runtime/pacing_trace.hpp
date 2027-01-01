#pragma once
#include <windows.h>
#include <atomic>
#include <cstdint>
#include <cstring>

// Developer-only, single bounded capture. No per-frame file I/O, new GL
// queries, locks or heap allocation. Each channel has exactly one producer.
namespace pace {
using Tick = int64_t;
constexpr unsigned Capacity = 16384;
constexpr unsigned Seconds = 60;

template<typename T, unsigned N = Capacity> struct Samples {
    T rows[N]{};
    std::atomic<unsigned> count{0}, overflow{0};
    void Add(const T& row) {
        const unsigned i = count.load(std::memory_order_relaxed);
        if (i == N) { overflow.fetch_add(1,std::memory_order_relaxed); return; }
        rows[i] = row;
        count.store(i+1,std::memory_order_release);
    }
    unsigned Published() const { return count.load(std::memory_order_acquire); }
};

struct Guest { Tick tick; double delta_seconds; float view[7], player[3]; };   // camera place and turn, and Cooper's place
struct Render {
    Tick tick;
    uint64_t epoch;
    Tick total, work, idle, flip_wait, enqueue, depth_ticks;
    unsigned eligible, compact, queue_drops, queued;
};
struct Transfer { uint64_t epoch = 0; Tick queued = 0, worker = 0, fence = 0, post = 0, read = 0; uint64_t authored_content = 0; };
struct Delivery { Tick tick, lock_requested, lock_acquired; uint64_t serial; Transfer transfer; unsigned width,height; };
struct PaintKey { uint64_t serial = 0, epoch = 0; };
struct Paint { Tick tick, begin; PaintKey key; };
struct Swap { Tick tick, begin; Transfer transfer; uint64_t epoch; unsigned width,height; bool fresh; };
inline Samples<Guest> guest;
inline Samples<Render> render;
inline Samples<Delivery> async_delivery, fallback_delivery;
inline Samples<Paint> paint;
inline Samples<Swap> swaps;
inline std::atomic<Tick> start{0}, end{0};
inline std::atomic<bool> finished{false};
inline Tick frequency = 0;             // set before any guest/window/GL thread
inline bool enabled = false;            // immutable after boot configuration

inline Tick Qpc() { LARGE_INTEGER q{}; QueryPerformanceCounter(&q); return q.QuadPart; }
inline bool Open() { return start.load(std::memory_order_acquire) != 0 && !finished.load(std::memory_order_relaxed); }
inline bool InWindow(Tick t) {
    const Tick first=start.load(std::memory_order_acquire);
    return first && !finished.load(std::memory_order_relaxed) && t>=first && t<=end.load(std::memory_order_relaxed);
}
// Called only on the owning UI thread. Publish the deadline before the start.
inline bool Arm(Tick t) {
    if (!enabled || !t || start.load(std::memory_order_relaxed)) return false;
    end.store(t+Tick(Seconds)*frequency,std::memory_order_relaxed);
    start.store(t,std::memory_order_release);
    return true;
}
inline void RecordGuest(double delta, const float* view = nullptr, const float* player = nullptr) {
    if (Open()) { Tick t=Qpc(); if (InWindow(t)) { Guest g{t,delta}; if (view) memcpy(g.view,view,sizeof g.view); if (player) memcpy(g.player,player,sizeof g.player); guest.Add(g); } }
}
inline void RecordDelivery(uint64_t serial, const Transfer& transfer, unsigned w, unsigned h, bool async, Tick requested, Tick acquired) {
    if (Open()) {
        const Tick t=Qpc();
        if (InWindow(t)) (async ? async_delivery : fallback_delivery).Add({t,requested,acquired,serial,transfer,w,h});
    }
}
inline void RecordSwap(uint64_t epoch, const Transfer& transfer, Tick begin, unsigned w, unsigned h, bool fresh) {
    const Tick t=Qpc();
    if(InWindow(t))swaps.Add({t,begin,transfer,epoch,w,h,fresh});
}
inline void RecordPaint(PaintKey key, Tick begin) {
    static uint64_t prior=0; // owning UI thread only
    if (!key.serial || key.serial==prior || !Open()) return;
    prior=key.serial;
    const Tick t=Qpc();
    if (InWindow(t)) paint.Add({t,begin,key});
}
}
