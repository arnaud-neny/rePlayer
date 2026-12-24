#pragma once
#include "mvxMachine.h"
#include <vector>

class mvxPlugChorus : public mvxMachine {
public:
    enum { MINV = 6 };                 // the original's fixed number of voices; more are allocated on demand
    mvxPlugChorus(int ticks, char* data);
    ~mvxPlugChorus();
    void Tick() override;
    int Render(float* buf, int n, float) override;
private:
    struct Line { float* buf; int idx; double phase; };
    mvxTickData td;
    uint8_t p[8] = {0};
    std::vector<Line> ln;              // 2 lines (L/R) per voice
    void EnsureLines(int voices);
};
