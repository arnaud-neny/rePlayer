#include "mvxPlug_Grain.h"
#include "mvxMachineList.h"
#include "mvxACMDecompress.h"

mvxPlugGrain::mvxPlugGrain(mvxContext* ctx_, int ticks, char* data, int tracks_)
    : ctx(ctx_), tracks(tracks_), pcm(nullptr), sampleCount(0), compressed(0), compressedSize(0), compressedData(nullptr), loopMode(0)
{
    memset(params, 0, sizeof(params)); memset(notes, 0, sizeof(notes)); memset(toggle, 0, sizeof(toggle)); memset(wfx, 0, sizeof(wfx));
    for (int i = 0; i < 0xff; i++) {
        float e = (float)((i & 0xf) + (i >> 4) * 12 - 1) / 12.0f;
        noteFreq[i] = (float)(pow(2.0, (double)e) * 16.3516);
    }
    // Stream: [20-byte format][loopMode u8][compressed u8][u32 n] then
    //   raw:        n x PCM16                              (header 0x1a)
    //   compressed: [u32 sampleCount][n bytes of GSM 6.10] (header 0x1e)
    // followed by the tick rows (16 global bytes + 1 note byte per track).
    const uint8_t* p = (const uint8_t*)data;
    memcpy(wfx, p, 20);
    loopMode   = p[0x14];
    compressed = p[0x15];
    uint32_t n; memcpy(&n, p + 0x16, 4);
    if (compressed == 0) {
        sampleCount = n;
        pcm = new int16_t[(size_t)n + 16]();
        memcpy(pcm, p + 0x1a, (size_t)n * 2);
        p += 0x1a + (size_t)n * 2;
    } else {
        compressedSize = n;
        memcpy(&sampleCount, p + 0x1a, 4);
        compressedData = new uint8_t[(size_t)n + 1];
        memcpy(compressedData, p + 0x1e, n);
        pcm = new int16_t[(size_t)sampleCount + 10000 + 16]();
        Uncompress();
        p += 0x1e + (size_t)n;
    }
    td.Load(ticks, p, mvxRowStride(MVX_GRAIN, tracks));
    for (int i = 0; i < tracks * 2; i++) voices.push_back(new mvxPlugGrain_Track(this));
}

mvxPlugGrain::~mvxPlugGrain()
{
    for (auto* v : voices) delete v;
    delete[] pcm; delete[] compressedData;
}

// Decode the GSM 6.10 sample to 16-bit PCM through the Windows ACM.
void mvxPlugGrain::Uncompress()
{
    uint32_t used = 0;
    mvxACMDecompress(ctx, wfx, compressedData, compressedSize, pcm, 0x4e20 + sampleCount * 2, &used);
}

void mvxPlugGrain::CheckNewNotes()
{
    for (int t = 0; t < tracks; t++) {
        uint8_t note = notes[t];
        mvxPlugGrain_Track* A = voices[2 * t];
        mvxPlugGrain_Track* B = voices[2 * t + 1];
        if (note == 0xff) {
            if (A->inactive == 0) A->Reset(0xff);
            if (B->inactive == 0) B->Reset(note);
        } else if (note != 0) {
            int tg = toggle[t];
            voices[2 * t + tg]->Reset(0xff);
            voices[2 * t + 1 - tg]->Reset(note);
            notes[t] = 0;
            toggle[t] = (uint8_t)(1 - tg);
        }
    }
}

void mvxPlugGrain::Tick()
{
    const uint8_t* r = td.Next();
    if (!r) return;
    for (int k = 0; k < 16; k++) if (r[k] != 0xff) params[k] = r[k];
    for (int t = 0; t < tracks; t++) {
        if (r[0x10 + t] != 0) notes[t] = r[0x10 + t];
        voices[2 * t]->Tick();
        voices[2 * t + 1]->Tick();
    }
    CheckNewNotes();
}

int mvxPlugGrain::Render(float* buf, int n, float gain)
{
    memset(buf, 0, (size_t)n * 8);
    if (pcm == nullptr) return 0;
    for (int i = 0; i < tracks * 2; i++) voices[i]->Render(buf, n, gain);
    return 1;
}
