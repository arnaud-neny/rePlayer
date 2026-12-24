#include "mvxPlug_Monsta.h"
#include "mvxMachineList.h"

mvxPlugMonsta::mvxPlugMonsta(mvxContext* ctx_, int ticks, char* data, int tracks)
    : ctx(ctx_), tracks_(tracks)
{
        td.Load(ticks, (const uint8_t*)data, mvxRowStride(MVX_MONSTA, tracks));
        for (int i = 0; i < 0xff; i++) {
            float e = (float)((i & 0xf) + (i >> 4) * 12 - 1) / 12.0f;
            noteFreq_[i] = (float)(pow(2.0, (double)e) * 16.3516);
        }
        noteFreq_[0xff] = 0.0f;
        notes_.assign((size_t)tracks, 0);
        toggle_.assign((size_t)tracks, 0);
        for (int i = 0; i < tracks * 2; i++) voices_.push_back(new mvxPlugMonsta_Track(ctx, P_, noteFreq_));
}

mvxPlugMonsta::~mvxPlugMonsta()
{ for (auto* v : voices_) delete v;
}

void mvxPlugMonsta::Tick()
{
        const uint8_t* r = td.Next();
        if (!r) return;
        for (int k = 0; k < 0x1d; k++) if (r[k] != 0xff) P_[k] = r[k];
        for (int t = 0; t < tracks_; t++) {
            if (r[0x1d + t] != 0) notes_[t] = r[0x1d + t];
            voices_[2 * t]->Tick();
            voices_[2 * t + 1]->Tick();
        }
        CheckNewNotes();
}

int mvxPlugMonsta::Render(float* buf, int n, float gain)
{
        memset(buf, 0, (size_t)n * 8);
        if (tracks_ * 2 < 1) return 0;
        for (int i = 0; i < tracks_ * 2; i++) voices_[i]->Render(buf, n, gain);
        return 1;
}

void mvxPlugMonsta::CheckNewNotes()
{
        for (int t = 0; t < tracks_; t++) {
            uint8_t note = notes_[t];
            mvxPlugMonsta_Track* A = voices_[2 * t];
            mvxPlugMonsta_Track* B = voices_[2 * t + 1];
            if (note == 0xff) {
                if (!A->idle()) A->Reset(0xff);
                if (!B->idle()) B->Reset(note);
            } else if (note != 0) {
                int tg = toggle_[t];
                if (P_[0x1b] == 0) {                        // no glide: release the current voice, start on the other
                    voices_[2 * t + tg]->Reset(0xff);
                    voices_[2 * t + 1 - tg]->Reset(note);
                    toggle_[t] = (uint8_t)(1 - tg);
                } else {
                    voices_[2 * t + tg]->Reset(note);
                }
                notes_[t] = 0;
            }
        }
}

