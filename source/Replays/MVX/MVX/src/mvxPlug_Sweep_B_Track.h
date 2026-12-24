#pragma once
#include "mvxContext.h"
#include "mvxTypes.h"
#include "mvxFilter.h"

struct SweepBParams {
    // parent bytes that were read as this[0xc..0x1c]
        uint8_t p[17];
};

class mvxPlugSweep_B_Track {
public:
    mvxContext* ctx;
    explicit mvxPlugSweep_B_Track(mvxContext* ctx_, const SweepBParams* par, const float* noteFreq);
    bool active() const;
    void Reset(uint8_t note);
    uint32_t release() const;
    void startRelease();
    int Render(float* out, int n, float gain);
private:
    const SweepBParams* par_;
    const float* noteFreq_;
    float inc1_ = 0, ph1_ = 0, inc2_ = 0, ph2_ = 0, envT_ = 0, envInc_ = 0;
    float bend_ = 0, vol1_ = 0, vol2_ = 0, cutBase_ = 0, res_ = 0, envAmt_ = 0, lastAmp_ = 0;
    uint32_t attackCnt_ = 0, release_ = 0, active_ = 0, decayCnt_ = 0, sustainCnt_ = 0;
    mvxFilter flt_;
};
