#include "mvxPlug_Grain_Track.h"
#include "mvxPlug_Grain.h"
#include "mvxLibC.h"

mvxPlugGrain_Track::mvxPlugGrain_Track(mvxPlugGrain* p)
    : parent(p), inactive(1), interval(0), center(0), posSpread(0), gainBase(0), gainSpread(0), panSpread(0),
      pitch(0), counter(0), voiceEnvPos(0)
{
    memset(&grainEnv, 0, sizeof(grainEnv)); memset(&voiceEnv, 0, sizeof(voiceEnv)); memset(grains, 0, sizeof(grains));
}

float mvxPlugGrain_Track::GetEnvelope(const GRAIN_ENVELOPE* e, uint32_t t, bool* ok)
{
    if (t < e->attack) return (float)t / (float)e->attack;
    if (t < (uint32_t)e->decay + e->attack)
        return (1.0f - (float)(t - e->attack) / (float)e->decay) * (1.0f - e->sustain) + e->sustain;
    if (t < (uint32_t)(e->hold + e->decay) + e->attack) return e->sustain;
    if (t < (uint32_t)(e->release + e->hold + e->decay) + e->attack)
        return (1.0f - (float)(int)(t - e->hold - e->decay - e->attack) / (float)e->release) * e->sustain;
    *ok = false;
    return 0.0f;
}

int mvxPlugGrain_Track::Render(float* out, int n, float gain)
{
    if (inactive != 0) return 0;
    if (n < 1) return 1;
    do {
        if (counter == 0) {
            counter = interval;
            for (int i = 0; i < 128; i++) {
                GRAIN& g = grains[i];
                if (g.active != 0) continue;
                g.active = 1;
                float pos = (posSpread * ((float)parent->ctx->rnd.mrand() / 32767.0f) + (float)(uint32_t)center) - posSpread * 0.5f;
                if (pos <= 1.0f) pos = 1.0f;
                float limit = (float)(uint32_t)parent->sampleCount;
                if (limit <= pos) pos = limit;
                g.pos = pos;
                uint32_t r = (uint32_t)parent->ctx->rnd.mrand();
                g.dir = (int8_t)(((r & 1) == 0) * 2 - 1);
                float gn = (gainSpread * ((float)parent->ctx->rnd.mrand() / 32767.0f) + gainBase) - gainSpread;
                if (gn <= 0.0f) gn = 0.0f;
                if (1.0f <= gn) gn = 1.0f;
                g.gain = gn;
                g.step = pitch;
                float ps = panSpread;
                float half = ps * 0.5f;
                float rr = (float)parent->ctx->rnd.mrand() / 32767.0f;
                g.envPos = 0;
                g.pan = (ps * rr + 0.5f) - half;
                break;
            }
        }
        float accL = 0.0f, accR = 0.0f;
        for (int i = 0; i < 128; i++) {
            GRAIN& g = grains[i];
            if (g.active == 0) continue;
            int idx = mvx_cvtt32(floor((double)g.pos));
            float s0 = ((float)(int)parent->pcm[idx] * g.gain) / 32766.0f;
            float s1 = ((float)(int)parent->pcm[idx + 1] * g.gain) / 32766.0f;
            float v = (s1 - s0) * (g.pos - (float)idx) + s0;
            bool alive = true;                               // the original passes the grain's own 'active' byte here
            float env = GetEnvelope(&grainEnv, g.envPos, &alive);
            if (!alive) g.active = 0;                        // envelope finished: the grain frees itself
            g.envPos = g.envPos + 1;
            float sample = env * v;
            double sp = (double)g.pan;
            sp = (sp < 0.0) ? std::nan("") : sqrt(sp);
            double sq = (double)(1.0f - g.pan);
            sq = (sq < 0.0) ? std::nan("") : sqrt(sq);
            float np = (float)(int)g.dir * g.step + g.pos;
            g.pos = np;
            accL = accL + (float)sq * sample;
            accR = accR + (float)sp * sample;
            const int mode = (int)parent->loopMode;
            const int cnt = (int)parent->sampleCount;
            if (mode == 1) {
                if (0.0f < np) { if ((float)(uint32_t)(cnt - 1) <= np) g.pos = 0.0f; }
                else g.pos = (float)(uint32_t)cnt - 1.0f;
            } else if (mode == 2) {
                if (0.0f < np) { if ((float)(uint32_t)(cnt - 1) <= np) { g.pos = 0.0f; g.dir = 1; } }
                else { g.dir = -1; g.pos = (float)(uint32_t)cnt - 1.0f; }
            } else if (np <= 0.0f || (float)(uint32_t)(cnt - 1) <= np) {
                g.active = 0;
            }
        }
        bool ok = true;
        float venv = GetEnvelope(&voiceEnv, voiceEnvPos, &ok);
        if (!ok) inactive = 1;
        out[0] = accL * gain * venv + out[0];
        out[1] = accR * gain * venv + out[1];
        out += 2;
        voiceEnvPos = voiceEnvPos + 1;
        counter = counter - 1;
        n = n - 1;
    } while (n != 0);
    return 1;
}

void mvxPlugGrain_Track::Reset(uint8_t note)
{
    if (note != 0xff) {
        inactive = 0;
        voiceEnvPos = 0;
        counter = 0;
        pitch = parent->noteFreq[note] / parent->noteFreq[65];
        return;
    }
    uint32_t u = (uint32_t)grainEnv.hold + (uint32_t)grainEnv.decay + grainEnv.attack;
    uint32_t p = voiceEnvPos;
    if (voiceEnvPos <= u) p = u;
    voiceEnvPos = p;
}

void mvxPlugGrain_Track::Tick()
{
    const uint8_t* b = parent->params;                 // b[k] == original parent byte at +0xc+k
    auto F = [&](int k) { return (float)b[k]; };
    interval = mvx_ftol3((double)((F(0) / 255.0f) * 88199.0f + 1.0f));
    center   = mvx_ftol3((double)((((float)(uint32_t)parent->sampleCount - 2.0f) - 1.0f) * (F(1) / 255.0f) + 1.0f));
    posSpread = (F(2) / 255.0f) * 44100.0f + 0.0f;
    gainBase  = F(3) / 255.0f + 0.0f;
    gainSpread= F(4) / 255.0f + 0.0f;
    panSpread = F(5) / 255.0f + 0.0f;
    auto T = [&](int k) { return mvx_ftol3((double)((float)pow((double)(F(k) / 255.0f), 4.0) * 440999.0f + 1.0f)); };
    grainEnv.attack  = (uint32_t)T(6);
    grainEnv.decay   = T(7);
    grainEnv.sustain = F(8) / 255.0f + 0.0f;
    grainEnv.hold    = T(9);
    grainEnv.release = T(10);
    voiceEnv.attack  = (uint32_t)T(11);
    voiceEnv.decay   = T(12);
    voiceEnv.sustain = F(13) / 255.0f + 0.0f;
    voiceEnv.hold    = T(14);
    voiceEnv.release = T(15);
}
