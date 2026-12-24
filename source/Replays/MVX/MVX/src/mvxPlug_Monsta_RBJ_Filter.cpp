#include "mvxPlug_Monsta_RBJ_Filter.h"

void MonstaRBJFilter::Reset()
{ *this = MonstaRBJFilter();
}

float MonstaRBJFilter::Filter(float x)
{
        float xo1 = x1;  x1 = x;
        float xo2 = x2;  x2 = xo1;
        float yo2 = y2;  y2 = y1;
        float out = ((xo1 * b1 + x * b0 + xo2 * b2) - y1 * a1) - yo2 * a2;
        y1 = out;
        return out;
}

void MonstaRBJFilter::Recalc(int type, float freq, float q)
{
        double w = (double)((freq * 6.2831855f) / 44100.0f);
        float s = (float)sin(w);
        float c = (float)cos(w);
        float alpha = s / (q + q);
        float bb0, bb1, bb2, aa0, aa1, aa2;
        switch (type) {
        case 1:  bb1 = 1.0f - c; bb0 = bb1 * 0.5f; bb2 = bb0;
                 aa1 = c * -2.0f; aa0 = alpha + 1.0f; aa2 = 1.0f - alpha; break;
        case 2:  aa1 = c * -2.0f; aa0 = alpha + 1.0f; aa2 = 1.0f - alpha;
                 bb1 = -(c + 1.0f); bb0 = (c + 1.0f) * 0.5f; bb2 = bb0; break;
        case 3:  bb1 = 0.0f; bb0 = s * 0.5f; bb2 = (-s) * 0.5f;
                 aa1 = c * -2.0f; aa0 = alpha + 1.0f; aa2 = 1.0f - alpha; break;
        case 4:  bb1 = 0.0f; bb0 = alpha; bb2 = -alpha;
                 aa1 = c * -2.0f; aa0 = alpha + 1.0f; aa2 = 1.0f - alpha; break;
        case 5:  aa1 = c * -2.0f; aa0 = alpha + 1.0f; aa2 = 1.0f - alpha;
                 bb0 = 1.0f; bb1 = aa1; bb2 = 1.0f; break;
        case 6:  aa0 = alpha + 1.0f; aa2 = 1.0f - alpha; aa1 = c * -2.0f;
                 bb0 = aa2; bb1 = aa1; bb2 = aa0; break;
        default: aa1 = s; bb0 = s; bb1 = s; bb2 = s; aa2 = s; aa0 = s; break;   // degenerate (all coefficients s/s)
        }
        b0 = bb0 / aa0; b1 = bb1 / aa0; b2 = bb2 / aa0; a1 = aa1 / aa0; a2 = aa2 / aa0;
}

