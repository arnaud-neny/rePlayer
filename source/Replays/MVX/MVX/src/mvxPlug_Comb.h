#pragma once
#include "mvxMachine.h"

class mvxPlugComb : public mvxMachine {
public:
    mvxPlugComb(int ticks, char* data);
    ~mvxPlugComb();
    void Reset();
    void Tick() override;
    int Render(float* buf, int n, float gain) override;
private:
    mvxTickData td;
    uint8_t p[3] = {0};
    float* line[2];
    float  st[2] = {0, 0};
    int    idx[2] = {0, 0};
    float  fb = 0, damp = 0;
};
