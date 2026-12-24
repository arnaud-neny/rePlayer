#include "mvxSongFormat.h"
#include "mvxMachineList.h"
#include <algorithm>

namespace {

const uint64_t kMaxSong = 256ull << 20;          // refuse to build anything larger than this
const uint64_t kMaxLeftover = 16;                // unexplained bytes tolerated after the last machine

// Reads past the end of the file return zero (the stripped trailing zeros).
struct Reader {
    const uint8_t* d; uint64_t size;
    uint32_t at(uint64_t i) const { return i < size ? d[i] : 0; }
    uint32_t u16(uint64_t i) const { return at(i) | (at(i + 1) << 8); }
    uint32_t u32(uint64_t i) const { return at(i) | (at(i + 1) << 8) | (at(i + 2) << 16) | (at(i + 3) << 24); }
};

bool knownId(int id)      { return (id >= 1 && id <= 9) || (id >= 0x0f && id <= 0x19); }
bool legacyId(int id)     { return id == MVX_DRUM || id == MVX_DISTO || id == MVX_SWEEP || id == MVX_FILTER || id == MVX_DELAY || id == MVX_FLANGE || id == MVX_EQ; }
bool trackLimited(int id) { return id == MVX_SWEEP_B || id == MVX_BANDSAW || id == MVX_SAMPLER || id == MVX_MONSTA || id == MVX_GRAIN || id == MVX_GRAINDLS; }

struct Machine { int id; uint64_t hdr; uint32_t ticks, tracks; uint64_t bodyBegin, bodyEnd; };
struct Plan    { uint64_t masterBegin; uint32_t masterTicks; uint64_t end; std::vector<Machine> m; };
struct Variant { int masterSeqs; bool legacyHdr; };

// Walks the stream under one variant. Fails on anything invalid or on needing more than maxEnd bytes.
bool makePlan(const Reader& r, int n, const uint8_t* ids, uint64_t p0, const Variant& v, uint64_t maxEnd, Plan& pl)
{
    uint64_t p = p0;
    pl.masterBegin = p;
    pl.masterTicks = r.u16(p);
    p += 2 + (uint64_t)v.masterSeqs * pl.masterTicks;
    if (p > maxEnd) return false;
    for (int i = 1; i < n; i++) {
        const int id = ids[i];
        Machine m; m.id = id; m.hdr = p;
        if (v.legacyHdr) {
            if (!legacyId(id)) return false;                  // legacy files only ever contained these machines
            m.ticks = r.u16(p); m.tracks = 1; p += 2;
        } else {
            m.ticks = r.u16(p + 4); m.tracks = r.at(p + 6); p += 7;
        }
        if (p > maxEnd) return false;
        if (trackLimited(id) && m.tracks > 10) return false;  // the machines keep fixed-size per-track arrays
        m.bodyBegin = p;
        const uint64_t stride = legacyId(id) ? mvxRowStride(id, 1) : mvxRowStride(id, (int)m.tracks);
        const uint64_t rows = stride * m.ticks;
        if (id == MVX_SAMPLER) {
            const uint32_t count = r.at(p);
            uint64_t q = p + 1;
            for (uint32_t k = 0; k < count; k++) {
                if (r.at(q) >= 10) return false;              // sample slot
                q += 0x1d + (uint64_t)r.u32(q + 1);
                if (q > maxEnd) return false;
            }
            p = q + rows;
        } else if (id == MVX_GRAIN) {
            const uint64_t n2 = r.u32(p + 0x16);
            p += (r.at(p + 0x15) == 0 ? 0x1a + 2 * n2 : 0x1e + n2) + rows;
        } else if (id == MVX_GRAINDLS) {
            p += 0x0e + rows;
        } else {
            p += rows;
        }
        if (p > maxEnd) return false;
        m.bodyEnd = p;
        pl.m.push_back(m);
    }
    pl.end = p;
    return true;
}

// A real song has every machine either "empty" (<= 1 tick) or sized to the song length. Used to tell a genuine parse that is followed
// by unrelated payload apart from a wrong variant that happens to run out of data.
bool plausible(const Plan& pl, uint32_t songLen)
{
    auto ok = [&](uint32_t t) { return t <= 1 || t == songLen; };
    if (!ok(pl.masterTicks)) return false;
    for (const Machine& m : pl.m) if (!ok(m.ticks)) return false;
    return true;
}

void appendPadded(std::vector<char>& out, const Reader& r, uint64_t off, uint64_t len)
{
    const uint64_t avail = off < r.size ? std::min<uint64_t>(len, r.size - off) : 0;
    if (avail) out.insert(out.end(), (const char*)r.d + off, (const char*)r.d + off + avail);
    if (len > avail) out.insert(out.end(), (size_t)(len - avail), (char)0);
}

} // namespace

bool mvxSongFormat_Normalize(const uint8_t* data, size_t size, std::vector<char>& out, size_t* consumed)
{
    out.clear();
    if (consumed) *consumed = 0;
    if (!data || size < 14 || size > kMaxSong) return false;
    const Reader r = { data, (uint64_t)size };

    // ---- header, machine table, connections: always present in full, identical in every variant
    const int n = data[10];
    if (n < 1) return false;
    if (11 + 2 * (uint64_t)n + 1 > size) return false;
    const uint8_t* ids   = data + 11;
    const uint8_t* order = data + 11 + n;
    const int nc = data[11 + 2 * n];
    const uint64_t p0 = 11 + 2 * (uint64_t)n + 1 + 3 * (uint64_t)nc;
    if (p0 > size) return false;
    if (data[4] == 0 || data[5] == 0) return false;                       // BPM / TPB: SamplesPerTick divides by them
    if (ids[0] != 0) return false;                                        // the master is machine 0
    for (int i = 0; i < n; i++) {
        if (i > 0 && !knownId(ids[i])) return false;                     // also rejects a second master
        if (order[i] >= n) return false;
    }
    for (int c = 0; c < nc; c++) {
        const uint8_t* cn = data + 11 + 2 * n + 1 + 3 * c;
        if (cn[0] >= n || cn[1] >= n) return false;
    }

    // ---- find the container variant that explains the file
    // Most implicit zero bytes we are willing to invent. Real files with stripped trailing zeros need 0.1%..4.4% of their size
    // (the missing note column(s) of the last machine plus empty machine headers).
    const uint64_t tailLimit = std::min<uint64_t>(std::max<uint64_t>(16384, size / 10), 64ull << 20);
    const uint64_t maxEnd = size + tailLimit;
    static const Variant variants[4] = { {3, false}, {2, false}, {2, true}, {3, true} };   // order = preference on ties
    const uint32_t songLen = r.u32(6);
    int best = -1; uint64_t bestCost = ~0ull; bool bestPlaus = false; Plan bestPlan;
    for (int vi = 0; vi < 4; vi++) {
        Plan pl;
        if (!makePlan(r, n, ids, p0, variants[vi], maxEnd, pl)) continue;
        uint64_t cost;
        if (pl.end >= size) cost = pl.end - size;                          // implicit zero tail
        else cost = size - pl.end;                                          // unexplained bytes after the song
        const bool plaus = plausible(pl, songLen);
        if (cost > kMaxLeftover && !plaus) continue;                       // a long tail is only accepted for a plausible song (unrelated payload)
        if (best < 0 || (plaus && !bestPlaus) || (plaus == bestPlaus && cost < bestCost)) { best = vi; bestCost = cost; bestPlaus = plaus; bestPlan = pl; }
    }
    if (best < 0) return false;
    if (consumed) *consumed = (size_t)std::min<uint64_t>(bestPlan.end, size);

    // ---- build the canonical copy: 3 master sequences, 7-byte machine headers, nothing outside the buffer
    const Variant& v = variants[best];
    out.assign((const char*)data, (const char*)data + p0);
    const uint32_t nt = bestPlan.masterTicks;
    out.push_back((char)(nt & 0xff)); out.push_back((char)(nt >> 8));
    appendPadded(out, r, bestPlan.masterBegin + 2, (uint64_t)nt * 2);                 // volume, TPB
    if (v.masterSeqs == 3) appendPadded(out, r, bestPlan.masterBegin + 2 + (uint64_t)nt * 2, nt);
    else out.insert(out.end(), nt, (char)0xff);                                         // no BPM changes
    for (const Machine& m : bestPlan.m) {
        if (v.legacyHdr) {
            const char h[7] = { 0, 0, (char)0xff, (char)0xff, (char)(m.ticks & 0xff), (char)(m.ticks >> 8), 1 };   // always active, 1 track
            out.insert(out.end(), h, h + 7);
        } else {
            appendPadded(out, r, m.hdr, 7);
        }
        appendPadded(out, r, m.bodyBegin, m.bodyEnd - m.bodyBegin);
        if (out.size() > kMaxSong) { out.clear(); return false; }
    }
    // BPM / TPB sequence values are used as divisors: 0 would be a division by zero in mvxSystem_Tick (0xFF = "no change").
    for (uint32_t i = 0; i < nt; i++) {
        if (out[p0 + 2 + nt + i] == 0 || out[p0 + 2 + 2 * (uint64_t)nt + i] == 0) { out.clear(); return false; }
    }
    out.resize(out.size() + 16, 0);                                                    // slack for the loader's last reads
    return true;
}
