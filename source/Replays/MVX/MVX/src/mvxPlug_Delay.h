#pragma once
#include "mvxMachine.h"
class mvxPlugDelay : public mvxMachine {           // id 5: p0/p1 dry L/R, p2/p3 wet L/R, p4/p5 time L/R (x340), p8/p9 feedback L/R
public:
    mvxPlugDelay(int ticks, char* data);
    ~mvxPlugDelay() override;
    void Reset();
    void Tick() override;
    int  Render(float* buf, int n, float gain) override;
private:
    mvxTickData td;
    uint8_t p[10];
    float *lineL, *lineR;
    int idxL, idxR;
};
