#pragma once
#include "mvxContext.h"
#include "mvxMachine.h"
#include "mvxPlug_GrainDLS_Track.h"
#include <vector>

class mvxPlugGrainDLS : public mvxMachine {        // id 0x17: granular player for a sample read from the system's gm.dls
public:
    mvxContext* ctx;
    mvxPlugGrainDLS(mvxContext* ctx_, int ticks, char** data, int tracks);   // advances *data past this machine's stream
    ~mvxPlugGrainDLS() override;
    bool ReadDLSSample();
    void CheckNewNotes();
    void Tick() override;
    int  Render(float* buf, int n, float gain) override;

    int      tracks;
    uint8_t  params[17];
    uint8_t  notes[10];
    uint8_t  toggle[10];
    std::vector<mvxPlugGrainDLS_Track*> voices;
    float    noteFreq[256];            // [255] is never filled (the original can index it)
    int16_t* pcm;
    uint32_t sampleCount;
    uint32_t loopMode;                 // header byte0 & 3
    uint8_t  dirFlag;                  // header byte0 & 4: forward-only grains
    int8_t   rootKey;                  // header byte1
    uint32_t fileOffset, loopStart, loopEnd;
    mvxTickData td;
};
