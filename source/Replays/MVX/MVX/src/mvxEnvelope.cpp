#include "mvxEnvelope.h"

void mvxEnvelope::Init(void)
{
    DeInit();
    sqrtT = new uint16_t[0x800];
    sqrT  = new uint16_t[0x800];
    for (int i = 0; i < 0x800; i++) {
        float f = (float)i * 0.00048828125f;
        double d = (double)f;
        d = (d < 0.0) ? std::nan("") : sqrt(d);
        d = (double)(float)d;
        d = (d < 0.0) ? std::nan("") : sqrt(d);
        sqrtT[i] = (uint16_t)mvx_cvtt32((double)((1.0f - (float)d) * 65535.0f));
        sqrT[i]  = (uint16_t)mvx_cvtt32((double)((1.0f - f * f * f) * 65535.0f));
    }
}
void mvxEnvelope::DeInit(void)
{
    delete[] sqrtT; delete[] sqrT;
    sqrtT = sqrT = nullptr;
}
float mvxEnvelope::GetEnvPoint(float t, uint16_t blend) const
{
    uint32_t idx = (uint32_t)mvx_ftol3((double)(t * 2048.0f));
    if (idx < 0x800) {
        uint32_t a = ((uint32_t)sqrT[idx]  * (0xffffu - (uint32_t)blend)) >> 16;
        uint32_t b = ((uint32_t)sqrtT[idx] * (uint32_t)blend) >> 16;
        return (float)(int32_t)(a + b) / 65535.0f;
    }
    return 0.0f;
}
