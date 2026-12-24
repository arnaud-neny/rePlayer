#pragma once
#include "mvxContext.h"
#include "mvxTypes.h"
#include "mvxPlug_Monsta_RBJ_Filter.h"

struct MonstaEnvelope {
    int   A = 0, D = 0, S = 0, R = 0;
    float level = 0, last = 0;
    int   pos = 0x7fffffff;
    bool  releasing = true;
    float Get();
    void Start();
    void StartRelease();
    void RestartSustain();
    bool Ended() const;
};

class mvxPlugMonsta_Track {
public:
    mvxContext* ctx;
    enum { MAXUNI = 32 };
    mvxPlugMonsta_Track(mvxContext* ctx_, const uint8_t* par, const float* noteFreq);
    bool idle() const;
    void Tick();
    void Reset(uint8_t note);
    int Render(float* out, int n, float gain);
private:
    float freq(int t) const;
    void memset_filters();
    float osc(int type, double p);
    float filter(float x, float f, float q, MonstaRBJFilter& st) const;
    const uint8_t* p_;
    const float* noteFreq_;
    MonstaEnvelope amp_, flt_;
    double lfoPhase_ = 0.0, lfoSpeed_ = 0.0;
    float width_ = 0.0f;
    int uni_ = 0, wave1_ = 0, wave2_ = 0, wave3_ = 0, ftype_ = 0, tr1_ = 0, tr2_ = 0, tr3_ = 0;
    float vol1_ = 0, vol2_ = 0, vol3_ = 0, cutBase_ = 0, envAmt_ = 0, q_ = 0, lfoAmt_ = 0;
    double detune_ = 0.0;
    float inc1_ = 0, inc2_ = 0, inc3_ = 0;
    double d1_ = 0, d2_ = 0, d3_ = 0;
    int glide_ = 0, glideCnt_ = 0;
    bool idle_ = true;
    double ph1_[MAXUNI], ph2_[MAXUNI], ph3_[MAXUNI];
    MonstaRBJFilter rbjA_, rbjB_;
};
