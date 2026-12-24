#pragma once
#include "mvxTypes.h"

class mvxPlugBandSaw_Osc {
public:
    mvxPlugBandSaw_Osc();
    float GetSample(double freq);
private:
    float phase_ = 0.0f, base_ = 0.5f, lastFreq_ = 0.0f, invF_ = 0.0f, N_ = 0.0f, a_ = 0.0f, aN_ = 0.0f;
    float y1_ = 0.0f, z_ = 0.0f, c_ = 0.0f, k_ = 0.5f;
};
