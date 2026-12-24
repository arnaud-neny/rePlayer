#pragma once
#include "mvxContext.h"
#include "mvxMachine.h"

class mvxPlugDrum : public mvxMachine {
public:
    mvxContext* ctx;
    mvxPlugDrum(mvxContext* ctx_, int ticks, char* data);
    void Tick() override;
    int Render(float* buf, int n, float gain) override;
private:
    mvxTickData td;
    uint8_t p[17] = {0};
    // kick
        float kAmp = 0, kPhase = 0, kPitchT = 0, kPitchInc = 0, kAmpT = 0, kAmpInc = 0;
    // snare
        float sAmp = 0, sPhase = 0, sPitchT = 0, sPitchInc = 0, sAmpT = 0, sAmpInc = 0, sMix = 0;
    // hat
        float hAmp = 0, hAmpT = 0, hAmpInc = 0;
};
