#include "mvxPlug_Filter.h"
#include "mvxMachineList.h"

mvxPlugFilter::mvxPlugFilter(int ticks, char* data) { memset(p, 0, sizeof(p)); td.Load(ticks, (const uint8_t*)data, mvxRowStride(MVX_FILTER, 1)); }
void mvxPlugFilter::Reset() { fl.Reset(); fr.Reset(); }
void mvxPlugFilter::Recalc(float f, float r) { fl.Recalc(f, r); fr.v[1] = fl.v[1]; fr.v[0] = fl.v[0]; }
void mvxPlugFilter::Tick()
{
    const uint8_t* r = td.Next();
    if (!r) return;
    mvxApplyRow(p, r, 3);
    if (r[2] == 0xff && r[1] == 0xff) return;           // neither cutoff nor resonance touched
    Recalc((float)p[1] * 172.94118f, (float)p[2] / 255.0f);
}
int mvxPlugFilter::Render(float* buf, int n, float)
{
    for (int i = 0; i < n; i++) {
        buf[0] = fl.Filter(buf[0], p[0]);
        buf[1] = fr.Filter(buf[1], p[0]);
        buf += 2;
    }
    return 1;
}
