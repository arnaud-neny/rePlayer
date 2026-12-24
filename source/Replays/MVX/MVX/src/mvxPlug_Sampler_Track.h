#pragma once
#include "mvxTypes.h"

class mvxPlugSampler;

struct SAMPLER_PARAMS {                // one track's 5 bytes of a tick row
    uint8_t note, sample, volume, effect, effectParam;
};

class mvxPlugSampler_Track {           // one sample voice (the machine owns two per track)
public:
    explicit mvxPlugSampler_Track(mvxPlugSampler* parent);
    int  Render(float* out, int n, float gain);
    void Reset(const SAMPLER_PARAMS* p);

    mvxPlugSampler* parent;
    int      fade;                     // original +4: set to 200 by the parent, never read
    int      active;                   // original +8
    int      delay;                    // original +0xc: note-delay (Exx) countdown
    float    pos, inc, vol;
    uint8_t  sampleIdx, volByte, effect, effectParam;
};
