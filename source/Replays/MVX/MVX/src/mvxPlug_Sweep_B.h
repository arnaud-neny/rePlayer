#pragma once
#include "mvxContext.h"
#include "mvxMachine.h"
#include "mvxPlug_Sweep_B_Track.h"
#include <vector>

class mvxPlugSweep_B : public mvxMachine {
public:
    mvxContext* ctx;
    mvxPlugSweep_B(mvxContext* ctx_, int ticks, char* data, int tracks);
    ~mvxPlugSweep_B() override;
    void Tick() override;
    int Render(float* buf, int n, float gain) override;
private:
    void CheckNewNotes();
    mvxTickData td;
    int tracks_;
    SweepBParams P = {};
    std::vector<uint8_t> notes_;
    std::vector<mvxPlugSweep_B_Track*> voices_;
    std::vector<int> flags_;
    float noteFreq_[0x100];
};
