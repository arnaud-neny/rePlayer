#pragma once
#include "mvxContext.h"
#include "mvxTypes.h"
#include "mvxFilter.h"
#include "mvxPlug_BandSaw_Osc.h"

struct BandSawParams {
    uint8_t p[13];
};

class mvxPlugBandSaw_Track {
public:
    mvxContext* ctx;
    mvxPlugBandSaw_Track(mvxContext* ctx_, const BandSawParams* par, const float* noteFreq);
    bool active() const;
    void startRelease();
    void Reset(uint8_t note);
    int Render(float* out, int n, float gain);
private:
    const BandSawParams* par_;
    const float* noteFreq_;
    float inc1_ = 0, ph1_ = 0, inc2_ = 0, ph2_ = 0, envT_ = 0, envInc_ = 0;
    float bend_ = 0, cutBase_ = 0, res_ = 0, envAmt_ = 0, lastAmp_ = 0;
    uint32_t attackCnt_ = 0, release_ = 0, active_ = 0, decayCnt_ = 0, sustainCnt_ = 0;
    mvxFilter flt_;
    mvxPlugBandSaw_Osc osc1_, osc2_;
};
