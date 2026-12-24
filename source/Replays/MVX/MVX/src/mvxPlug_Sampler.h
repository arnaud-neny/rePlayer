#pragma once
#include "mvxContext.h"
#include "mvxMachine.h"
#include "mvxPlug_Sampler_Track.h"
#include <vector>

// One sample slot. The original used 0x24-byte entries with 32-bit pointers; the song stores 'wfx' as a packed
// 20-byte GSM610WAVEFORMAT which is handed to ACM unchanged.
struct SAMPLER_SAMPLE {
    int16_t* pcm;                      // decoded 16-bit mono PCM
    uint8_t* compressed;               // GSM 6.10 data (kept after decoding, as in the original)
    uint32_t pcmBytes;                 // sample count before decoding, decoded byte count afterwards
    uint32_t compressedSize;
    uint8_t  wfx[20];
};

class mvxPlugSampler : public mvxMachine {         // id 0x12
public:
    mvxContext* ctx;
    mvxPlugSampler(mvxContext* ctx_, int ticks, char* data, int tracks);
    ~mvxPlugSampler() override;
    void Uncompress(int slot);
    void CheckNewNotes();
    void Tick() override;
    int  Render(float* buf, int n, float gain) override;

    int  tracks;
    SAMPLER_PARAMS params[10];         // current row, one entry per track
    std::vector<mvxPlugSampler_Track*> voices;   // two per track
    int  flags[20];
    float noteFreq[255];
    SAMPLER_SAMPLE samples[11];        // 10 slots (+1: the original allows index 10)
    uint8_t numSamples;
    mvxTickData td;
    int tickIdx() const { return td.cur; }
};
