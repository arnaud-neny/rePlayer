#pragma once
#include "mvxMachine.h"
class mvxPlugFlange : public mvxMachine {          // id 8: p0 rate, p1 depth, p2 mode (0..4)
public:
    mvxPlugFlange(int ticks, char* data);
    ~mvxPlugFlange() override;
    void Tick() override;
    int  Render(float* buf, int n, float gain) override;
private:
    mvxTickData td;
    uint8_t p[3];
    float* line;
    int writeIdx;
    uint32_t counter;
};
