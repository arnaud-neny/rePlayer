#include "mvxInstance.h"
#include "mvxSongFormat.h"
#include "mvxMachineList.h"
#include "mvxPlug_Drum.h"
#include "mvxPlug_Disto.h"
#include "mvxPlug_Sweep.h"
#include "mvxPlug_Filter.h"
#include "mvxPlug_Delay.h"
#include "mvxPlug_Comp.h"
#include "mvxPlug_Sweep_B.h"
#include "mvxPlug_Flange.h"
#include "mvxPlug_EQ.h"
#include "mvxPlug_Shaper.h"
#include "mvxPlug_Reverb.h"
#include "mvxPlug_BandSaw.h"
#include "mvxPlug_Sampler.h"
#include "mvxPlug_Glitch.h"
#include "mvxPlug_Monsta.h"
#include "mvxPlug_Grain.h"
#include "mvxPlug_Freeverb.h"
#include "mvxPlug_GrainDLS.h"
#include "mvxPlug_Chorus.h"
#include "mvxPlug_Comb.h"
#include "mvxPlug_Bypass.h"

mvxInstance* MVXCALL mvxInstance_Create()
{
    mvxInstance* inst = new mvxInstance();
    memset(inst, 0, sizeof(*inst));
    inst->MasterVolume = 0xfe;                         // static initial value in the original
    inst->priv = new mvxInstanceInternal();
    return inst;
}

void MVXCALL mvxInstance_Destroy(mvxInstance* inst)
{
    if (!inst) return;
    mvxMixer_DeInit(inst);
    mvxSystem_FreeMusic(inst);
    delete inst->priv;
    delete inst;
}

void MVXCALL mvxSystem_ClipBuffer(mvxInstance* inst, float* source, short* dest, int nums)
{
    for (int i = 0; i < nums; i++) {
        int v = mvx_cvtt32((double)(((float)inst->MasterVolume * source[i]) * 127.0f));
        if (v >= 0x8000) v = 0x7fff;
        else if (v < -0x8000) v = -0x8000;
        dest[i] = (short)v;
    }
}

static uint16_t rd16(const uint8_t* p) { return (uint16_t)(p[0] | (p[1] << 8)); }

int MVXCALL mvxSystem_LoadMusic(mvxInstance* inst, char* musicdata, int musicsize)
{
    if (!inst || !musicdata || musicsize <= 0) return 0;
    mvxInstanceInternal* d = inst->priv;
    mvxMixer_DeInit(inst);
    mvxSystem_FreeMusic(inst);

    // 1. Validate against the real size and obtain a canonical, in-bounds copy. Nothing is touched if this fails.
    std::vector<char> song;
    size_t consumed = 0;
    if (!mvxSongFormat_Normalize((const uint8_t*)musicdata, (size_t)musicsize, song, &consumed)) return 0;
    d->song.swap(song);
    inst->SongBytes = (int)consumed;
    const char* const begin = d->song.data();
    const char* const end   = begin + d->song.size() - 16;        // 16 bytes of zero slack follow the song

    d->ctx.InitTables();
    char* p = d->song.data();
    inst->BPM = (uint8_t)p[4];
    inst->TPB = (uint8_t)p[5];
    inst->SamplesPerTick = (int)(0x285ff0u / (uint32_t)(inst->TPB * inst->BPM));
    int32_t songlen; memcpy(&songlen, p + 6, 4);
    inst->SongLength = songlen;
    inst->NumMachines = (uint8_t)p[10];
    p += 11;

    const int n = inst->NumMachines;
    d->machines.assign((size_t)n, nullptr);
    inst->MachineIDs   = (uint8_t*)p;
    inst->MachineOrder = (uint8_t*)(p + n);
    p += 2 * n;
    d->clipStart.assign((size_t)n, 0);
    d->clipEnd.assign((size_t)n, 0);
    inst->ClipStart = d->clipStart.data();
    inst->ClipEnd   = d->clipEnd.data();
    inst->NumConnections = (uint8_t)p[0];
    d->connections = (MVX_CONNECTION*)(p + 1);
    p += 1 + 3 * inst->NumConnections;
    inst->MasterTick = 0;
    inst->MasterVolume = 0xfe;

    bool ok = true;
    for (int i = 0; i < n && ok; i++) {
        const uint8_t id = inst->MachineIDs[i];
        if (id == MVX_MASTER) {                                  // master: volume / TPB / BPM sequences
            inst->NumMasterTicks = rd16((uint8_t*)p);
            inst->MasterSeq = (uint8_t*)(p + 2);
            inst->TPBSeq    = inst->MasterSeq + inst->NumMasterTicks;
            inst->BPMSeq    = inst->TPBSeq + inst->NumMasterTicks;
            p = (char*)(inst->BPMSeq + inst->NumMasterTicks);
            continue;
        }
        inst->ClipStart[i] = rd16((uint8_t*)p);
        inst->ClipEnd[i]   = rd16((uint8_t*)p + 2);
        const int ticks  = rd16((uint8_t*)p + 4);
        const int tracks = (uint8_t)p[6];
        p += 7;

        // bytes per tick row: machines without a track count use the track-less (global+per-track) sum
        const int rowNoTracks = mvxRowStride(id, 1);
        const int rowTracks   = mvxRowStride(id, tracks);
        mvxContext* cx = &d->ctx;
        mvxMachine* m = nullptr;
        // A machine without any tick data (not a sample machine, whose samples precede the rows) cannot have settings: make it transparent.
        if (ticks == 0 && id != MVX_SAMPLER && id != MVX_GRAIN && id != MVX_GRAINDLS) { d->machines[(size_t)i] = new mvxPlugBypass(); continue; }
        switch (id) {
        case MVX_DRUM:     m = new mvxPlugDrum(cx, ticks, p);            p += (size_t)rowNoTracks * ticks; break;
        case MVX_DISTO:    m = new mvxPlugDisto(ticks, p);               p += (size_t)rowNoTracks * ticks; break;
        case MVX_SWEEP:    m = new mvxPlugSweep(cx, ticks, p);           p += (size_t)rowNoTracks * ticks; break;
        case MVX_FILTER:   m = new mvxPlugFilter(ticks, p);              p += (size_t)rowNoTracks * ticks; break;
        case MVX_DELAY:    m = new mvxPlugDelay(ticks, p);               p += (size_t)rowNoTracks * ticks; break;
        case MVX_COMP:     m = new mvxPlugComp(ticks, p);                p += (size_t)rowTracks * ticks;   break;
        case MVX_SWEEP_B:  m = new mvxPlugSweep_B(cx, ticks, p, tracks); p += (size_t)rowTracks * ticks;   break;
        case MVX_FLANGE:   m = new mvxPlugFlange(ticks, p);              p += (size_t)rowNoTracks * ticks; break;
        case MVX_EQ:       m = new mvxPlugEQ(ticks, p);                  p += (size_t)rowNoTracks * ticks; break;
        case MVX_SHAPER:   m = new mvxPlugShaper(ticks, p);              p += (size_t)rowTracks * ticks;   break;
        case MVX_REVERB:   m = new mvxPlugReverb(ticks, p);              p += (size_t)rowTracks * ticks;   break;
        case MVX_BANDSAW:  m = new mvxPlugBandSaw(cx, ticks, p, tracks); p += (size_t)rowTracks * ticks;   break;
        case MVX_GLITCH:   m = new mvxPlugGlitch(ticks, p);              p += (size_t)rowTracks * ticks;   break;
        case MVX_MONSTA:   m = new mvxPlugMonsta(cx, ticks, p, tracks);  p += (size_t)rowTracks * ticks;   break;
        case MVX_FREEVERB: m = new mvxPlugFreeverb(ticks, p);            p += (size_t)rowTracks * ticks;   break;
        case MVX_CHORUS:   m = new mvxPlugChorus(ticks, p);              p += (size_t)rowTracks * ticks;   break;
        case MVX_COMB:     m = new mvxPlugComb(ticks, p);                p += (size_t)rowTracks * ticks;   break;
        case MVX_SAMPLER: {
            mvxPlugSampler* s = new mvxPlugSampler(cx, ticks, p, tracks);
            p += (size_t)rowTracks * ticks + 1;
            for (int k = 0; k < 10; k++)
                if (s->samples[k].compressedSize != 0) p += s->samples[k].compressedSize + 0x1d;
            m = s; break; }
        case MVX_GRAIN: {
            mvxPlugGrain* g = new mvxPlugGrain(cx, ticks, p, tracks);
            if (g->compressed == 0) p += (size_t)g->sampleCount * 2 + 0x1a + (size_t)rowTracks * ticks;
            else                    p += (size_t)g->compressedSize + 0x1e + (size_t)rowTracks * ticks;
            m = g; break; }
        case MVX_GRAINDLS:
            m = new mvxPlugGrainDLS(cx, ticks, &p, tracks);            // advances p itself
            break;
        default: ok = false; break;                              // cannot happen: ids were validated
        }
        d->machines[(size_t)i] = m;
        if (p > end) ok = false;                                 // cannot happen: the layout was validated
    }
    if (ok && p != end) ok = false;                              // the walk must consume exactly the validated song
    if (!ok) { mvxSystem_FreeMusic(inst); return 0; }
    (void)begin;
    d->loaded = true;
    return 1;
}

void MVXCALL mvxSystem_FreeMusic(mvxInstance* inst)
{
    mvxInstanceInternal* d = inst->priv;
    for (mvxMachine* m : d->machines) delete m;
    d->machines.clear();
    d->connections = nullptr;
    d->clipStart.clear(); d->clipEnd.clear();
    d->song.clear(); d->song.shrink_to_fit();
    d->ctx.FreeTables();
    d->loaded = false;
    inst->NumMachines = inst->NumConnections = 0;
    inst->MachineIDs = inst->MachineOrder = inst->MasterSeq = inst->TPBSeq = inst->BPMSeq = nullptr;
    inst->ClipStart = inst->ClipEnd = nullptr;
    inst->BPM = inst->TPB = inst->MasterTick = inst->NumMasterTicks = inst->SongLength = inst->SamplesPerTick = inst->SongBytes = 0;
    inst->MasterVolume = 0xfe;
}

// What the original playback thread did each time a tick boundary was reached.
void MVXCALL mvxSystem_Tick(mvxInstance* inst)
{
    mvxInstanceInternal* d = inst->priv;
    if (!d->loaded) return;
    for (int i = 1; i < inst->NumMachines; i++)
        if (d->machines[(size_t)i]) d->machines[(size_t)i]->Tick();
    if (inst->MasterTick < inst->NumMasterTicks) {
        if (inst->MasterSeq[inst->MasterTick] != 0xff) inst->MasterVolume = inst->MasterSeq[inst->MasterTick];
        if (inst->TPBSeq[inst->MasterTick]    != 0xff) inst->TPB = inst->TPBSeq[inst->MasterTick];
        if (inst->BPMSeq[inst->MasterTick]    != 0xff) inst->BPM = inst->BPMSeq[inst->MasterTick];
        inst->SamplesPerTick = 0x285ff0 / (inst->BPM * inst->TPB);   // BPM/TPB are never 0: validated at load
    }
    inst->MasterTick++;
}
