#include "mvxPlug_Formant.h"
#include "mvxCommon_OscTab.h"
#include "mvxEnvelope.h"

// FORMANT_SETUP[11] = { u16 freq1, u16 freq2, u8 q1, u8 q2, u8 noiseMix, u8 pad, u16 envDivisor }, 10 bytes each.
static const uint8_t setup[120] = {
    0xf8,0x0c,0x48,0x12,0xe3,0xe3,0x00,0x00,0xff,0xff,  0x60,0x09,0x28,0x1e,0xf1,0xf1,0x00,0x00,0xff,0xff,
    0x60,0x04,0xd8,0x22,0xf1,0xf1,0x00,0x00,0xff,0xff,  0xc0,0x08,0xd0,0x0c,0xf1,0xf1,0x00,0x00,0xff,0xff,
    0x40,0x06,0x30,0x11,0xf1,0xf1,0x00,0x00,0xff,0xff,  0xa0,0x0a,0x78,0x14,0xf1,0xf1,0x00,0x00,0xff,0xff,
    0xb0,0x0e,0xb4,0x14,0xf1,0xf1,0x00,0x00,0xff,0xff,  0xd0,0x07,0x14,0x1d,0xf1,0xf1,0x00,0x00,0xff,0xff,
    0x50,0x19,0xe0,0x2e,0xf1,0xdc,0xff,0x00,0x0a,0x00,  0x00,0x7d,0x40,0x9c,0xf1,0xdc,0xff,0x00,0xbe,0x00,
    0xc0,0x03,0x40,0x06,0xbe,0xf0,0x00,0x00,0xff,0xff,
    0,0,0,0,0,0,0,0,0,0                                  // (index 11 reads past the original table)
};
static inline uint16_t u16at(int off) { uint16_t v; memcpy(&v, setup + off, 2); return v; }

mvxPlugFormant::mvxPlugFormant(mvxContext* ctx_) : ctx(ctx_), inc1(0), inc2(0), ph1(0), ph2(0), envT(0), envInc(0), pending(0xff)
{
    memset(p, 0, sizeof(p));
    for (int i = 0; i < 0xff; i++)
        noteFreq[i] = (float)(pow(2.0, (double)((i & 0xf) + (i >> 4) * 12 - 1) / 12.0) * 16.3516);   // (double division here, unlike the other machines)
    ctx->InitTables();
}
mvxPlugFormant::mvxPlugFormant(mvxContext* ctx_, int ticks, char* data) : ctx(ctx_), inc1(0), inc2(0), ph1(0), ph2(0), envT(0), envInc(0), pending(0)
{
    memset(p, 0, sizeof(p)); memset(noteFreq, 0, sizeof(noteFreq));
    td.Load(ticks, (const uint8_t*)data, 7);
}

void mvxPlugFormant::Tick() { if (td.cur < td.numTicks) td.cur++; }     // (sic) the original only advances the counter

int mvxPlugFormant::Render(float* buf, int n, float gain)
{
    if (pending == 0xff) { memset(buf, 0, (size_t)n * 8); return 1; }
    if (pending != 0) {
        p[5] = (uint8_t)pending;
        float f = noteFreq[pending & 0xff];
        inc1 = (f * 0.5f) / 44100.0f;
        double g = pow(1.0594631433486938, (double)((float)((int)p[4] - 128) * 0.0078125f));
        envT = 0.0f;
        pending = 0;
        inc2 = (((float)g * f) * 0.5f) / 44100.0f;
        ph1 = 0.0; ph2 = 0.0;
    }
    const float vol1 = (float)p[2] / 255.0f;
    const float vol2 = (float)p[3] / 255.0f;
    if (p[6] > 0xb) p[6] = 0;
    const int e = p[6] * 10;
    f1.Recalc((float)u16at(e),     (float)setup[e + 4] * 0.00390625f);
    f2.Recalc((float)u16at(e + 2), (float)setup[e + 5] * 0.00390625f);
    const float mix = (float)setup[e + 6] * 0.00390625f;
    envInc = (256.0f / (float)u16at(e + 8)) / 44100.0f;
    const float inv = 1.0f - mix;
    for (int i = 0; i < n; i++) {
        float o1 = ctx->osc.GetSample((float)ph1, p[0]);
        float o2 = ctx->osc.GetSample((float)ph2, p[1]);
        float r  = ctx->randtab.GetRand();
        float s  = ((r - 0.5f) * mix + (o2 * vol2 + o1 * vol1) * 0.5f * inv) * gain;
        float a  = f1.Filter(s, 3);
        float b  = f2.Filter(s, 3);
        float env = ctx->env.GetEnvPoint(envT, 0xffff);
        float out = env * (b + a);
        buf[0] = out; buf[1] = out; buf += 2;
        ph1 = (double)inc1 + ph1;
        ph2 = (double)inc2 + ph2;
        envT = envInc + envT;
    }
    return 1;
}
