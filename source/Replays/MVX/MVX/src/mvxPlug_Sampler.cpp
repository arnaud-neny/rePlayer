#include "mvxPlug_Sampler.h"
#include "mvxMachineList.h"
#include "mvxACMDecompress.h"

mvxPlugSampler::mvxPlugSampler(mvxContext* ctx_, int ticks, char* data, int tracks_) : ctx(ctx_), tracks(tracks_), numSamples(0)
{
    memset(params, 0, sizeof(params));
    memset(flags, 0, sizeof(flags));
    memset(samples, 0, sizeof(samples));
    for (int i = 0; i < 0xff; i++) {
        float e = (float)((i & 0xf) + (i >> 4) * 12 - 1) / 12.0f;
        noteFreq[i] = (float)(pow(2.0, (double)e) * 16.3516);
    }
    // Stream: [count] then count x ([slot][compressedSize][sampleCount][20-byte GSM610 format][compressed data]), then the tick rows.
    const uint8_t* p = (const uint8_t*)data;
    numSamples = *p++;
    for (int k = 0; k < numSamples; k++) {
        const int slot = p[0];
        uint32_t csize, count;
        memcpy(&csize, p + 1, 4); memcpy(&count, p + 5, 4);
        p += 0x1d;
        if (slot < 10) {
            SAMPLER_SAMPLE& S = samples[slot];
            delete[] S.pcm; delete[] S.compressed;                 // a corrupt file may define a slot twice
            memcpy(S.wfx, p - 0x14, 20);
            S.compressedSize = csize;
            S.pcmBytes = count;
            S.compressed = new uint8_t[csize + 1];
            memcpy(S.compressed, p, csize);
            S.pcm = new int16_t[(size_t)count + 16]();          // +padding: the original reads one sample past the end
            Uncompress(slot);
        }
        p += csize;
    }
    td.Load(ticks, p, 5 * tracks);
    for (int i = 0; i < tracks * 2; i++) voices.push_back(new mvxPlugSampler_Track(this));
}

mvxPlugSampler::~mvxPlugSampler()
{
    for (auto* v : voices) delete v;
    for (int k = 0; k < 11; k++) { delete[] samples[k].pcm; delete[] samples[k].compressed; }
}

// Decode one slot's GSM 6.10 data to 16-bit PCM through the Windows ACM.
void mvxPlugSampler::Uncompress(int slot)
{
    SAMPLER_SAMPLE& S = samples[slot];
    uint32_t used = 0;
    mvxACMDecompress(ctx, S.wfx, S.compressed, S.compressedSize, S.pcm, S.pcmBytes * 2, &used);
    S.pcmBytes = used;                                           // from here on: decoded size in bytes
}

void mvxPlugSampler::CheckNewNotes()
{
    for (int t = 0; t < tracks; t++) {
        SAMPLER_PARAMS* p = &params[t];
        int& fA = flags[2 * t];
        int& fB = flags[2 * t + 1];
        mvxPlugSampler_Track* A = voices[2 * t];
        mvxPlugSampler_Track* B = voices[2 * t + 1];
        if (p->note == 0xff) {
            if (fA != 0) A->Reset(p);
            if (fB != 0) B->Reset(p);
        } else if (p->note != 0) {
            if (fA == 0) {
                if (fB == 0) A->Reset(p);
                else { A->Reset(p); if (B->fade == 0) B->fade = 200; }
                fA = 1;
            } else {
                if (A->fade == 0) A->fade = 200;
                B->Reset(p);
                fB = 1;
            }
            p->note = 0;
        }
    }
}

void mvxPlugSampler::Tick()
{
    if (td.cur < td.numTicks) {
        const uint8_t* row = td.Next();
        memcpy(params, row, (size_t)tracks * 5);                 // copied as-is: no 0xFF "unchanged" rule in this machine
        CheckNewNotes();
    }
}

int mvxPlugSampler::Render(float* buf, int n, float gain)
{
    memset(buf, 0, (size_t)n * 8);
    int ret = 0;
    for (int i = 0; i < tracks * 2; i++) {
        mvxPlugSampler_Track* v = voices[i];
        if (v->active != 0 && flags[i] != 0) { v->Render(buf, n, gain); ret = 1; }
        flags[i] = voices[i]->active;
    }
    return ret;
}
