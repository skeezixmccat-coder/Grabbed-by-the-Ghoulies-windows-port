// Locally authored D3D fast paths (in-memory, hash-verified; no game file changes).
// The title's D3D KickOff (0x177280) flushes write combining through a PFB register
// (read, OR, write, spin on 0xFD100410) and then writes DMA_PUT (0xFD800040). Each of
// those guest MMIO accesses was a trapped access violation (~3,500 kicks/s at 60fps,
// four traps each). Native memory is coherent and PFB_WBC already reads as "no flush
// pending", so the flush sequence is replaced by the PUT store alone, made through a
// direct call into the same register emulation instead of a trap.
extern "C" void __cdecl NativeKickPutC(uint32_t address, uint32_t value) {
    EnterCriticalSection(&g_nv2a_lock);
    ++g_nv2a.mmio_accesses;
    DeviceWrite(address, value, 4, 0x1772d8);
    LeaveCriticalSection(&g_nv2a_lock);
}
// ECX = USER channel block (as the original), EDX = PUT. Preserves every register and flags.
extern "C" __declspec(naked) void NativeKickPut() {
    __asm {
        pushad
        pushfd
        cld
        push edx
        lea eax, [ecx + 0x40]
        push eax
        call NativeKickPutC
        add esp, 8
        popfd
        popad
        ret
    }
}
// The title's D3D "update GET" routine (0x176f80, thiscall ECX = device, plain RET)
// reads DMA_GET (USER+0x44) and PGRAPH 0x400b10 through trapped MMIO (~4,000/s at
// 60fps) and caches them at device+0x58/+0x5c. Same logic, direct register reads.
extern "C" void __cdecl NativeUpdateGetC(uint32_t dev) {
    uint32_t user = *At<uint32_t>(dev + 0x1c10), pg = *At<uint32_t>(dev + 0x930);
    EnterCriticalSection(&g_nv2a_lock);
    g_nv2a.mmio_accesses += 2;
    uint32_t get = DeviceRead(user + 0x44, 4, 0x176f86) | 0x80000000u;
    uint32_t v = DeviceRead(pg + 0x400b10, 4, 0x176f8f);
    LeaveCriticalSection(&g_nv2a_lock);
    uint32_t& cached = *At<uint32_t>(dev + 0x58);
    uint32_t& last = *At<uint32_t>(dev + 0x5c);
    if (!(get < *At<uint32_t>(dev + 0x24)) && get < *At<uint32_t>(dev + 0x28)) cached = get;
    else if (v != last) cached = (v >> 5) | 0x80000000u;
    last = v;
}
// Leaves EAX = device+0x58 and EDX = device+0x5c as the original; ECX/EBX/ESI/EDI/EBP kept.
extern "C" __declspec(naked) void NativeUpdateGet() {
    __asm {
        push ecx
        cld
        push ecx
        call NativeUpdateGetC
        add esp, 4
        pop ecx
        mov eax, [ecx + 0x58]
        mov edx, [ecx + 0x5c]
        ret
    }
}
void PatchD3dUpdateGet(uint32_t base, uint32_t size) {
    constexpr uint32_t site = 0x176f80, length = 0x49;
    if (site < base || uint64_t(site) + length > uint64_t(base) + size) return;
    uint8_t* code = At<uint8_t>(site);
    if (Sha256Hex(code, length) != "ed29609d61c7ce047b32d22aa0838f143bd3ace91acd6526618e64713041894b")
        Stop(302, "D3D update-GET routine %08x differs from the verified original", site);
    uint8_t jump[5] = {0xe9};
    int32_t rel = int32_t(reinterpret_cast<uintptr_t>(&NativeUpdateGet)) - int32_t(site + 5);
    memcpy(jump + 1, &rel, 4);
    memcpy(code, jump, 5);
    if (!FlushInstructionCache(GetCurrentProcess(), code, 5)) Stop(302, "D3D update-GET cache flush failed");
    Log("d3d: verified update-GET routine %08x; DMA_GET/0x400b10 read directly", site);
}
unsigned long long g_kickoff_patched = 0;
void PatchD3dFastPaths(uint32_t base, uint32_t size) {
    static const bool disabled = GetEnvironmentVariableW(L"GH_NO_D3D_FASTPATHS", nullptr, 0) != 0;
    constexpr uint32_t site = 0x1772a7, length = 0x34;   // through the PUT store ending at 0x1772db
    if (disabled) return;
    PatchD3dUpdateGet(base, size);
    if (site < base || uint64_t(site) + length > uint64_t(base) + size) return;
    uint8_t* code = At<uint8_t>(site);
    if (Sha256Hex(code, length) != "40e5c98e67ec1fe8b27a0a0aa46623acd0be92d81d7f5ef97bdace543f22faf4")
        Stop(302, "D3D KickOff site %08x differs from the verified original", site);
    uint8_t patch[length];
    memset(patch, 0x90, sizeof patch);                                   // NOP fill (flush + spin removed)
    const uint8_t head[] = {0x8b, 0x8e, 0x10, 0x1c, 0x00, 0x00,          // mov ecx, [esi+0x1c10]
                            0x81, 0xe2, 0xff, 0xff, 0xff, 0x0f};         // and edx, 0x0fffffff
    memcpy(patch, head, sizeof head);
    patch[12] = 0xe8;                                                    // call NativeKickPut
    int32_t rel = int32_t(reinterpret_cast<uintptr_t>(&NativeKickPut)) - int32_t(site + 12 + 5);
    memcpy(patch + 13, &rel, 4);
    memcpy(code, patch, sizeof patch);
    if (!FlushInstructionCache(GetCurrentProcess(), code, length)) Stop(302, "D3D KickOff cache flush failed");
    ++g_kickoff_patched;
    Log("d3d: verified KickOff %08x; write-combine flush removed, DMA_PUT store direct (GH_NO_D3D_FASTPATHS=1 disables)", site);
}
