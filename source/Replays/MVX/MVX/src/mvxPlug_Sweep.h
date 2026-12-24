#pragma once
#include "mvxContext.h"
#include "mvxMachine.h"
#include "mvxFilter.h"

class mvxPlugSweep : public mvxMachine {
public:
    mvxContext* ctx;
    mvxPlugSweep(mvxContext* ctx_, int ticks, char* data);
    void Tick() override;
    int Render(float* buf, int n, float gain) override;
private:
    struct Voice {
            union { struct { uint8_t wave1, wave2, p2, p3, p4, filtMode, p6, p7, p8, p9, note, pad; }; uint8_t par[12]; };
            float  inc1;  double ph1;  float inc2;  double ph2;
            float  envT, envInc, vol1, vol2, cutBase, res, envAmt;
            uint32_t attack, fade, active;
            mvxFilter flt;
        };
    void renderSample(Voice& v, float* out, float gain);
    mvxTickData td;
    Voice cur, prev;
    uint32_t pending = 0;
    float noteFreq[0xff];
};
