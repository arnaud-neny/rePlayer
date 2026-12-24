#pragma once
#include "mvxContext.h"
#include "mvxMachine.h"
#include "mvxPlug_BandSaw_Track.h"
#include <vector>

class mvxPlugBandSaw : public mvxMachine {
public:
    mvxContext* ctx;
    mvxPlugBandSaw(mvxContext* ctx_, int ticks, char* data, int tracks);
    ~mvxPlugBandSaw() override;
    void Tick() override;
    int Render(float* buf, int n, float gain) override;
private:
    mvxTickData td;
    int tracks_;
    BandSawParams P = {};
    std::vector<uint8_t> notes_;
    std::vector<mvxPlugBandSaw_Track*> voices_;
    std::vector<int> flags_;
    float noteFreq_[0x100];
};
