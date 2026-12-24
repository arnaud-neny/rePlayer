// Loader safety tests. Build with -fsanitize=address,undefined: every song is handed to mvxSystem_LoadMusic in an EXACTLY-sized heap buffer,
// so any read outside [data, data+size) is reported. LoadMusic must either return 1 (and the song must then be usable) or return 0 -
// never crash, never read out of bounds.
#include "mvx.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>
#include <dirent.h>

static std::vector<uint8_t> readFile(const std::string& p)
{
    std::vector<uint8_t> d; FILE* f = fopen(p.c_str(), "rb"); if (!f) return d;
    uint8_t b[65536]; size_t n; while ((n = fread(b, 1, sizeof b, f)) > 0) d.insert(d.end(), b, b + n);
    fclose(f); return d;
}
static int g_fail = 0, g_loaded = 0, g_rejected = 0;
// returns LoadMusic's result; the data lives in its own allocation of exactly 'size' bytes
static int tryLoad(mvxInstance* inst, const uint8_t* src, size_t size)
{
    char* buf = new char[size ? size : 1];
    if (size) memcpy(buf, src, size);
    int r = mvxSystem_LoadMusic(inst, buf, (int)size);
    delete[] buf;                                    // the library must have copied what it needs
    return r;
}
static void expect(bool cond, const char* what) { if (!cond) { printf("  FAIL: %s\n", what); g_fail++; } }

int main(int argc, char** argv)
{
    std::string dir = argc > 1 ? argv[1] : ".";
    std::vector<std::string> files;
    if (DIR* dp = opendir(dir.c_str())) { while (dirent* e = readdir(dp)) { std::string n = e->d_name; if (n.size() > 4 && n.substr(n.size() - 4) == ".mvm") files.push_back(dir + "/" + n); } closedir(dp); }
    mvxInstance* inst = mvxInstance_Create();

    // ---- trivially invalid input
    expect(mvxSystem_LoadMusic(inst, nullptr, 100) == 0, "null data rejected");
    { char x[4] = {0}; expect(mvxSystem_LoadMusic(inst, x, 0) == 0, "size 0 rejected"); expect(mvxSystem_LoadMusic(inst, x, -5) == 0, "negative size rejected"); expect(mvxSystem_LoadMusic(inst, x, 4) == 0, "4 bytes rejected"); }
    { std::vector<uint8_t> z(5000, 0); expect(tryLoad(inst, z.data(), z.size()) == 0, "all zeros rejected"); }
    { std::vector<uint8_t> z(5000, 0xff); expect(tryLoad(inst, z.data(), z.size()) == 0, "all 0xFF rejected"); }
    { srand(1); std::vector<uint8_t> z(100000); for (auto& b : z) b = (uint8_t)rand(); int ok = 0; for (int k = 0; k < 200; k++) { for (auto& b : z) b = (uint8_t)rand(); ok += tryLoad(inst, z.data(), z.size()); } expect(ok == 0, "random noise rejected"); }

    for (const std::string& path : files) {
        std::vector<uint8_t> d = readFile(path);
        printf("%s (%zu bytes)\n", path.c_str(), d.size());
        expect(tryLoad(inst, d.data(), d.size()) == 1, "original song loads");
        if (inst->NumMachines == 0) continue;
        const int songBytes = inst->SongBytes;
        expect(songBytes > 0 && (size_t)songBytes <= d.size(), "SongBytes is within the data");
        mvxSystem_FreeMusic(inst);
        if ((size_t)songBytes < d.size()) {       // the file carries unrelated payload after the song (invoke.mvm): it must be ignored
            std::vector<uint8_t> m(d.begin(), d.begin() + songBytes);
            srand(99); for (int k = 0; k < 20000; k++) m.push_back((uint8_t)rand());
            expect(tryLoad(inst, m.data(), m.size()) == 1, "song followed by random payload loads");
            expect(inst->SongBytes == songBytes, "SongBytes excludes the payload");
            mvxSystem_FreeMusic(inst);
        }

        // ---- targeted corruptions of the header (each must be rejected, never crash)
        auto mut = [&](size_t off, uint8_t v, const char* what) { if (off < d.size()) { std::vector<uint8_t> m = d; m[off] = v; expect(tryLoad(inst, m.data(), m.size()) == 0, what); } };
        const int n = d[10];
        mut(10, 0, "0 machines rejected");
        mut(4, 0, "BPM 0 rejected"); mut(5, 0, "TPB 0 rejected");
        mut(11, 3, "machine 0 not a master rejected");
        mut(11 + 1, 0x7e, "unknown machine id rejected");
        mut(11 + n, (uint8_t)n, "machine order index out of range rejected");
        mut(11 + 2 * n + 1, (uint8_t)n, "connection source out of range rejected");
        mut(11 + 2 * n + 2, 200, "connection destination out of range rejected");

        // ---- truncations: must never crash / read out of bounds; either rejected or (tail of zeros) accepted
        int ok = 0, bad = 0;
        const size_t steps = 150;
        for (size_t k = 0; k <= steps; k++) {
            size_t len = d.size() * k / steps;
            int r = tryLoad(inst, d.data(), len); if (r) { ok++; mvxSystem_FreeMusic(inst); } else bad++;
        }
        // ---- random corruption
        srand(12345);
        for (int k = 0; k < 400; k++) {
            std::vector<uint8_t> m = d;
            int flips = 1 + rand() % 8;
            for (int f = 0; f < flips; f++) m[(size_t)rand() % (m.size() < 4000 ? m.size() : 4000)] = (uint8_t)rand();   // concentrate on headers
            if (rand() % 3 == 0) m.resize(m.size() - (size_t)rand() % (m.size() / 4));
            int r = tryLoad(inst, m.data(), m.size()); if (r) { ok++; mvxSystem_FreeMusic(inst); } else bad++;
        }
        printf("   truncations/corruptions: %d loaded, %d rejected\n", ok, bad);
        g_loaded += ok; g_rejected += bad;
    }
    mvxInstance_Destroy(inst);
    printf("\n%s: %d failures (%d accepted, %d rejected variants)\n", g_fail ? "FAILED" : "PASSED", g_fail, g_loaded, g_rejected);
    return g_fail ? 1 : 0;
}
