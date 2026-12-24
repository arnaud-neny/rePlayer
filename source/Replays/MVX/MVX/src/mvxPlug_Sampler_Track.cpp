#include "mvxPlug_Sampler_Track.h"
#include "mvxPlug_Sampler.h"

mvxPlugSampler_Track::mvxPlugSampler_Track(mvxPlugSampler* p)
    : parent(p), fade(0), active(0), delay(0), pos(0.0f), inc(0.0f), vol(0.0f), sampleIdx(0), volByte(0), effect(0), effectParam(0) {}

int mvxPlugSampler_Track::Render(float* out, int n, float gain)
{
    if (sampleIdx > 10 || parent->samples[sampleIdx].pcm == nullptr) { active = 0; return 0; }
    const SAMPLER_SAMPLE* S = &parent->samples[sampleIdx];
    int i = 0;
    if (n < 1) return 1;
    do {
        if (delay < 1) {
            double fl = floor((double)pos);
            uint32_t u = (uint32_t)mvx_cvtt32(fl);
            uint32_t last = (S->pcmBytes >> 1) - 1;
            uint32_t v = (u < last) ? u : last;          // (sic) the original uses min(u, last) here, so there is NO interpolation
            float s0 = ((float)(int)S->pcm[u] * gain) / 32767.0f;
            float s1 = ((float)(int)S->pcm[v] * gain) / 32767.0f;
            float s = (((s1 - s0) * (pos - (float)(uint32_t)u)) + s0) * vol;
            out[0] = s + out[0];
            out[1] = s + out[1];
            float old = pos;
            pos = inc + old;
            S = &parent->samples[sampleIdx];
            if ((float)(uint32_t)(S->pcmBytes >> 1) < inc + old) { active = 0; return 1; }
        } else {
            delay = delay - 1;
        }
        out += 2;
        i++;
    } while (i < n);
    return 1;
}

void mvxPlugSampler_Track::Reset(const SAMPLER_PARAMS* p)
{
    pos = 0.0f;
    volByte = p->volume;
    effectParam = p->effectParam;
    effect = p->effect;
    if (p->note == 0xff) { active = 0; return; }
    if (p->note != 0) {
        delay = 0;
        sampleIdx = p->sample;
        if (sampleIdx == 0xff) active = 0;
        if (volByte == 0) volByte = 0x80;
        if (effect != 0xff && effectParam != 0xff) {
            if (effect == 0x9)
                pos = (float)(int)((parent->samples[sampleIdx].pcmBytes >> 1) * (uint32_t)effectParam) / 255.0f;     // 9xx sample offset
            else if (effect == 0xed)
                delay = (int)effectParam * 0xff;                                                                       // EDx note delay
        }
    }
    uint32_t rate; memcpy(&rate, parent->samples[sampleIdx].wfx + 4, 4);                                               // nSamplesPerSec
    inc = (parent->noteFreq[p->note] / parent->noteFreq[65]) * ((float)rate / 44100.0f);
    vol = (float)volByte * 0.0078125f;
    active = 1;
}
