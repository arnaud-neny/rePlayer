#pragma once
#include "mvxTypes.h"

struct MonstaRBJFilter {
    float b0 = 0, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
    // coefficients (already divided by a0)
        float y1 = 0, y2 = 0, x1 = 0, x2 = 0;
    // state
    void Reset();
    float Filter(float x);
    void Recalc(int type, float freq, float q);
};
