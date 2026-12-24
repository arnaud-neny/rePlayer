#pragma once
#include "mvxTypes.h"

class mvxPlugGrain;

struct GRAIN_ENVELOPE {                // times in samples
    uint32_t attack;
    int32_t  decay;
    float    sustain;
    int32_t  hold;
    int32_t  release;
};
struct GRAIN {                         // 0x1c bytes in the original
    uint8_t  active;
    float    pos;
    int8_t   dir;
    float    pan;
    float    gain;
    float    step;
    uint32_t envPos;
};

class mvxPlugGrain_Track {             // one granular voice (128 grains); the machine owns two per track
public:
    explicit mvxPlugGrain_Track(mvxPlugGrain* parent);
    float GetEnvelope(const GRAIN_ENVELOPE* e, uint32_t t, bool* ok);
    int   Render(float* out, int n, float gain);
    void  Reset(uint8_t note);
    void  Tick();

    mvxPlugGrain* parent;
    uint8_t  inactive;                 // 1 == voice idle
    int      interval;                 // samples between grain spawns
    int      center;                   // grain start position (samples)
    float    posSpread, gainBase, gainSpread, panSpread;
    GRAIN_ENVELOPE grainEnv, voiceEnv;
    GRAIN    grains[128];
    float    pitch;
    int      counter;
    uint32_t voiceEnvPos;
};
