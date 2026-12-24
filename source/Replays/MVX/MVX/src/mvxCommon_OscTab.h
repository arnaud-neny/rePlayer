#pragma once
#include "mvxTypes.h"
#include "mvxLibC.h"

class mvxOscTab {                      // six 2048-entry waveform tables; one set per instance (the noise table depends on the generator state)
public:
    mvxOscTab() : tabs{} {}
    ~mvxOscTab() { DeInit(); }
    void  Init(mvxRand& rnd);
    void  DeInit(void);
    float GetSample(float phase, int type) const;     // 0 sine, 1 square, 2 saw, 3 noise, 4 triangle
    mvxOscTab(const mvxOscTab&) = delete;
    mvxOscTab& operator=(const mvxOscTab&) = delete;
private:
    float* tabs[6];
};

class mvxRandTab {                     // 1M-entry table of random floats that machines read sequentially
public:
    mvxRandTab() : tab(nullptr), ptr(0) {}
    ~mvxRandTab() { DeInit(); }
    void  Init(mvxRand& rnd);
    void  DeInit(void);
    float GetRand(void);
    mvxRandTab(const mvxRandTab&) = delete;
    mvxRandTab& operator=(const mvxRandTab&) = delete;
private:
    float*   tab;
    uint32_t ptr;
};
