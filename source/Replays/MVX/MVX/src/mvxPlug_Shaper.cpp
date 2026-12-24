#include "mvxPlug_Shaper.h"
#include "mvxMachineList.h"

mvxPlugShaper::mvxPlugShaper(int ticks, char* data) { memset(p, 0, sizeof(p)); td.Load(ticks, (const uint8_t*)data, mvxRowStride(MVX_SHAPER, 1)); }
void mvxPlugShaper::Tick() { if (const uint8_t* r = td.Next()) mvxApplyRow(p, r, 3); }
int mvxPlugShaper::Render(float* buf, int n, float gain)
{
    const float d     = (float)p[1] / 255.0f;
    const float drive = (float)p[0] / 2.55f + 1.0f;
    const float q     = (float)p[2] / 255.0f;
    const float nd    = -d;
    const float d2    = d + d;
    for (int i = 0; i < n * 2; i++) {
        float x = (buf[i] / gain) * drive;
        if (d < x) {
            float v = (x - d) * q;
            float y = (float)fmod((double)v, (double)d2) * q;
            x = (d <= y) ? (y - d) : (d - y);
        }
        if (x < nd) {
            float v = ((-x) - d) * q;
            float y = (float)fmod((double)v, (double)d2) * q;
            x = (d <= y) ? (y - d) : (d - y);
            x = -x;
        }
        buf[i] = x * gain;
    }
    return 1;
}
