#include "mvxPlug_Delay.h"
#include "mvxMachineList.h"

mvxPlugDelay::mvxPlugDelay(int ticks, char* data) : idxL(0), idxR(0)
{
    memset(p, 0, sizeof(p));
    td.Load(ticks, (const uint8_t*)data, mvxRowStride(MVX_DELAY, 1));
    lineL = new float[0x15888]();
    lineR = new float[0x15888]();
}
mvxPlugDelay::~mvxPlugDelay() { delete[] lineL; delete[] lineR; }
void mvxPlugDelay::Reset() { memset(lineL, 0, 0x56220); memset(lineR, 0, 0x56220); }
void mvxPlugDelay::Tick() { if (const uint8_t* r = td.Next()) mvxApplyRow(p, r, 10); }
int mvxPlugDelay::Render(float* buf, int n, float)
{
    const float k255 = 255.0f;
    for (int i = 0; i < n; i++) {
        {   // left
            float in = buf[i * 2];
            float old = lineL[idxL];
            lineL[idxL] = ((float)p[8] / k255) * lineL[idxL] + in;
            lineL[idxL] = lineL[idxL] + MVX_DENORM;
            buf[i * 2] = ((float)p[0] / k255) * in + ((float)p[2] / k255) * old + MVX_DENORM;
            int mod = (int)p[4] * 0x154;
            idxL = (idxL + 1) % mod;
        }
        {   // right
            float in = buf[i * 2 + 1];
            float old = lineR[idxR];
            lineR[idxR] = ((float)p[9] / k255) * lineR[idxR] + in;
            lineR[idxR] = lineR[idxR] + MVX_DENORM;
            buf[i * 2 + 1] = ((float)p[1] / k255) * in + ((float)p[3] / k255) * old + MVX_DENORM;
            int mod = (int)p[5] * 0x154;
            idxR = (idxR + 1) % mod;
        }
    }
    return 1;
}
