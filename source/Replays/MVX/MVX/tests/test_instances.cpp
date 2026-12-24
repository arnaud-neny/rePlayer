// Parallel instance test: songs rendered concurrently in separate mvxInstances must produce exactly what they produce alone.
// Build with -fsanitize=thread to detect any remaining shared mutable state.
#include "mvx.h"
#include <cstdio>
#include <cstring>
#include <string>
#include <thread>
#include <vector>
#include <dirent.h>

static std::vector<uint8_t> readFile(const std::string& p)
{
    std::vector<uint8_t> d; FILE* f = fopen(p.c_str(), "rb"); if (!f) return d;
    uint8_t b[65536]; size_t n; while ((n = fread(b, 1, sizeof b, f)) > 0) d.insert(d.end(), b, b + n);
    fclose(f); return d;
}
struct Player {
    mvxInstance* inst; int nextTick; uint32_t lcg; int ticks; bool ok;
    explicit Player(const std::vector<uint8_t>& song) : inst(mvxInstance_Create()), nextTick(0), lcg(12345), ticks(0), ok(false)
    {
        std::vector<char> copy(song.begin(), song.end());
        ok = mvxSystem_LoadMusic(inst, copy.data(), (int)copy.size()) != 0;          // 'copy' goes out of scope: the library keeps its own
        if (ok) mvxMixer_Init(inst);
    }
    ~Player() { mvxInstance_Destroy(inst); }
    // render the next block (same chunking as the driver); returns false when 'maxTicks' ticks have been rendered
    bool step(std::vector<float>& out, int maxTicks)
    {
        if (ticks >= maxTicks) return false;
        lcg = lcg * 1103515245u + 12345u;
        int chunk = 1 + (int)((lcg >> 8) % 1500);
        if (chunk > nextTick) chunk = nextTick;
        if (chunk > 0) { size_t o = out.size(); out.resize(o + (size_t)chunk * 2); mvxMixer_Render(inst, out.data() + o, chunk); nextTick -= chunk; }
        if (nextTick == 0) { mvxSystem_Tick(inst); nextTick = inst->SamplesPerTick; ticks++; }
        return true;
    }
};
static std::vector<float> renderAlone(const std::vector<uint8_t>& song, int maxTicks)
{
    std::vector<float> out; Player p(song); if (!p.ok) return out;
    while (p.step(out, maxTicks)) {}
    return out;
}
int main(int argc, char** argv)
{
    std::string dir = argc > 1 ? argv[1] : ".";
    int maxSecs = argc > 2 ? atoi(argv[2]) : 8;
    std::vector<std::vector<uint8_t>> songs; std::vector<std::string> names;
    if (DIR* dp = opendir(dir.c_str())) { while (dirent* e = readdir(dp)) { std::string n = e->d_name; if (n.size() > 4 && n.substr(n.size() - 4) == ".mvm") { songs.push_back(readFile(dir + "/" + n)); names.push_back(n); } } closedir(dp); }
    std::vector<int> ticks;
    for (auto& s : songs) ticks.push_back((int)((double)maxSecs * 44100.0 / (2646000.0 / (s[4] * s[5]))) + 1);

    printf("1. rendering %zu songs in isolation (%d s each)...\n", songs.size(), maxSecs);
    std::vector<std::vector<float>> alone;
    for (size_t i = 0; i < songs.size(); i++) { alone.push_back(renderAlone(songs[i], ticks[i])); if (alone.back().empty()) { printf("  %s failed to load\n", names[i].c_str()); return 1; } }

    int fails = 0;
    printf("2. all songs at once on separate threads (every song twice = %zu simultaneous instances)...\n", songs.size() * 2);
    std::vector<std::vector<float>> par(songs.size() * 2);
    { std::vector<std::thread> th;
      for (size_t k = 0; k < par.size(); k++) th.emplace_back([&, k]() { par[k] = renderAlone(songs[k % songs.size()], ticks[k % songs.size()]); });
      for (auto& t : th) t.join(); }
    for (size_t k = 0; k < par.size(); k++) {
        const auto& ref = alone[k % songs.size()];
        bool same = par[k].size() == ref.size() && memcmp(par[k].data(), ref.data(), ref.size() * 4) == 0;
        if (!same) { printf("  MISMATCH: %s (thread %zu)\n", names[k % songs.size()].c_str(), k); fails++; }
    }
    printf("   %s\n", fails ? "differences found" : "all identical to the isolated renders");

    printf("3. two instances of one song interleaved block-by-block on a single thread...\n");
    { size_t i = songs.size() - 1; Player a(songs[i]), b(songs[0]); std::vector<float> oa, ob; bool ra = true, rb = true;
      std::vector<float> ob_ref = renderAlone(songs[0], ticks[i] < ticks[0] ? ticks[i] : ticks[0]);
      while (ra || rb) { if (ra) ra = a.step(oa, ticks[i]); if (rb) rb = b.step(ob, ticks[0]); }
      bool sa = oa.size() == alone[i].size() && memcmp(oa.data(), alone[i].data(), oa.size() * 4) == 0;
      bool sb = ob.size() == alone[0].size() && memcmp(ob.data(), alone[0].data(), ob.size() * 4) == 0;
      printf("   %s: %s    %s: %s\n", names[i].c_str(), sa ? "identical" : "MISMATCH", names[0].c_str(), sb ? "identical" : "MISMATCH"); fails += !sa + !sb; (void)ob_ref; }

    printf("4. re-using one instance for several songs, load/free/load...\n");
    { mvxInstance* inst = mvxInstance_Create();
      for (size_t i = 0; i < songs.size() && i < 4; i++) {
          std::vector<char> c(songs[i].begin(), songs[i].end());
          if (!mvxSystem_LoadMusic(inst, c.data(), (int)c.size())) { printf("   load failed\n"); fails++; continue; }
          mvxMixer_Init(inst); std::vector<float> out((size_t)inst->SamplesPerTick * 2); mvxSystem_Tick(inst); mvxMixer_Render(inst, out.data(), inst->SamplesPerTick); mvxMixer_DeInit(inst); mvxSystem_FreeMusic(inst);
      }
      mvxInstance_Destroy(inst); printf("   ok\n"); }
    printf("\n%s\n", fails ? "FAILED" : "PASSED");
    return fails ? 1 : 0;
}
