#pragma once
#include "mvxTypes.h"
class mvxFilter {                      // 2-pole state-variable filter (7 floats, 0x1c bytes in the original)
public:
    mvxFilter();
    void  Reset(void);
    void  Recalc(float freq, float res);
    float Filter(float in, int mode);
    float v[7];                        // 0:f 1:q 2..5: state/outputs  6: constant 1.0
};
