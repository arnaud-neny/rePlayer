#pragma once
#include "mvxMachine.h"
#include "mvxFilter.h"
class mvxPlugFilter : public mvxMachine {          // id 4: p0 mode, p1 cutoff, p2 resonance; L/R share coefficients
public:
    mvxPlugFilter(int ticks, char* data);
    void Reset();
    void Recalc(float f, float r);
    void Tick() override;
    int  Render(float* buf, int n, float gain) override;
private:
    mvxTickData td;
    uint8_t p[3];
    mvxFilter fl, fr;
};
