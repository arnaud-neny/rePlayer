#pragma once
#include "mvxTypes.h"
#include "mvxPlug_Grain_Track.h"       // GRAIN (identical layout)

class mvxPlugGrainDLS;

typedef GRAIN_ENVELOPE GRAINDLS_ENVELOPE;

class mvxPlugGrainDLS_Track {          // one granular voice playing a sample from the DLS bank
public:
    explicit mvxPlugGrainDLS_Track(mvxPlugGrainDLS* parent);
    float GetEnvelope(const GRAINDLS_ENVELOPE* e, uint32_t t, bool* ok);
    int   Render(float* out, int n, float gain);
    void  Reset(uint8_t note);
    void  Tick();

    mvxPlugGrainDLS* parent;
    uint8_t  inactive;
    int      interval;
    int      center;
    float    posSpread, gainBase, gainSpread, panSpread, pitchSpread;
    GRAINDLS_ENVELOPE grainEnv, voiceEnv;
    GRAIN    grains[128];
    float    pitch;
    int      counter;
    uint32_t voiceEnvPos;
};
