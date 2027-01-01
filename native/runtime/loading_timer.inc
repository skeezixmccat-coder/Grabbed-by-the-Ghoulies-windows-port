// Loading screens: a timer that lands exactly on zero counts as finished.
//
// The title counts these timers down while they are above zero and moves on
// once they are below zero. Exactly zero is neither, so the loading screen
// waits forever. The first timer lasts 1/60 s: at 30 fps it is overshot, but
// four frames of 1/240 s end on exactly zero, and the game never starts.
// Each site is `comiss 0, timer / jbe wait`; the one-byte change to `jb wait`
// differs from the original only when the timer is exactly zero.
// GH_RC3_LOADING_TIMER=1 restores the original comparison.
namespace loadingtimer {
constexpr uint32_t kSites[] = {0x12bcc2, 0x12bcae, 0x12be01};   // start of loading; end of loading (two screens)
void Patch(uint32_t base, uint32_t size) {
    if (kSites[1] - 4 < base || uint64_t(kSites[2]) + 2 > uint64_t(base) + size) return;
    if (LabSwitch("GH_RC3_LOADING_TIMER")) { Log("loading screens: original timer comparison"); return; }
    static const uint8_t kCompare[] = {0x0f, 0x2f, 0x46, 0x08, 0x76};   // comiss xmm0,[esi+8]; jbe
    for (uint32_t site : kSites) if (memcmp(At<uint8_t>(site - 4), kCompare, sizeof kCompare)) Stop(302, "loading timer %08x differs from original", site);
    for (uint32_t site : kSites) {
        *At<uint8_t>(site) = 0x72;   // jb
        if (!FlushInstructionCache(GetCurrentProcess(), At<uint8_t>(site), 1)) Stop(302, "loading timer patch cache flush failed");
    }
    Log("loading screens: a timer at exactly zero counts as finished");
}
}
