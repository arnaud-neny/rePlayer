#pragma once
#include "mvxContext.h"
#include "mvxMachine.h"
#include "mvxFilter.h"
class mvxPlugFormant : public mvxMachine {         // not created by the song loader: two-formant vowel voice (unfinished in the original)
public:
    mvxContext* ctx;
    mvxPlugFormant(mvxContext* ctx_);
    mvxPlugFormant(mvxContext* ctx_, int ticks, char* data);
    void Tick() override;
    int  Render(float* buf, int n, float gain) override;
private:
    mvxTickData td;
    uint8_t p[7];                  // wave1, wave2, vol1, vol2, detune, note, vowel
    float   inc1, inc2;
    double  ph1, ph2;
    float   envT, envInc;
    float   noteFreq[255];
    uint32_t pending;
    mvxFilter f1, f2;
};
