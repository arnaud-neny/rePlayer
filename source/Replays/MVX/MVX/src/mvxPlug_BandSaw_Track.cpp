#include "mvxPlug_BandSaw_Track.h"
#include "mvxMachineList.h"
#include "mvxEnvelope.h"



mvxPlugBandSaw_Track::mvxPlugBandSaw_Track(mvxContext* ctx_, const BandSawParams* par, const float* noteFreq)
    : ctx(ctx_), par_(par), noteFreq_(noteFreq)
{
}

bool mvxPlugBandSaw_Track::active() const
{ return active_ != 0;
}

void mvxPlugBandSaw_Track::startRelease()
{ if (release_ == 0) release_ = (uint32_t)par_->p[0x12 - 0xc] * 0x1b9u;
}

void mvxPlugBandSaw_Track::Reset(uint8_t note)
{
        const BandSawParams& P = *par_;
        if (note == 0xff) { startRelease(); return; }
        release_ = 0;
        float f = noteFreq_[note];
        inc1_ = (f * 0.5f) / 44100.0f;
        float g = (float)pow(1.0594631433486938, (double)((float)((int)P.p[0xd - 0xc] - 128) * 0.0078125f));
        ph2_ = 0.0f; ph1_ = 0.0f; envT_ = 0.0f;
        attackCnt_ = 0; active_ = 1; sustainCnt_ = 0; decayCnt_ = 0; lastAmp_ = 0.0f;
        inc2_ = ((g * f) * 0.5f) / 44100.0f;
        flt_.Reset();
}

int mvxPlugBandSaw_Track::Render(float* out, int n, float gain)
{
        const BandSawParams& P = *par_;
        auto B = [&](int off) { return P.p[off - 0xc]; };
        envInc_  = (256.0f / (float)B(0x16)) / 44100.0f;
        cutBase_ = (float)B(0x14) * 86.47059f;
        res_     = (float)B(0x15) * 0.00390625f;
        envAmt_  = (float)B(0x18) * 100.0f;
        bend_    = (float)pow(1.0594631433486938, (double)((float)((int)B(0xc) - 128) / 10.0f));
        const uint32_t attack = (uint32_t)B(0xe) * 0x1b9u;
        const uint32_t decay  = (uint32_t)B(0xf) * 0x1b9u;
        const uint32_t susT   = (uint32_t)B(0x11);
        const uint32_t relLen = (uint32_t)B(0x12) * 0x1b9u;
        const float    sus    = (float)B(0x10) * 0.00390625f;
        for (int i = 0; i < n; i++) {
            float o1 = osc1_.GetSample((double)(bend_ * inc1_));
            float o2 = osc2_.GetSample((double)(bend_ * inc2_));
            float mix = (o2 + o1) * 0.5f;
            if (B(0x13) != 0) {
                float e = 0.0f;
                if (envT_ <= 1.0f) {
                    e = ctx->env.GetEnvPoint(envT_, (uint16_t)((uint16_t)B(0x17) * 0xff));
                    e = e * envAmt_;
                }
                flt_.Recalc(e + cutBase_, res_);
            }
            float o = flt_.Filter(mix * gain, B(0x13));
            float amp;
            if (release_ == 0) {
                if (attackCnt_ < attack) {
                    uint32_t c = attackCnt_++;
                    amp = (float)c / (float)attack;
                } else if (decayCnt_ < decay) {
                    uint32_t c = decayCnt_++;
                    amp = (1.0f - (float)c / (float)decay) * (1.0f - sus) + sus;
                } else {
                    amp = sus;
                    if (susT * 0x113au < sustainCnt_) release_ = relLen;
                    else sustainCnt_ = sustainCnt_ + 1;
                }
                lastAmp_ = amp;
            } else {
                uint32_t c = release_;
                release_ = c - 1;
                if (release_ == 0) { active_ = 0; return 1; }
                amp = ((float)c / (float)relLen) * lastAmp_;
            }
            out[0] = amp * o + out[0];
            out[1] = amp * o + out[1];
            out += 2;
            envT_ = envInc_ + envT_;
            float n1 = bend_ * inc1_ + ph1_;
            float n2 = bend_ * inc2_ + ph2_;
            ph1_ = n1; ph2_ = n2;
            if (1.0f < n1) ph1_ = n1 - 1.0f;
            if (1.0f < n2) ph2_ = n2 - 1.0f;
        }
        return 1;
}

