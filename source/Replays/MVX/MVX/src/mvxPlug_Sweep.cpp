#include "mvxPlug_Sweep.h"
#include "mvxMachineList.h"
#include "mvxCommon_OscTab.h"
#include "mvxEnvelope.h"

mvxPlugSweep::mvxPlugSweep(mvxContext* ctx_, int ticks, char* data)
    : ctx(ctx_)
{
        memset((void*)&cur, 0, sizeof(cur)); memset((void*)&prev, 0, sizeof(prev));   // original memset(this+4,0,0xec) wipes filter state too
        td.Load(ticks, (const uint8_t*)data, mvxRowStride(MVX_SWEEP, 1));
        for (int i = 0; i < 0xff; i++) {
            float e = (float)((i & 0xf) + (i >> 4) * 12 - 1) / 12.0f;
            noteFreq[i] = (float)(pow(2.0, (double)e) * 16.3516);
        }
        pending = 0xff;
        cur.wave1 = 2;
        cur.inc2 = 0; cur.inc1 = 0;
}

void mvxPlugSweep::Tick()
{
        const uint8_t* r = td.Next();
        if (!r) return;
        for (int j = 0; j < 10; j++) if (r[j] != 0xff) cur.par[j] = r[j];
        if (r[10] != 0) pending = r[10];
}

int mvxPlugSweep::Render(float* buf, int n, float gain)
{
        uint32_t pend = pending;
        if (pend == 0xff) {                                 // note off: let the old voice fade out
            pending = 0;
            prev = cur;
            prev.fade = 600;
            cur.note = 0;
            cur.active = 0;
        } else if (pend != 0) {                             // note on
            prev = cur;
            cur.note = (uint8_t)pend;
            prev.fade = 600;
            cur.fade = 0;
            float f = noteFreq[pend & 0xff];
            cur.inc1 = (f * 0.5f) / 44100.0f;
            float g = (float)pow(1.0594631433486938, (double)((float)((int)cur.par[4] - 128) * 0.0078125f));
            cur.note = 0;
            pending = 0;
            cur.envT = 0.0f;
            cur.attack = 0;
            cur.active = 1;
            cur.inc2 = (g * f * 0.5f) / 44100.0f;
            cur.ph2 = 0.0; cur.ph1 = 0.0;
            cur.flt.Reset();
        }
        cur.vol1 = (float)cur.par[2] / 255.0f;
        cur.vol2 = (float)cur.par[3] / 255.0f;
        cur.envInc = (256.0f / (float)cur.par[8]) / 44100.0f;
        cur.cutBase = (float)cur.par[6] * 86.47059f;
        cur.res = (float)cur.par[7] * 0.00390625f;
        cur.envAmt = (float)cur.par[9] * 100.0f;
        for (int i = 0; i < n; i++) {
            buf[1] = 0.0f; buf[0] = 0.0f;
            if (prev.active != 0 && prev.fade != 0) renderSample(prev, buf, gain);
            if (cur.active != 0) renderSample(cur, buf, gain);
            buf += 2;
        }
        return 1;
}

void mvxPlugSweep::renderSample(Voice& v, float* out, float gain)
{
        float s1 = ctx->osc.GetSample((float)v.ph1, v.wave1);
        float vol1 = v.vol1;
        float s2 = ctx->osc.GetSample((float)v.ph2, v.wave2);
        float s = (s2 * v.vol2 + s1 * vol1) * 0.5f * gain;
        if (v.fade != 0) {
            uint32_t f = v.fade; v.fade = f - 1;
            s = s * ((float)f / 600.0f);
        }
        if (v.attack < 0x3c) {
            uint32_t a = v.attack; v.attack = a + 1;
            s = ((float)(int32_t)a / 60.0f) * s;
        }
        if (v.filtMode != 0) {
            float e;
            if (1.0f < v.envT) e = 0.0f;
            else e = ctx->env.GetEnvPoint(v.envT, 0xffff) * v.envAmt;
            float cut = 22050.0f;
            if (e + v.cutBase <= 22050.0f) cut = e + v.cutBase;
            v.flt.Recalc(cut, v.res);
        }
        float o = v.flt.Filter(s, v.filtMode);
        out[0] = o + out[0];
        out[1] = o + out[1];
        v.envT = v.envInc + v.envT;
        v.ph1 = (double)v.inc1 + v.ph1;
        v.ph2 = (double)v.inc2 + v.ph2;
}

