#pragma once
#include "mvxMachine.h"
class mvxPlugShaper : public mvxMachine {          // id 0x0f: wave folder; p0 drive, p1 fold level, p2 fold amount
public:
    mvxPlugShaper(int ticks, char* data);
    void Tick() override;
    int  Render(float* buf, int n, float gain) override;
private:
    mvxTickData td;
    uint8_t p[3];
};
