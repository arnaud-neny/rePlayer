#include "mvxPlug_Flange.h"
#include "mvxMachineList.h"

mvxPlugFlange::mvxPlugFlange(int ticks, char* data) : writeIdx(0), counter(0)
{
    memset(p, 0, sizeof(p));
    line = new float[0x15888]();
    td.Load(ticks, (const uint8_t*)data, mvxRowStride(MVX_FLANGE, 1));
}
mvxPlugFlange::~mvxPlugFlange() { delete[] line; }
void mvxPlugFlange::Tick() { if (const uint8_t* r = td.Next()) mvxApplyRow(p, r, 3); }
int mvxPlugFlange::Render(float* buf, int n, float gain)
{
    const float rate = (((float)p[0] / 25.5f + (float)p[0] / 25.5f) * 3.14159f) / 44100.0f;
    for (int i = 0; i < n; i++) {
        double s = sin((double)((float)(int32_t)counter * rate));
        float dl   = ((float)s + 1.1f) * (float)p[1];                   // delay in samples
        float rd   = (float)writeIdx - dl;
        float frac = dl - (float)mvx_cvtt32(dl);
        float w0   = 1.0f - frac;
        float a    = line[mvx_cvtt32(rd + 88200.0f) % 0x15888];
        float b    = line[mvx_cvtt32((rd - 1.0f) + 88200.0f) % 0x15888];
        line[writeIdx] = buf[0];
        writeIdx = (writeIdx + 1) % 0x15888;
        float f = w0 * a + frac * b + MVX_DENORM;
        bool advance = true;
        switch (p[2]) {
        case 0: buf[0] = f; buf[1] = f; break;
        case 1: buf[0] = f + buf[0]; buf[1] = f + buf[1]; break;
        case 2: buf[0] = buf[0] - f; buf[1] = buf[1] - f; break;
        case 3: buf[0] = f - buf[0]; buf[1] = f - buf[1]; break;
        case 4: { float l = (buf[0] / gain) * (f / gain) * gain;
                  float r = (buf[1] / gain) * (f / gain) * gain;
                  buf[0] = l; buf[1] = r; break; }
        default: advance = false; break;   // (sic) original does not advance the output pointer for invalid modes
        }
        if (advance) buf += 2;
        counter++;
    }
    return 1;
}
