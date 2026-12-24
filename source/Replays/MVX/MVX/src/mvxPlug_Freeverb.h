#pragma once
#include "mvxMachine.h"

class mvxPlugFreeverb : public mvxMachine {
public:
    mvxPlugFreeverb(int ticks, char* data);
    ~mvxPlugFreeverb();
    void Reset();
    void Tick() override;
    int Render(float* buf, int n, float gain) override;
private:
    mvxTickData td;
    uint8_t p[5] = {0};
    float* line[24];
    float  state[16];
    int    idx[12];
};
