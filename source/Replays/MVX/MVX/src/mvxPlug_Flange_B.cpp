#include "mvxPlug_Flange_B.h"

mvxPlugFlange_B::mvxPlugFlange_B() : writeIdx(0), counter(0)
{
    memset(p, 0, sizeof(p));
    line0 = new float[0x15888]();
    line1 = new float[0x15888]();
}
mvxPlugFlange_B::mvxPlugFlange_B(int ticks, char* data) : mvxPlugFlange_B()
{
    td.Load(ticks, (const uint8_t*)data, 3);
}
mvxPlugFlange_B::~mvxPlugFlange_B() { delete[] line0; delete[] line1; }

void mvxPlugFlange_B::Tick() { if (const uint8_t* r = td.Next()) mvxApplyRow(p, r, 3); }

int mvxPlugFlange_B::Render(float* buf, int n, float gain)
{
    const float rate = (((float)p[0] / 25.5f + (float)p[0] / 25.5f) * 3.14159f) / 44100.0f;
    for (uint32_t i = 0; (int)i < n; i++) {
        float* line = ((i & 1) == 0) ? line0 : line1;        // frame parity picks the delay line
        double s = sin((double)((float)counter * rate));
        float dl   = ((float)s + 1.01f) * (float)p[1];
        float rd   = (float)writeIdx - dl;
        float frac = dl - (float)mvx_cvtt32(dl);
        float w0   = 1.0f - frac;
        float a    = line[mvx_cvtt32(rd + 88200.0f) % 0x15888];
        float b    = line[mvx_cvtt32((rd - 1.0f) + 88200.0f) % 0x15888];
        line[writeIdx] = buf[0];
        float f = w0 * a + frac * b + MVX_DENORM;
        if ((i & 1) != 0) { counter++; writeIdx = (writeIdx + 1) % 0x15888; }
        bool advance = true;
        switch (p[2]) {
        case 0: buf[0] = f; buf[1] = f; break;
        case 1: buf[0] = f + buf[0]; buf[1] = f + buf[1]; break;
        case 2: buf[0] = buf[0] - f; buf[1] = buf[1] - f; break;
        case 3: buf[0] = f - buf[0]; buf[1] = f - buf[1]; break;
        case 4: { float l = (buf[0] / gain) * (f / gain) * gain;
                  float r = (buf[1] / gain) * (f / gain) * gain;
                  buf[0] = l; buf[1] = r; break; }
        default: advance = false; break;
        }
        if (advance) buf += 2;
    }
    return 1;
}
