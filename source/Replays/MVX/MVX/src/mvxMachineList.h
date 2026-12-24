#pragma once
#include "mvxTypes.h"
// {global bytes per tick, bytes per track per tick} for each machine id (the original's mvxMachineDataSize table)
extern const uint8_t mvxMachineDataSize[52];
enum MVX_MACHINE_ID {
    MVX_MASTER = 0x00, MVX_DRUM = 0x01, MVX_DISTO = 0x02, MVX_SWEEP = 0x03, MVX_FILTER = 0x04, MVX_DELAY = 0x05,
    MVX_COMP = 0x06, MVX_SWEEP_B = 0x07, MVX_FLANGE = 0x08, MVX_EQ = 0x09, MVX_SHAPER = 0x0f, MVX_REVERB = 0x10,
    MVX_BANDSAW = 0x11, MVX_SAMPLER = 0x12, MVX_GLITCH = 0x13, MVX_MONSTA = 0x14, MVX_GRAIN = 0x15,
    MVX_FREEVERB = 0x16, MVX_GRAINDLS = 0x17, MVX_CHORUS = 0x18, MVX_COMB = 0x19
};
static inline int mvxRowStride(int id, int tracks) { return mvxMachineDataSize[2*id] + mvxMachineDataSize[2*id+1] * tracks; }
