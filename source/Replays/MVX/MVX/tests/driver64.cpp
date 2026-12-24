// Test driver: reads  u32 nticks (bit 31 = emit 16-bit ClipBuffer output instead of floats), u32 songsize, song bytes  from stdin and
// writes the rendered stereo samples to stdout. Same tick/render loop as the original playback thread (minus DirectSound).
#include "mvx.h"
#include <cstdio>
#include <vector>
#ifdef _WIN32
#include <io.h>
#include <fcntl.h>
#endif
int main(int argc, char** argv)
{
#ifdef _WIN32
    _setmode(_fileno(stdin), _O_BINARY); _setmode(_fileno(stdout), _O_BINARY);
#endif
    uint32_t hdr[2];
    if (fread(hdr, 4, 2, stdin) != 2) return 1;
    uint32_t nticks = hdr[0], size = hdr[1]; bool clip = (nticks & 0x80000000u) != 0; nticks &= 0x7fffffffu;
    std::vector<uint8_t> song(size);
    if (size && fread(song.data(), 1, size, stdin) != size) return 1;
    mvxInstance* inst = mvxInstance_Create();
    if (!mvxSystem_LoadMusic(inst, (char*)song.data(), (int)size)) { fprintf(stderr, "LoadMusic failed\n"); mvxInstance_Destroy(inst); return 2; }
    mvxMixer_Init(inst);
    std::vector<float> out(1 << 14);
    int nextTick = 0; uint32_t lcg = 12345, ticks = 0;
    while (ticks < nticks) {
        lcg = lcg * 1103515245u + 12345u;
        int chunk = 1 + (int)((lcg >> 8) % 1500);
        if (chunk > nextTick) chunk = nextTick;
        if (chunk > 0) {
            mvxMixer_Render(inst, out.data(), chunk);
            if (clip) { std::vector<short> sh((size_t)chunk * 2); mvxSystem_ClipBuffer(inst, out.data(), sh.data(), chunk * 2); fwrite(sh.data(), 2, sh.size(), stdout); }
            else fwrite(out.data(), 4, (size_t)chunk * 2, stdout);
            nextTick -= chunk;
        }
        if (nextTick == 0) { mvxSystem_Tick(inst); nextTick = inst->SamplesPerTick; ticks++; }
    }
    mvxInstance_Destroy(inst);
    return 0;
}
