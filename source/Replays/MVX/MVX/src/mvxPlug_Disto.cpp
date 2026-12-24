#include "mvxPlug_Disto.h"
#include "mvxMachineList.h"

mvxPlugDisto::mvxPlugDisto(int ticks, char* data) { memset(p, 0, sizeof(p)); td.Load(ticks, (const uint8_t*)data, mvxRowStride(MVX_DISTO, 1)); }
void mvxPlugDisto::Tick() { if (const uint8_t* r = td.Next()) mvxApplyRow(p, r, 2); }
int mvxPlugDisto::Render(float* buf, int n, float gain)
{
    const float clip  = (float)p[1] / 255.0f;
    const float drive = (float)p[0] / 25.5f + 1.0f;
    const float nclip = -clip;
    for (int i = 0; i < n * 2; i++) {
        float v = (buf[i] / gain) * drive;
        float hi = (v <= clip) ? v : clip;        // minps(clip, v)
        float lo = (nclip <= hi) ? hi : nclip;    // maxps(-clip, hi)
        buf[i] = lo * gain;
    }
    return 1;
}
