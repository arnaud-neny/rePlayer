#include "mvxPlug_Drum.h"
#include "mvxMachineList.h"
#include "mvxCommon_OscTab.h"
#include "mvxEnvelope.h"

mvxPlugDrum::mvxPlugDrum(mvxContext* ctx_, int ticks, char* data)
    : ctx(ctx_)
{ td.Load(ticks, (const uint8_t*)data, mvxRowStride(MVX_DRUM, 1));
}

void mvxPlugDrum::Tick()
{
        const uint8_t* r = td.Next();
        if (!r) return;
        mvxApplyRow(p, r, 17);
}

int mvxPlugDrum::Render(float* buf, int n, float gain)
{
        const float k255 = 255.0f, k256 = 256.0f, k44100 = 44100.0f;
        if (p[14] != 0) {                                   // kick trigger
            uint8_t t = p[14];
            kPhase = 0.0f; kPitchT = 0.0f; kAmpT = 0.0f; p[14] = 0;
            kAmp = (float)t / k255;
            kPitchInc = (k256 / (float)p[2]) / k44100;
            kAmpInc   = (k256 / (float)p[4]) / k44100;
        }
        if (p[15] != 0) {                                   // snare trigger
            uint8_t t = p[15];
            sPhase = 0.0f; sPitchT = 0.0f; sAmpT = 0.0f; p[15] = 0;
            sAmp = (float)t / k255;
            sMix = (float)p[7] * 0.00390625f;
            sPitchInc = (k256 / (float)p[8]) / k44100;
            sAmpInc   = (k256 / (float)p[10]) / k44100;
        }
        if (p[16] != 0) {                                   // hat trigger
            uint8_t t = p[16];
            hAmpT = 0.0f; p[16] = 0;
            hAmp = (float)t / k255;
            hAmpInc = (k256 / (float)p[12]) / k44100;
        }
        float fEnd   = (float)p[1] * 21.5f;
        float fStart = (float)p[0] * 21.5f;
        float fSnare = (float)p[6] * 21.5f;
        int ret = 0, anyActive = 0;
        float kFreq = 0.0f, sFreq = 0.0f;
        for (int i = 0; i < n; i++) {
            if ((i & 7) == 0) {
                float e = ctx->env.GetEnvPoint(kPitchT, (uint16_t)((uint16_t)p[3] << 8));
                kFreq = (float)((double)e * (double)(fEnd - fStart) + (double)fEnd);   // x87: no intermediate rounding
                e = ctx->env.GetEnvPoint(sPitchT, (uint16_t)((uint16_t)p[9] << 8));
                sFreq = (float)((double)e * (double)fSnare);
                ret = anyActive;
            }
            float kick = 0.0f;
            if (kAmpT <= 1.0f) {
                float s = ctx->osc.GetSample(kPhase, 0);
                float e = ctx->env.GetEnvPoint(kAmpT, (uint16_t)((uint16_t)p[5] << 8));
                ret = 1; anyActive = 1;
                kick = e * s * kAmp;
            }
            float hat = 0.0f;
            if (hAmpT <= 1.0f) {
                float r = ctx->randtab.GetRand() - 0.5f;
                float e = ctx->env.GetEnvPoint(hAmpT, (uint16_t)((uint16_t)p[13] << 8));
                ret = 1; anyActive = 1;
                hat = e * (r + r) * hAmp;
            }
            float snare = 0.0f;
            if (sAmpT <= 1.0f) {
                float r = ctx->randtab.GetRand() - 0.5f;
                float s = ctx->osc.GetSample(sPhase, 0);
                float m = sMix;
                float e = ctx->env.GetEnvPoint(sAmpT, (uint16_t)((uint16_t)p[11] << 8));
                ret = 1; anyActive = 1;
                snare = e * ((r + r) * (1.0f - m) + m * s) * sAmp;
            }
            float out = (hat + kick + snare) * gain;
            buf[0] = out; buf[1] = out; buf += 2;
            float kInc = (kFreq * 0.5f) / k44100;
            kAmpT = kAmpInc + kAmpT;
            kPitchT = kPitchT + kPitchInc;
            kPhase = kInc + kPhase;
            sPitchT = sPitchInc + sPitchT;
            sAmpT = sAmpInc + sAmpT;
            sPhase = (sFreq * 0.5f) / k44100 + sPhase;
            hAmpT = hAmpInc + hAmpT;
        }
        return ret;
}

