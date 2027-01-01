// Copyright (C) 2026 skeezixmccat-coder. SPDX-License-Identifier: GPL-2.0-only
// Effects a new player will need, read from their own disc before the title starts.
// Every material on the disc names a vertex part and a colour definition. The title
// (0x1596d0/0x159530) joins the vertex part with one light piece and one ending from
// its own program. This file finds those pieces, joins them the same way and hands the
// results to nv2a_gl/shader_prepare.inc. Nothing of the game is stored in this source.
// The title's built-in effects (0x65ee0, 0x63fb0) are collected as it creates them.

// Plain RFC 1950/1951 reader. Returns false for anything that is not a whole, sound stream.
static bool EffectInflate(const uint8_t* in, size_t size, std::vector<uint8_t>& out) {
    if (size < 6 || (in[0] & 15) != 8 || (in[0] * 256 + in[1]) % 31 || (in[1] & 32)) return false;
    size_t at = 2; uint64_t hold = 0; int have = 0; bool over = false;
    const auto need = [&](int n) { while (have < n) { if (at >= size + 8) { over = true; return; } hold |= uint64_t(at < size ? in[at] : 0) << have; ++at; have += 8; } };
    const auto bits = [&](int n) { need(n); const uint32_t v = uint32_t(hold & ((uint64_t(1) << n) - 1)); hold >>= n; have -= n; return v; };
    struct Tree { uint16_t fast[1024]; uint16_t count[16], symbol[288]; };
    const auto make = [](Tree& t, const uint8_t* len, int n) {
        memset(&t, 0, sizeof t); uint16_t offs[16] = {}, code[16] = {}; int left = 1;
        for (int i = 0; i < n; ++i) ++t.count[len[i]];
        t.count[0] = 0;
        for (int i = 1; i < 16; ++i) { left = left * 2 - t.count[i]; if (left < 0) return false; }
        for (int i = 1; i < 15; ++i) offs[i + 1] = uint16_t(offs[i] + t.count[i]);
        for (int i = 1, c = 0; i < 16; ++i) { c = (c + (i > 1 ? t.count[i - 1] : 0)) << 1; code[i] = uint16_t(c); }
        for (int i = 0; i < n; ++i) if (const int l = len[i]) {
            t.symbol[offs[l]++] = uint16_t(i); const int c = code[l]++;
            if (l <= 10) { int r = 0; for (int b = 0; b < l; ++b) r |= (c >> b & 1) << (l - 1 - b); for (; r < 1024; r += 1 << l) t.fast[r] = uint16_t(l << 12 | i); }
        }
        return true;
    };
    const auto read = [&](const Tree& t) {
        need(15); if (const uint16_t f = t.fast[hold & 1023]) { hold >>= f >> 12; have -= f >> 12; return int(f & 4095); }
        int code = 0, first = 0, index = 0;
        for (int l = 1; l < 16; ++l) { code |= int(hold & 1); hold >>= 1; --have; const int c = t.count[l]; if (code - c < first) return int(t.symbol[index + code - first]); index += c; first = (first + c) << 1; code <<= 1; }
        return -1;
    };
    static const uint16_t lb[] = {3,4,5,6,7,8,9,10,11,13,15,17,19,23,27,31,35,43,51,59,67,83,99,115,131,163,195,227,258}, db[] = {1,2,3,4,5,7,9,13,17,25,33,49,65,97,129,193,257,385,513,769,1025,1537,2049,3073,4097,6145,8193,12289,16385,24577};
    static const uint8_t lx[] = {0,0,0,0,0,0,0,0,1,1,1,1,2,2,2,2,3,3,3,3,4,4,4,4,5,5,5,5,0}, dx[] = {0,0,0,0,1,1,2,2,3,3,4,4,5,5,6,6,7,7,8,8,9,9,10,10,11,11,12,12,13,13};
    constexpr size_t limit = 200u << 20;
    for (bool last = false; !last && !over;) {
        last = bits(1) != 0; const uint32_t kind = bits(2); uint8_t len[320] = {};
        if (kind == 3) return false;
        if (kind == 0) {
            bits(have & 7); const uint32_t n = bits(16), m = bits(16); if ((n ^ m) != 0xffff) return false;
            for (uint32_t i = 0; i < n && !over; ++i) out.push_back(uint8_t(bits(8)));
            continue;
        }
        auto lit = std::make_unique<Tree>(), dist = std::make_unique<Tree>();
        if (kind == 1) {
            for (int i = 0; i < 288; ++i) len[i] = i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8;
            make(*lit, len, 288); memset(len, 5, 30); make(*dist, len, 30);
        } else {
            const int nl = int(bits(5)) + 257, nd = int(bits(5)) + 1, nc = int(bits(4)) + 4; if (nl > 286 || nd > 30) return false;
            static const uint8_t order[] = {16,17,18,0,8,7,9,6,10,5,11,4,12,3,13,2,14,1,15};
            for (int i = 0; i < nc; ++i) len[order[i]] = uint8_t(bits(3));
            auto lengths = std::make_unique<Tree>(); if (!make(*lengths, len, 19)) return false;
            memset(len, 0, sizeof len);
            for (int i = 0; i < nl + nd && !over;) {
                const int s = read(*lengths); if (s < 0) return false;
                if (s < 16) { len[i++] = uint8_t(s); continue; }
                if (s == 16 && !i) return false;
                const uint8_t v = s == 16 ? len[i - 1] : 0; int n = s == 16 ? 3 + int(bits(2)) : s == 17 ? 3 + int(bits(3)) : 11 + int(bits(7));
                if (i + n > nl + nd) return false;
                while (n--) len[i++] = v;
            }
            if (!make(*lit, len, nl) || !make(*dist, len + nl, nd)) return false;
        }
        while (!over) {
            int s = read(*lit); if (s < 0) return false;
            if (s < 256) { out.push_back(uint8_t(s)); continue; }
            if (s == 256) break;
            if ((s -= 257) > 28) return false;
            size_t n = lb[s] + bits(lx[s]); const int d = read(*dist); if (d < 0 || d > 29) return false;
            const size_t back = db[d] + bits(dx[d]); if (back > out.size() || out.size() + n > limit) return false;
            const size_t from = out.size() - back; out.resize(out.size() + n); uint8_t* p = out.data() + from; for (size_t i = 0; i < n; ++i) p[back + i] = p[i];
        }
    }
    if (over) return false;
    bits(have & 7); uint32_t sum = 0; for (int i = 0; i < 4; ++i) sum = sum << 8 | bits(8);
    uint32_t a = 1, b = 0; for (size_t i = 0; i < out.size();) { for (const size_t e = std::min(out.size(), i + 5000); i < e; ++i) { a += out[i]; b += a; } a %= 65521; b %= 65521; }
    return !over && sum == (b << 16 | a);
}

struct DiscFile { std::string name; uint32_t sector, size; };
static void DiscList(uint32_t sector, uint32_t size, const std::string& at, std::vector<DiscFile>& out, int depth = 0) {
    if (!size || size > (4u << 20) || depth > 8) return;
    std::vector<uint8_t> dir(size); IsoRead(uint64_t(sector) * 2048, dir.data(), size);
    std::vector<uint32_t> stack{0}; std::unordered_set<uint32_t> seen;
    while (!stack.empty()) {
        const uint32_t off = stack.back(); stack.pop_back();
        if (off + 14 > size || !seen.insert(off).second) continue;
        uint16_t left, right; uint32_t s, n; memcpy(&left, &dir[off], 2); memcpy(&right, &dir[off + 2], 2); memcpy(&s, &dir[off + 4], 4); memcpy(&n, &dir[off + 8], 4);
        if (left == 0xffff || off + 14 + dir[off + 13] > size) continue;
        const std::string name = at + Upper(std::string(reinterpret_cast<const char*>(&dir[off + 14]), dir[off + 13]));
        if (dir[off + 12] & 0x10) DiscList(s, n, name + "\\", out, depth + 1); else out.push_back({name, s, n});
        if (left) stack.push_back(left * 4u);
        if (right) stack.push_back(right * 4u);
    }
}

using EffectProgram = std::vector<uint32_t>;   // four words per instruction
static bool EffectPiece(const uint8_t* p, size_t room, EffectProgram& out) {
    uint16_t magic, count; if (room < 4) return false;
    memcpy(&magic, p, 2); memcpy(&count, p + 2, 2);
    if (magic != 0x2078 || !count || count > 136 || room < 4u + 16u * count) return false;
    out.resize(count * 4u); memcpy(out.data(), p + 4, count * 16u); return true;
}
// As the title's splice: only the last instruction keeps the end mark.
static EffectProgram EffectJoin(std::initializer_list<const EffectProgram*> parts) {
    EffectProgram out; for (const auto* p : parts) { out.insert(out.end(), p->begin(), p->end()); out[out.size() - 1] &= ~1u; }
    out.back() |= 1; return out;
}
struct EffectMaterial { EffectProgram part; uint32_t colour[60]; uint32_t ending; bool lit, able, alpha; uint8_t special, use; std::vector<uint16_t> files; };
// What owns a material decides how it can be drawn. Room scenery is never lit by moving lights,
// tinted, or used for a shadow shape; everything else can be. Only the outdoor scenes have fog.
enum EffectUse : uint8_t { kUseRoom = 1, kUseThing = 2, kUseBook = 4 /* cutscene books, doors */, kUseFog = 8 };
struct EffectOwner { size_t from, to; uint8_t use; };
static std::vector<EffectOwner> EffectOwners(const std::vector<uint8_t>& d, uint32_t count, size_t first, bool outdoors) {
    std::vector<EffectOwner> out;
    for (uint32_t i = 0; i < count && (i + 1) * 160u <= d.size(); ++i) {   // 128 byte name, then eight numbers
        const char* p = reinterpret_cast<const char*>(d.data()) + i * 160; const std::string name(p, strnlen(p, 128)); uint32_t at, size; memcpy(&at, p + 144, 4); memcpy(&size, p + 148, 4);
        const auto has = [&](const char* t) { return name.find(t) != std::string::npos; };
        uint8_t use = has("_background_") || has("model_editors") || has("_dialogs_") ? kUseRoom : kUseThing;
        if (has("_cutscene_") || has("_door_")) use |= kUseBook; if (outdoors || has("enteringthehouse")) use |= kUseFog;
        out.push_back({first + at, first + at + size, use});
    }
    return out;
}

// One bundle's materials; false when a record does not have the known shape.
static bool EffectScan(const std::vector<uint8_t>& d, const std::vector<EffectOwner>& owners, std::map<std::vector<uint8_t>, EffectMaterial>& out, uint32_t& records) {
    static const char tag[] = "ndVertexShader"; const uint8_t* const end = d.data() + d.size();
    const auto word = [&](size_t at, uint32_t& v) { if (at + 4 > d.size()) return false; memcpy(&v, d.data() + at, 4); return true; };
    for (const uint8_t* p = d.data(); (p = std::search(p, end, tag, tag + sizeof tag)) != end; ++p) {
        const size_t at = size_t(p - d.data()); if (at < 0x68) return false;
        uint32_t w[26], b[16]; memcpy(w, p - 0x68, sizeof w); if ((w[1] & 0xffff) != 0x15 || w[0] > at) return false;
        const size_t base = at - w[0]; if (base + w[7] + sizeof b > d.size() || base + w[21] >= d.size()) return false;
        memcpy(b, d.data() + base + w[7], sizeof b);
        if ((b[1] & 0xffff) != 0x11 || b[12] != 0xf0 || base + b[11] + 240 > d.size()) return false;
        EffectMaterial m{}; if (!EffectPiece(d.data() + base + w[21], d.size() - base - w[21], m.part)) return false;
        memcpy(m.colour, d.data() + base + b[11], 240);
        const uint32_t stages = m.colour[53] & 0xff; if (!stages || stages > 8) return false;
        m.lit = w[15] != 0xffffffffu; m.able = w[16] != 0xffffffffu; m.ending = w[17] < 4 ? w[17] : 4;
        uint32_t type = 0;
        if (w[5] && word(base + w[5] + 4, type) && (type & 0xffff) == 0x12) {
            uint32_t reference, list, count;
            if (!word(base + w[5] + 0x40, reference) || !word(base + w[5] + 0x30, list) || !word(base + w[5] + 0x34, count)) return false;
            m.alpha = (reference & 0xff) != 0;
            for (uint32_t i = 0; i < std::min(count, 4u); ++i) { uint32_t v; if (!word(base + list + 28 * i + 4, v)) return false; if (v >> 24) m.special |= uint8_t(1u << i); }
        }
        m.use = owners.empty() ? uint8_t(kUseThing) : uint8_t(0); for (const auto& o : owners) if (at >= o.from && at < o.to) { m.use = o.use; break; }
        if (!m.use) return false;
        ++records;
        std::vector<uint8_t> key(reinterpret_cast<uint8_t*>(m.part.data()), reinterpret_cast<uint8_t*>(m.part.data() + m.part.size()));
        key.insert(key.end(), reinterpret_cast<uint8_t*>(m.colour), reinterpret_cast<uint8_t*>(m.colour + 60));
        for (const uint32_t v : {m.ending, uint32_t(m.lit), uint32_t(m.able), uint32_t(m.alpha), uint32_t(m.special)}) key.push_back(uint8_t(v));
        const uint8_t use = m.use; out.emplace(std::move(key), std::move(m)).first->second.use |= use;
    }
    return true;
}

static void EffectColour(EffectSource& e, const uint32_t* c) {
    const uint32_t n = c[53] & 0xff; e.control = c[53]; e.stages = c[54]; e.other = (c[56] & 0xffff000u) | (c[55] & 0xfffu); e.final0 = c[8]; e.final1 = c[9];
    for (uint32_t i = 0; i < n; ++i) { e.ai[i] = c[i]; e.ao[i] = c[26 + i]; e.ri[i] = c[34 + i]; e.ro[i] = c[45 + i]; }
}
static std::vector<std::string> g_effect_files;   // names without folders, capitals
extern "C" const char* GhEffectFileName(uint32_t i) { return i < g_effect_files.size() ? g_effect_files[i].c_str() : nullptr; }
// For shader_prepare.inc, on the GPU thread. Returns null or why the disc could not be used.
extern "C" const char* GhEffectsFromDisc(EffectSink sink, void* user) {
    constexpr uint32_t table = 0x159720, table_size = 0x420;
    if (Sha256Hex(At<uint8_t>(table), table_size) != "8329802b799b1bd3cbf73329c895d35817d89971baed7c979a08aa5f9202ae2f") return "the light table differs from the supported game";
    // Each entry of the table: push variant for plain keys, push variant for keys with the top bit, push key, call.
    std::unordered_map<uint32_t, uint32_t> lights; { std::vector<uint32_t> st; const uint8_t* c = At<uint8_t>(table);
        for (uint32_t i = 0; i + 5 <= table_size;) {
            if (c[i] == 0x68) { uint32_t v; memcpy(&v, c + i + 1, 4); st.push_back(v); i += 5; }
            else if (c[i] == 0x6a) { st.push_back(c[i + 1]); i += 2; }
            else if (c[i] == 0xe8 && st.size() >= 3) { const size_t n = st.size(); lights[st[n - 1]] = st[n - 3]; lights[st[n - 1] | 0x80000000u] = st[n - 2]; i += 5; }
            else if (c[i] == 0x83 && c[i + 1] == 0xc4) i += 3;
            else break;
        } }
    const uint32_t keys[4] = {0, 0x80000001u, 0x800000e1u, 0x80000ee1u};   // none, one, two and three lights: all the title has ever asked for
    EffectProgram light[4], ending[5], plain[2];
    for (int i = 0; i < 4; ++i) if (!lights.count(keys[i]) || !EffectPiece(At<uint8_t>(lights[keys[i]]), 0x900, light[i])) return "a light piece is missing";
    const uint32_t ends[5] = {0x32e58c, 0x32e5c0, 0x32e5f4, 0x32e628, 0x32e558};
    for (int i = 0; i < 5; ++i) if (!EffectPiece(At<uint8_t>(ends[i]), 0x40, ending[i])) return "an ending piece is missing";
    if (!EffectPiece(At<uint8_t>(0x32e690), 0x34, plain[0]) || !EffectPiece(At<uint8_t>(0x32e65c), 0x34, plain[1])) return "the plain ending is missing";

    std::vector<DiscFile> files, want; DiscList(g_root_sector, g_root_size, "", files);
    for (auto& f : files) if (f.size > 48 && (f.name.rfind("DEMAND\\", 0) == 0 || (f.name.size() > 4 && f.name.compare(f.name.size() - 4, 4, ".BNL") == 0))) want.push_back(std::move(f));
    if (want.empty()) return "no bundles on the disc";
    std::sort(want.begin(), want.end(), [](const DiscFile& a, const DiscFile& b) { return a.size > b.size; });
    g_effect_files.clear(); for (const auto& f : want) g_effect_files.push_back(f.name.substr(f.name.rfind('\\') + 1));   // rfind may be npos: + 1 gives 0
    std::map<std::vector<uint8_t>, EffectMaterial> all; std::mutex lock; std::atomic<size_t> next{0}; std::atomic<const char*> trouble{nullptr}; uint32_t records = 0;
    const auto work = [&] {
        for (size_t i; !trouble && (i = next++) < want.size();) try {
            const DiscFile& f = want[i]; std::vector<uint8_t> raw(f.size), d; IsoRead(uint64_t(f.sector) * 2048, raw.data(), f.size);
            uint32_t count = 0, first = 0;
            if (f.name.rfind("DEMAND\\", 0) == 0) d.swap(raw);
            else { count = raw[0] | raw[1] << 8; memcpy(&first, raw.data() + 32, 4); if (!count || first < 40) { trouble = "a bundle has an unknown header"; break; } d.reserve(raw.size() * 3); if (!EffectInflate(raw.data() + 40, raw.size() - 40, d)) { trouble = "a bundle could not be unpacked"; break; } raw = {}; }
            std::vector<EffectOwner> owners;
            if (count) { owners = EffectOwners(d, count, first - 40, f.name.find("ATTRACTSEQUENCE") != std::string::npos || f.name.find("CREDITS") != std::string::npos); if (owners.size() != count) { trouble = "a bundle's index is incomplete"; break; } }
            std::map<std::vector<uint8_t>, EffectMaterial> mine; uint32_t n = 0;
            if (!EffectScan(d, owners, mine, n)) { trouble = "a material record has an unknown shape"; break; }
            std::lock_guard<std::mutex> hold(lock); records += n; for (auto& [k, m] : mine) { const uint8_t use = m.use; EffectMaterial& to = all.emplace(k, std::move(m)).first->second; to.use |= use; to.files.push_back(uint16_t(i)); }
        } catch (const std::bad_alloc&) { trouble = "not enough memory to read the bundles"; }
    };
    { std::vector<std::thread> pool; const unsigned n = std::max(1u, std::min(4u, std::thread::hardware_concurrency() / 2)); for (unsigned i = 0; i < n; ++i) pool.emplace_back(work); for (auto& t : pool) t.join(); }
    if (trouble) return trouble;
    if (all.empty()) return "the bundles hold no materials";
    Log("effects: %u material records in %zu disc files, %zu different", records, want.size(), all.size());
    for (const auto& [key, m] : all) {
        for (int l = 0; l < (!m.lit ? 2 : m.able && m.use & kUseThing ? 4 : 1); ++l) {
            const EffectProgram program = m.lit ? EffectJoin({&m.part, &light[l], &ending[m.ending]}) : EffectJoin({&m.part, &plain[l]});
            if (program.size() > 136 * 4) continue;   // the title could not use it either
            EffectSource e{}; EffectColour(e, m.colour); e.program = program.data(); e.count = uint32_t(program.size() / 4); e.alpha_test = m.alpha; e.special = m.special; e.light = m.lit ? uint8_t(l) : uint8_t(0); e.lamp = m.lit && l > 0; e.lamp_one = m.lit && l == 1; e.silhouette = m.use & kUseThing && (!m.lit || l < 2); e.tint = (m.use & kUseThing) != 0; e.fog = m.use & kUseFog && (!m.lit || l < 2); e.book = (m.use & kUseBook) != 0;
            e.files = m.files.data(); e.file_count = uint32_t(m.files.size());
            sink(user, &e);
        }
    }
    return nullptr;
}
extern "C" uint64_t GhDiscStamp() { return g_disc_time ^ (uint64_t(g_root_sector) << 32 | g_root_size); }
extern "C" void Nv2aPrepareDiscEffects();
extern "C" void Nv2aPrepareBuiltIns();

// ---- The title's built-in programs ----
// 0x65ee0 fills 24 vertex entries (step 0x18, result at 0x4271f4) and 0x63fb0 twenty colour
// entries (step 0x10, result at 0x425dec), before the title draws anything.
static std::vector<EffectProgram> g_built_vertex; static std::vector<std::array<uint32_t, 60>> g_built_colour;
extern "C" uint32_t GhBuiltInVertex(uint32_t i, const uint32_t** program) { if (i >= g_built_vertex.size()) return 0; *program = g_built_vertex[i].data(); return uint32_t(g_built_vertex[i].size() / 4); }
extern "C" bool GhBuiltInColour(uint32_t i, EffectSource* e) { if (i >= g_built_colour.size()) return false; EffectColour(*e, g_built_colour[i].data()); return true; }
static bool EffectReadable(uint32_t a, uint32_t n) { MEMORY_BASIC_INFORMATION m{}; return a && VirtualQuery(At<void>(a), &m, sizeof m) && m.State == MEM_COMMIT && !(m.Protect & (PAGE_NOACCESS | PAGE_GUARD)) && uintptr_t(m.BaseAddress) + m.RegionSize - a >= n; }
extern "C" void __cdecl NativeCollectBuiltIns() {
    // A vertex handle is the object's address + 1. Its program is kept as push-buffer runs of
    // SET_TRANSFORM_PROGRAM (0xb00), at most eight instructions each.
    for (uint32_t i = 0; i < 24; ++i) {
        const uint32_t object = *At<uint32_t>(0x4271f4 + i * 0x18) & ~1u; EffectProgram out;
        if (EffectReadable(object, 0x400)) for (uint32_t a = object + 0x18; a < object + 0x200 && out.empty(); a += 4) {
            for (uint32_t p = a; EffectReadable(p, 4 + 128); ) {
                const uint32_t h = *At<uint32_t>(p), n = h >> 18; if ((h & 0x3ffff) != 0xb00 || !n || n > 32 || n % 4) break;
                for (uint32_t k = 0; k < n; ++k) out.push_back(*At<uint32_t>(p + 4 + 4 * k)); p += 4 + 4 * n;
                if (out[out.size() - 1] & 1) break;
            }
            if (!out.empty() && !(out.back() & 1)) out.clear();
        }
        g_built_vertex.push_back(std::move(out));
    }
    // Direct3D's own program for vertices that are already on the screen.
    { EffectProgram out; if (EffectReadable(0x17fc28, 192) && Sha256Hex(At<uint8_t>(0x17fc28), 192) == "68356e69680d014d080fc2ec5c28cf033e437fe6f45349b6c9fa201980ee2958") { out.resize(48); memcpy(out.data(), At<uint8_t>(0x17fc28), 192); } g_built_vertex.push_back(std::move(out)); }
    for (uint32_t i = 0; i < 20; ++i) {
        const uint32_t object = *At<uint32_t>(0x425dec + i * 0x10); std::array<uint32_t, 60> c{};
        if (EffectReadable(object, 0xfc)) memcpy(c.data(), At<uint8_t>(object + 0xc), 240);
        g_built_colour.push_back(c);
    }
    unsigned v = 0, c = 0; for (const auto& x : g_built_vertex) v += !x.empty(); for (const auto& x : g_built_colour) c += (x[53] & 0xff) != 0;
    if (v != 25 || c != 20) Log("effects: only %u of 25 vertex and %u of 20 colour built-ins could be read; the others are made when first met", v, c);
    RunGpuJob(Nv2aPrepareBuiltIns, false);
}
extern "C" __declspec(naked) void NativeAfterBuiltIns() {   // stands in for the title's call at 0x332ae
    __asm {
        mov eax, 0x63fb0
        call eax
        pushad
        pushfd
        cld
        call NativeCollectBuiltIns
        popfd
        popad
        ret
    }
}
void InstallBuiltInEffects() {
    constexpr uint32_t site = 0x332a9; uint8_t* code = At<uint8_t>(site);
    if (Sha256Hex(code, 10) != "1dd3078819ce5fe77055de481cd19abc6a9b1c5668b0266b4d19dd3d869f1f1d") Stop(303, "built-in effect setup %08x differs from the verified original", site);
    const int32_t rel = int32_t(reinterpret_cast<uintptr_t>(&NativeAfterBuiltIns)) - int32_t(site + 10); memcpy(code + 6, &rel, 4);
}
