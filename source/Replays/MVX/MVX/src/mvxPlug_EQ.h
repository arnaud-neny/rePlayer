#pragma once
#include "mvxMachine.h"
#include "mvxFilter.h"
class mvxPlugEQ : public mvxMachine {              // id 9: 3 bands; p0..p2 gains, p3/p4, p5/p6, p7/p8 freq/res
public:
    mvxPlugEQ(int ticks, char* data);
    void Tick() override;
    int  Render(float* buf, int n, float gain) override;
private:
    mvxTickData td;
    uint8_t p[9];
    mvxFilter f0, f1, f2;
};
