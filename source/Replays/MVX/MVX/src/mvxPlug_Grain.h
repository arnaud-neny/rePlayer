#pragma once
#include "mvxContext.h"
#include "mvxMachine.h"
#include "mvxPlug_Grain_Track.h"
#include <vector>

class mvxPlugGrain : public mvxMachine {           // id 0x15: granular sampler (one sample per machine)
public:
    mvxContext* ctx;
    mvxPlugGrain(mvxContext* ctx_, int ticks, char* data, int tracks);
    ~mvxPlugGrain() override;
    void Uncompress();
    void CheckNewNotes();
    void Tick() override;
    int  Render(float* buf, int n, float gain) override;

    int      tracks;
    uint8_t  params[16];               // the 16 global parameter bytes (original +0xc..+0x1b)
    uint8_t  notes[10];                // pending note per track
    uint8_t  toggle[10];               // which of the track's two voices is current
    std::vector<mvxPlugGrain_Track*> voices;
    float    noteFreq[255];
    int16_t* pcm;                      // decoded sample
    uint32_t sampleCount;
    uint8_t  compressed;               // 0: PCM stored raw in the song, else GSM 6.10
    uint32_t compressedSize;
    uint8_t* compressedData;
    uint8_t  wfx[20];                  // sample format as stored in the song (packed)
    uint32_t loopMode;                 // 0 one-shot, 1 loop, 2 ping-pong
    mvxTickData td;
};
