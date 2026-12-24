#include "mvxPlug_Reverb.h"
#include "mvxMachineList.h"

mvxPlugReverb::mvxPlugReverb(int ticks, char* data)
{
        td.Load(ticks, (const uint8_t*)data, mvxRowStride(MVX_REVERB, 1));
        for (int k = 0; k < 8; k++) { line[k] = new float[0x15888](); idx[k] = 0; }
}

mvxPlugReverb::~mvxPlugReverb()
{ for (int k = 0; k < 8; k++) delete[] line[k];
}

void mvxPlugReverb::Reset()
{ for (int k = 0; k < 8; k++) memset(line[k], 0, 0x56220);
}

void mvxPlugReverb::Tick()
{ if (const uint8_t* r = td.Next()) mvxApplyRow(p, r, 5);
}

int mvxPlugReverb::Render(float* buf, int n, float)
{
        static const int taps[8] = {0x45c, 0x473, 0x4a4, 0x4bb, 0x4fd, 0x514, 0x54c, 0x563};
        dry  = (float)p[0] / 255.0f;
        wet  = (float)p[1] / 255.0f;
        fb   = ((float)p[2] / 255.0f) * 0.25f + 0.73f;
        damp = (float)p[3] / 255.0f;
        const float one = 1.0f, e = MVX_DENORM;
        for (int i = 0; i < n; i++) {
            float accL = 0.0f, accR = 0.0f;
            scrubNaN(buf[i * 2]);
            scrubNaN(buf[i * 2 + 1]);
            for (int k = 0; k < 8; k++) {
                int ix = idx[k];
                float inL = buf[i * 2];
                float dmp = damp;
                float oL = line[k][ix];
                line[k][ix] = oL * fb + (inL + e);                 // real association: +1e-24 is applied to the input first
                line[k][ix] = line[k][ix] + e;
                ix = (ix + 1) % taps[k];
                idx[k] = ix;
                float inR = buf[i * 2 + 1];
                float dmp2 = damp;
                float oR = line[k][ix];
                accL = accL + (((one - dmp) * (inL + e) + oL * dmp) + e);
                line[k][ix] = oR * fb + (inR + e);
                line[k][ix] = line[k][ix] + e;
                idx[k] = (ix + 1) % taps[k];
                accR = accR + (((one - dmp2) * (inR + e) + oR * dmp2) + e);
            }
            float r = buf[i * 2 + 1];
            buf[i * 2]     = (accL + e) * wet + buf[i * 2] * dry;
            buf[i * 2 + 1] = (accR + e) * wet + r * dry;
        }
        return 1;
}

void mvxPlugReverb::scrubNaN(float& x)
{
        uint32_t b; memcpy(&b, &x, 4);
        if (b > 0xffbfffffu || (uint32_t)(b + 0x80400000u) < 0x400000u) x = 0.0f;
}

