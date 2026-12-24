#include "mvxPlug_Comb.h"
#include "mvxMachineList.h"

mvxPlugComb::mvxPlugComb(int ticks, char* data)
{
        line[0] = new float[0x15888](); line[1] = new float[0x15888]();
        td.Load(ticks, (const uint8_t*)data, mvxRowStride(MVX_COMB, 1));
}

mvxPlugComb::~mvxPlugComb()
{ delete[] line[0]; delete[] line[1];
}

void mvxPlugComb::Reset()
{ memset(line[0], 0, 0x56220); memset(line[1], 0, 0x56220); st[0] = st[1] = 0.0f;
}

void mvxPlugComb::Tick()
{ if (const uint8_t* r = td.Next()) mvxApplyRow(p, r, 3);
}

int mvxPlugComb::Render(float* buf, int n, float gain)
{
        damp = (float)p[2] / 255.0f;
        const int len = (int)p[0] * 8 + 1;
        fb = (float)p[1] / 255.0f;
        const float one = 1.0f, e = MVX_DENORM;
        for (int i = 0; i < n; i++) {
            for (int c = 0; c < 2; c++) {
                float in = buf[i * 2 + c];
                int ix = idx[c];
                float o = line[c][ix];
                float s = (one - damp) * o + damp * st[c];
                st[c] = s;
                line[c][ix] = s * fb + in / gain + e;
                idx[c] = (ix + 1) % len;
                buf[i * 2 + c] = o * gain;
            }
        }
        return 1;
}

