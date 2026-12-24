#include "mvxPlug_Sweep_B.h"
#include "mvxMachineList.h"

mvxPlugSweep_B::mvxPlugSweep_B(mvxContext* ctx_, int ticks, char* data, int tracks)
    : ctx(ctx_), tracks_(tracks)
{
        td.Load(ticks, (const uint8_t*)data, mvxRowStride(MVX_SWEEP_B, tracks));
        for (int i = 0; i < 0xff; i++) {
            float e = (float)((i & 0xf) + (i >> 4) * 12 - 1) / 12.0f;
            noteFreq_[i] = (float)(pow(2.0, (double)e) * 16.3516);
        }
        noteFreq_[0xff] = 0.0f;
        notes_.assign((size_t)tracks, 0);
        for (int i = 0; i < tracks * 2; i++) { voices_.push_back(new mvxPlugSweep_B_Track(ctx, &P, noteFreq_)); flags_.push_back(0); }
}

mvxPlugSweep_B::~mvxPlugSweep_B()
{ for (auto* v : voices_) delete v;
}

void mvxPlugSweep_B::Tick()
{
        const uint8_t* r = td.Next();
        if (!r) return;
        for (int k = 0; k <= 0x10; k++) if (r[k] != 0xff) P.p[k] = r[k];
        for (int t = 0; t < tracks_; t++) if (r[0x11 + t] != 0) notes_[t] = r[0x11 + t];
        CheckNewNotes();
}

int mvxPlugSweep_B::Render(float* buf, int n, float gain)
{
        memset(buf, 0, (size_t)n * 8);
        int ret = 0;
        for (int i = 0; i < tracks_ * 2; i++) {
            if (flags_[i] != 0) { voices_[i]->Render(buf, n, gain); ret = 1; }
            flags_[i] = voices_[i]->active() ? 1 : 0;
        }
        return ret;
}

void mvxPlugSweep_B::CheckNewNotes()
{
        for (int t = 0; t < tracks_; t++) {
            uint8_t note = notes_[t];
            int& fA = flags_[2 * t];
            int& fB = flags_[2 * t + 1];
            mvxPlugSweep_B_Track* A = voices_[2 * t];
            mvxPlugSweep_B_Track* B = voices_[2 * t + 1];
            if (note == 0xff) {
                if (fA != 0) A->Reset(0xff);
                if (fB != 0) B->Reset(0xff);
            } else if (note != 0) {
                if (fA == 0) {
                    if (fB == 0) A->Reset(note);
                    else { A->Reset(note); B->startRelease(); }
                    fA = 1;
                } else {
                    A->startRelease();
                    B->Reset(note);
                    fB = 1;
                }
                notes_[t] = 0;
            }
        }
}

