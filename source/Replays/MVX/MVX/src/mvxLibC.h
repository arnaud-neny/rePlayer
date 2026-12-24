#pragma once
#include <cstdint>
// MSVC-compatible rand() (the original's "mrand"). The generator state used to be a process-wide static; it now belongs to
// whoever owns the object (one per mvxInstance) so songs can be loaded and played in parallel.
class mvxRand {
public:
    mvxRand() : holdrand(1) {}
    void Seed(uint32_t seed = 1) { holdrand = seed; }     // the original's static initial value is 1
    int  mrand();
private:
    uint32_t holdrand;
};
