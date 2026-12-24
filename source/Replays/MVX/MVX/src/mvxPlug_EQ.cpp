#include "mvxPlug_EQ.h"
#include "mvxMachineList.h"

mvxPlugEQ::mvxPlugEQ(int ticks, char* data)
{
    memset(p, 0, sizeof(p));
    f0.Reset(); f1.Reset(); f2.Reset();
    td.Load(ticks, (const uint8_t*)data, mvxRowStride(MVX_EQ, 1));
}
void mvxPlugEQ::Tick()
{
    const uint8_t* r = td.Next();
    if (!r) return;
    mvxApplyRow(p, r, 9);
    if (r[3] != 0xff || r[4] != 0xff) f0.Recalc((float)p[3] + (float)p[3], (float)p[4] / 255.0f);
    if (r[5] != 0xff || r[6] != 0xff) f1.Recalc(((float)p[5] / 255.0f) * 44100.0f, (float)p[6] / 255.0f);
    if (r[7] != 0xff || r[8] != 0xff) f2.Recalc(((float)p[7] / 255.0f) * 44100.0f, (float)p[8] / 255.0f);
}
int mvxPlugEQ::Render(float* buf, int n, float)
{
    // (sic) like the original, the three filters see the interleaved L/R stream as one signal.
    // Boost branches: the gain is computed first in SSE, then Filter()*gain + input is an x87 multiply-add rounded once.
    for (int i = 0; i < n * 2; i++) {
        float x = buf[i];
        float mid, f;
        if (p[0] <= 0x80) { f = f0.Filter(x, 2);   mid = (float)p[0] * 0.0078125f * (x - f) + f; }
        else              { f = f0.Filter(x, 1);   mid = (float)((double)f * (double)(((float)(int)(p[0] - 0x80) / 127.0f) * 20.0f) + (double)x); }
        if (p[1] <= 0x80) { f = f1.Filter(mid, 4); mid = (mid - f) * (float)p[1] * 0.0078125f + f; }
        else              { f = f1.Filter(mid, 3); mid = (float)((double)f * (double)(((float)(int)(p[1] - 0x80) / 127.0f) * 20.0f) + (double)mid); }
        float out;
        if (p[2] <= 0x80) { f = f2.Filter(mid, 1); out = (float)p[2] * 0.0078125f * (mid - f) + f; }
        else              { f = f2.Filter(mid, 2); out = (float)((double)f * (double)(((float)(int)(p[2] - 0x80) / 127.0f) * 20.0f) + (double)mid); }
        buf[i] = out;
    }
    return 1;
}
