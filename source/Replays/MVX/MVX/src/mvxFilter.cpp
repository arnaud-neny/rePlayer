#include "mvxFilter.h"
static const float cons = 3.5618967e-05f;   // pi/88200, float bits 0x38156593

mvxFilter::mvxFilter() { for (int i = 0; i < 7; i++) v[i] = 0.0f; v[6] = 1.0f; }
void mvxFilter::Reset(void) { v[2] = 0.0f; v[3] = 0.0f; v[4] = 0.0f; }
void mvxFilter::Recalc(float freq, float res)
{
    v[0] = (float)sin((double)(freq * cons)) + MVX_DENORM;
    v[1] = (1.0f - res) + MVX_DENORM;
}
float mvxFilter::Filter(float in, int mode)
{
    if (mode == 0) return in;
    float s3 = v[4];
    float x  = in + MVX_DENORM;
    float s1 = v[0] * s3 + v[2] + MVX_DENORM;
    v[2] = s1;
    float s2 = ((x * v[1] - s1) - v[1] * s3) + MVX_DENORM;
    v[3] = s2;
    v[5] = s2 + s1 + MVX_DENORM;
    v[4] = s2 * v[0] + s3 + MVX_DENORM;
    return v[mode + 1];
}
