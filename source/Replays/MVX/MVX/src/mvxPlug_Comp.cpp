#include "mvxPlug_Comp.h"
#include "mvxMachineList.h"

mvxPlugComp::mvxPlugComp(int ticks, char* data) { memset(p, 0, sizeof(p)); td.Load(ticks, (const uint8_t*)data, mvxRowStride(MVX_COMP, 1)); }
void mvxPlugComp::Tick() { if (const uint8_t* r = td.Next()) mvxApplyRow(p, r, 3); }
int mvxPlugComp::Render(float* buf, int n, float gain)
{
    const float thr = (float)p[0] / 255.0f;
    const float amt = ((float)p[2] / 255.0f) * 20.0f;
    for (int i = 0; i < n * 2; i++) {
        float x = buf[i] / gain;
        float a = fabsf(x);
        if (thr < a) a = (a - thr) / (float)p[1] + thr;
        float sign = (0.0f <= buf[i] / gain) ? 1.0f : -1.0f;
        buf[i] = a * amt * sign * gain;
    }
    return 1;
}
