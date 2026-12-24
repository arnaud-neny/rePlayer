/*********************************************************************

                          #   # #   # #   #
                          ## ## #   #  # #
                          # # # #   #   #
                          #   #  # #   # #
                          #   #   #   #   #

                  REALTIME BUZZ-BASED SYNTHESIZER

        Written by Gargaj/Conspiracy ^ Umlaut Design ^ CoolPHat

  x64 port. All state lives in an mvxInstance (no globals), so any number of songs can be loaded and played
  in parallel (one instance per song; an instance itself must not be used from two threads at once).
  The DirectSound / thread / raw-player / offline-render entry points are not part of this build.

**********************************************************************/
#pragma once
#include <stdint.h>

#define MVX_SAMPLERATE 44100
#define MVX_SAMPLESIZE (sizeof(short)*2)
#define MVX_BUFFERSIZE (MVX_SAMPLERATE * 2)

// __fastcall only means something on 32-bit x86; x64 has a single calling convention.
#if defined(_M_IX86) || defined(__i386__)
#  define MVXCALL __fastcall
#else
#  define MVXCALL
#endif

struct mvxInstanceInternal;

// One loaded song plus everything needed to play it. The fields are the former global variables
// (mvxSystem_NumMachines, mvxSystem_BPM, ...): read them freely, do not write them. They are valid after a
// successful mvxSystem_LoadMusic and point into library-owned memory (the song data you pass in is copied).
struct mvxInstance {
    int      NumMachines;
    uint8_t* MachineIDs;
    uint8_t* MachineOrder;
    int      NumConnections;

    uint8_t* MasterSeq;
    uint8_t* TPBSeq;
    uint8_t* BPMSeq;
    int      BPM;
    int      TPB;
    uint8_t  MasterVolume;
    int      MasterTick;
    int      NumMasterTicks;

    int*     ClipStart;
    int*     ClipEnd;

    int      SongLength;          // in ticks
    int      SongBytes;           // bytes of the loaded data the song occupies (anything after it is ignored)
    int      SamplesPerTick;

    mvxInstanceInternal* priv;    // everything else
};

//////////////////////////////////////////////////////////////////////////

mvxInstance* MVXCALL mvxInstance_Create();
void         MVXCALL mvxInstance_Destroy(mvxInstance* inst);          // also releases a song / mixer that is still loaded

// SYSTEM
// Loads a song. The data is validated against its size first: nothing outside [musicdata, musicdata+musicsize) is ever read.
// Returns 1 on success, 0 if the data is not a loadable song (the instance is then left empty). Older .mvm container
// variants are recognised automatically; songs whose trailing zero bytes were stripped are handled (see README).
int  MVXCALL mvxSystem_LoadMusic(mvxInstance* inst, char* musicdata, int musicsize);
void MVXCALL mvxSystem_FreeMusic(mvxInstance* inst);
void MVXCALL mvxSystem_ClipBuffer(mvxInstance* inst, float* source, short* dest, int nums);
// Advance every machine (and the master sequence) by one tick: what the original playback thread did each time the
// sample counter reached the next tick boundary.
void MVXCALL mvxSystem_Tick(mvxInstance* inst);

// MIXING ROUTINES (call Init after a successful LoadMusic)
void MVXCALL mvxMixer_Init(mvxInstance* inst);
void MVXCALL mvxMixer_Render(mvxInstance* inst, float* out, int numsamples);   // out: numsamples*2 interleaved stereo floats
void MVXCALL mvxMixer_DeInit(mvxInstance* inst);
