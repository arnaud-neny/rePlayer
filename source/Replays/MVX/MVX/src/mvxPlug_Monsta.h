#pragma once
#include "mvxContext.h"
#include "mvxMachine.h"
#include "mvxPlug_Monsta_Track.h"
#include <vector>

class mvxPlugMonsta : public mvxMachine {
public:
    mvxContext* ctx;
    mvxPlugMonsta(mvxContext* ctx_, int ticks, char* data, int tracks);
    ~mvxPlugMonsta() override;
    void Tick() override;
    int Render(float* buf, int n, float gain) override;
private:
    void CheckNewNotes();
    mvxTickData td;
    int tracks_;
    uint8_t P_[0x1d] = {0};
    std::vector<uint8_t> notes_, toggle_;
    std::vector<mvxPlugMonsta_Track*> voices_;
    float noteFreq_[0x100];
};
