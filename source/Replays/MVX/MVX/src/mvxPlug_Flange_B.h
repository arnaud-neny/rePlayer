#pragma once
#include "mvxMachine.h"
class mvxPlugFlange_B : public mvxMachine {        // not created by the song loader: flanger with two alternating delay lines
public:
    mvxPlugFlange_B();
    mvxPlugFlange_B(int ticks, char* data);
    ~mvxPlugFlange_B() override;
    void Tick() override;
    int  Render(float* buf, int n, float gain) override;
private:
    mvxTickData td;
    uint8_t p[3];
    float *line0, *line1;
    int writeIdx;
    int counter;
};
