#pragma once
#include "mvxMachine.h"
class mvxPlugDisto : public mvxMachine {           // id 2: p0 drive, p1 clip level
public:
    mvxPlugDisto(int ticks, char* data);
    void Tick() override;
    int  Render(float* buf, int n, float gain) override;
private:
    mvxTickData td;
    uint8_t p[2];
};
