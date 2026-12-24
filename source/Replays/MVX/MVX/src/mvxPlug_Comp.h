#pragma once
#include "mvxMachine.h"
class mvxPlugComp : public mvxMachine {            // id 6: 3 params {threshold, ratio divisor, makeup}
public:
    mvxPlugComp(int ticks, char* data);
    void Tick() override;
    int  Render(float* buf, int n, float gain) override;
private:
    mvxTickData td;
    uint8_t p[3];
};
