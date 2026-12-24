#include "mvxInstance.h"

static const int kBufFloats = 0x2b110;                // 4 seconds of stereo @ 44.1kHz per machine buffer

static void clearbuffers(mvxInstanceInternal* d, int numfloats)
{
    for (size_t i = 0; i < d->bufferpool.size(); i++)
        for (int j = 0; j < numfloats; j++) d->bufferpool[i][j] = 0.0f;
    for (size_t i = 0; i < d->touched.size(); i++) d->touched[i] = 0;
}

void MVXCALL mvxMixer_Init(mvxInstance* inst)
{
    mvxInstanceInternal* d = inst->priv;
    mvxMixer_DeInit(inst);
    if (!d->loaded) return;
    for (int i = 0; i < inst->NumMachines; i++) d->bufferpool.push_back(new float[kBufFloats]());   // zero-filled
    d->touched.assign((size_t)inst->NumMachines, 0);
}

void MVXCALL mvxMixer_DeInit(mvxInstance* inst)
{
    mvxInstanceInternal* d = inst->priv;
    for (float* b : d->bufferpool) delete[] b;
    d->bufferpool.clear();
    d->touched.clear();
}

static void mvxMixer_Mix(float* src, float* dst, float gain, int n)
{
    // x87 in the original: dst + src*gain with the product kept exact, rounded once at the store
    do { *dst = (float)((double)*dst + (double)*src * (double)gain); src++; dst++; n--; } while (n != 0);
}

static bool isGenerator(uint8_t id)
{
    // Drum, Sweep, Sweep_B, BandSaw, Sampler, Monsta, Grain, GrainDLS: only active inside their clip range
    return id == 0x03 || id == 0x07 || id == 0x01 || id == 0x11 || id == 0x12 || id == 0x14 || id == 0x15 || id == 0x17;
}

static void renderBlock(mvxInstance* inst, float* out, int numsamples)
{
    mvxInstanceInternal* d = inst->priv;
    const int numfloats = numsamples * 2;
    clearbuffers(d, numfloats);

    for (int k = 0; k < inst->NumMachines - 1; k++) {
        const int m = inst->MachineOrder[k];
        const uint8_t id = inst->MachineIDs[m];

        bool active = (isGenerator(id) &&
                       inst->ClipStart[m] <= inst->MasterTick &&
                       inst->MasterTick <= inst->ClipEnd[m]) ||
                      id == 0x05 || id == 0x10 || id == 0x16 ||   // Delay, Reverb, Freeverb always run (tails)
                      d->touched[m] != 0;
        if (!active) continue;
        if (d->machines[m]->Render(d->bufferpool[m], numsamples, 1.0f) == 0) continue;

        for (int c = 0; c < inst->NumConnections; c++) {
            const MVX_CONNECTION& cn = d->connections[c];
            if (cn.src != m) continue;
            mvxMixer_Mix(d->bufferpool[m], d->bufferpool[cn.dst], (float)cn.vol / 255.0f, numfloats);
            d->touched[cn.dst] = 1;
        }
    }
    for (int j = 0; j < numfloats; j++) out[j] = d->bufferpool[0][j];
}

void MVXCALL mvxMixer_Render(mvxInstance* inst, float* out, int numsamples)
{
    mvxInstanceInternal* d = inst->priv;
    if (numsamples <= 0) return;
    if (!d->loaded || d->bufferpool.empty()) { memset(out, 0, (size_t)numsamples * 8); return; }   // nothing loaded / mixer not initialised
    // The per-machine buffers hold 4 seconds; longer requests are rendered in consecutive blocks.
    while (numsamples > 0) {
        const int n = numsamples < kBufFloats / 2 ? numsamples : kBufFloats / 2;
        renderBlock(inst, out, n);
        out += (size_t)n * 2; numsamples -= n;
    }
}
