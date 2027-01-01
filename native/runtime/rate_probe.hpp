#pragma once
#include <atomic>
#include <cstdint>

namespace rateprobe {
// Standalone test-launcher diagnostics. A scanout content id is created by
// the *dirty* guest color surface publication, not by a field/flip/swap.
inline bool enabled = false; // initialized before worker threads
inline std::atomic<uint64_t> authoredQueue{0}, authoredSwap{0}, audioDone{0};
inline uint64_t contentSerial = 0, lastQueued = 0, lastSwapped = 0; // separate single owners
inline void Queue(uint64_t content) {
    if(enabled && content>lastQueued) {lastQueued=content;authoredQueue.fetch_add(1,std::memory_order_relaxed);}
}
inline void Swap(uint64_t content) {
    if(enabled && content>lastSwapped) {lastSwapped=content;authoredSwap.fetch_add(1,std::memory_order_relaxed);}
}
}

