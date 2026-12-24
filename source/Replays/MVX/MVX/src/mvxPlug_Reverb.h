#pragma once
#include "mvxMachine.h"

class mvxPlugReverb : public mvxMachine {
public:
    mvxPlugReverb(int ticks, char* data);
    ~mvxPlugReverb();
    void Reset();
    void Tick() override;
    int Render(float* buf, int n, float) override;
private:
    static void scrubNaN(float& x);
    mvxTickData td;
    uint8_t p[5] = {0};
    float*  line[8];
    int     idx[8];
    float   dry = 0, wet = 0, fb = 0, damp = 0;
};
