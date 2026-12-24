#pragma once
#include "mvxMachine.h"

class mvxPlugGlitch : public mvxMachine {
public:
    mvxPlugGlitch(int ticks, char* data);
    ~mvxPlugGlitch();
    void Tick() override;
    int Render(float* buf, int n, float gain) override;
private:
    struct Frame { float l, r; };
    mvxTickData td;
    uint32_t pending = 0xff;
    uint32_t counter = 0;
    Frame*   rec = nullptr;
    float A = 0, B = 0, C = 0;
    int D = 0;
    float holdL = 0, holdR = 0;
    uint8_t mode = 0;
    uint8_t p[8] = {0};
};
