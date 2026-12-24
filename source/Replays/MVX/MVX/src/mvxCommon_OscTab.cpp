#include "mvxCommon_OscTab.h"

//============================================================================ mvxRandTab
void mvxRandTab::Init(mvxRand& rnd)
{
    delete[] tab;
    ptr = 0;
    tab = new float[0x100000];
    for (int i = 0; i < 0x100000; i++)
        tab[i] = (float)rnd.mrand() / 32767.0f;
}
void mvxRandTab::DeInit(void)
{
    delete[] tab;
    tab = nullptr;
}
float mvxRandTab::GetRand(void)
{
    ptr = (ptr + 1u) & 0xfffffu;
    return tab[ptr];
}

//============================================================================ mvxOscTab
void mvxOscTab::Init(mvxRand& rnd)
{
    DeInit();
    for (int t = 0; t < 6; t++) {
        tabs[t] = new float[0x800];
        for (int i = 0; i < 0x800; i++) {
            float fi = (float)i;
            float ph = fi * 0.00048828125f;                 // i / 2048
            float v = 0.0f;
            switch (t) {
            case 0:   v = (float)sin((double)(ph * 3.14f + ph * 3.14f)); break;   // (sic) 3.14f, not pi
            case 1:   v = (fi >= 1024.0f) ? -1.0f : 1.0f; break;
            case 2:   v = ph - 0.5f; break;
            case 3:   v = (float)rnd.mrand() / 16383.5f - 1.0f; break;
            case 4: { float p = fi * 0.0009765625f;         // i / 1024
                      if (fi > 1024.0f) p = 2.0f - p;
                      v = p - 0.5f; break; }
            default:  v = 0.0f; break;
            }
            tabs[t][i] = v;
        }
    }
}
void mvxOscTab::DeInit(void)
{
    for (int t = 0; t < 6; t++) { delete[] tabs[t]; tabs[t] = nullptr; }
}
float mvxOscTab::GetSample(float phase, int type) const
{
    if (type != 1) {
        // The original interpolates on the x87 FPU (no intermediate float rounding), then the caller rounds to float.
        float x = phase * 2048.0f;
        uint32_t idx = (uint32_t)mvx_cvtt32(x);
        const float* tab = tabs[type];
        uint32_t a = idx & 0x7ff;
        double cur = tab[a], nxt = tab[(idx + 1) & 0x7ff];
        double frac = (double)x - (double)(int32_t)idx;
        float t = (float)(frac * (nxt - cur) + cur);          // fstp dword: rounded to float here...
        return (float)((double)t + (double)MVX_DENORM);       // ...then + 1e-24 on the FPU stack
    }
    float fr = (float)fmod((double)phase, 1.0);               // square: fmod(phase, 1.0) >= 0.5 ? -1 : 1
    return (0.5f <= fr) ? -1.0f : 1.0f;
}
