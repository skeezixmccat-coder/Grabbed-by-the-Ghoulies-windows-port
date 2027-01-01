// ---- Low memory kept for the title (locally authored) ----
// Every address the console could hand out lies below 2 GB, and the title relies
// on it. This process has 4 GB, shared with the graphics driver, HD textures and
// buffers, and Windows fills it from the bottom: after enough of them the title's
// next request landed above the line and the run stopped (STOP 112, first seen
// entering the front gate after the Baron fight). So room for the title is set
// aside before the driver starts: 96 MiB against a console's 64 MiB of memory
// and about 34 MiB seen in use. It is held as separate 64 KiB reservations; a
// request releases the ones it needs and allocates exactly there, so the title
// gets ordinary Windows regions and freeing or querying them works as before.
// GH_RC3_LOW_MEMORY=1 restores asking Windows for any address.
constexpr uint32_t kLowBlock = 0x10000u, kLowBlocks = 1536;
uint32_t g_low_base = 0;
uint16_t g_low_state[kLowBlocks];   // 0 held for the title, 0xFFFF lost or inside an allocation, else its first block: block count
CRITICAL_SECTION g_low_lock;

void HoldLowMemory() {
    InitializeCriticalSection(&g_low_lock);
    char v[2] = {};
    if (GetEnvironmentVariableA("GH_RC3_LOW_MEMORY", v, sizeof v) == 1 && v[0] == '1') return;
    void* p = VirtualAlloc(nullptr, kLowBlocks * kLowBlock, MEM_RESERVE, PAGE_NOACCESS);
    const uint32_t base = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(p));
    if (!p || base >= 0x80000000u - kLowBlocks * kLowBlock) Stop(116, "cannot set aside low memory for the game (%p, error %lu)", p, GetLastError());
    VirtualFree(p, 0, MEM_RELEASE);
    uint32_t lost = 0;
    for (uint32_t i = 0; i < kLowBlocks; ++i)
        if (!VirtualAlloc(At<void>(base + i * kLowBlock), kLowBlock, MEM_RESERVE, PAGE_NOACCESS)) { g_low_state[i] = 0xFFFF; ++lost; }
    g_low_base = base;
    Log("low memory: %u MiB kept for the game at %08x, %u blocks lost", kLowBlocks / 16, base, lost);
}
// A new region for the title, or null when the held room has no gap that large.
void* TakeLowMemory(uint32_t size, uint32_t type, uint32_t protect) {
    if (!g_low_base || !size || size > kLowBlocks * kLowBlock) return nullptr;
    const uint32_t need = (size + kLowBlock - 1) / kLowBlock; void* result = nullptr;
    EnterCriticalSection(&g_low_lock);
    for (uint32_t i = 0, run = 0; i < kLowBlocks && !result; ++i) {
        run = g_low_state[i] ? 0 : run + 1;
        if (run < need) continue;
        const uint32_t first = i + 1 - need; void* at = At<void>(g_low_base + first * kLowBlock);
        for (uint32_t b = first; b <= i; ++b) VirtualFree(At<void>(g_low_base + b * kLowBlock), 0, MEM_RELEASE);
        result = VirtualAlloc(at, size, type | MEM_RESERVE, protect);   // "commit" alone at no address reserves as well; at an address Windows wants it said
        if (result) { for (uint32_t b = first; b <= i; ++b) g_low_state[b] = 0xFFFF; g_low_state[first] = static_cast<uint16_t>(need); break; }
        // Another thread took part of the gap in between: hold what is left and look further.
        for (uint32_t b = first; b <= i; ++b) if (!VirtualAlloc(At<void>(g_low_base + b * kLowBlock), kLowBlock, MEM_RESERVE, PAGE_NOACCESS)) g_low_state[b] = 0xFFFF;
        run = 0;
    }
    LeaveCriticalSection(&g_low_lock);
    return result;
}
// After the title released a region: hold its room again.
void ReturnLowMemory(uint32_t address) {
    if (!g_low_base || address < g_low_base || address - g_low_base >= kLowBlocks * kLowBlock) return;
    const uint32_t first = (address - g_low_base) / kLowBlock;
    EnterCriticalSection(&g_low_lock);
    const uint32_t count = g_low_state[first];
    if (count && count != 0xFFFF) for (uint32_t b = first; b < first + count; ++b)
        g_low_state[b] = VirtualAlloc(At<void>(g_low_base + b * kLowBlock), kLowBlock, MEM_RESERVE, PAGE_NOACCESS) ? 0 : 0xFFFF;
    LeaveCriticalSection(&g_low_lock);
}
