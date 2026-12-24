#include "mvxPlug_Monsta_Track.h"
#include "mvxLibC.h"

float MonstaEnvelope::Get()
{
        int p = pos;
        if (!releasing) {
            float v;
            if (p < A) v = (float)p / (float)A;
            else {
                v = level;
                if (p < D + A) v = (1.0f - (float)(p - A) / (float)D) * (1.0f - v) + v;
            }
            last = v;
            pos = p + 1;
            if (S + D + A < p + 1) { releasing = true; pos = 0; }
            return v;
        }
        if (R < p) return 0.0f;
        pos = p + 1;
        return (1.0f - (float)p / (float)R) * last;
}

void MonstaEnvelope::Start()
{ pos = 0; releasing = false;
}

void MonstaEnvelope::StartRelease()
{ if (!releasing) { pos = 0; releasing = true; }
}

void MonstaEnvelope::RestartSustain()
{ if (A + D < pos && !releasing) pos = A + D;
}

bool MonstaEnvelope::Ended() const
{ return releasing && R < pos;
}


mvxPlugMonsta_Track::mvxPlugMonsta_Track(mvxContext* ctx_, const uint8_t* par, const float* noteFreq)
    : ctx(ctx_), p_(par), noteFreq_(noteFreq)
{
        idle_ = true;
        for (int i = 0; i < MAXUNI; i++) {
            ph1_[i] = (double)((float)ctx->rnd.mrand() / 32767.0f);
            ph2_[i] = (double)((float)ctx->rnd.mrand() / 32767.0f);
            ph3_[i] = (double)((float)ctx->rnd.mrand() / 32767.0f);
        }
        lfoPhase_ = 0.0;
}

bool mvxPlugMonsta_Track::idle() const
{ return idle_;
}

void mvxPlugMonsta_Track::Tick()
{
        auto P = [&](int k) { return (float)p_[k]; };
        uni_   = p_[0];
        wave1_ = p_[1];  vol1_ = P(2) / 255.0f + 0.0f;  tr1_ = (int)p_[3] - 0x80;
        wave2_ = p_[4];  vol2_ = P(5) / 255.0f + 0.0f;  tr2_ = (int)p_[6] - 0x80;
        wave3_ = p_[7];  vol3_ = P(8) / 255.0f + 0.0f;  tr3_ = (int)p_[9] - 0x80;
        detune_ = (double)((P(0xa) / 255.0f) * 0.0002f + 0.0f);
        ftype_ = p_[0xb];
        cutBase_ = (float)pow((double)(P(0xc) / 255.0f), 2.0) * 22050.0f;
        q_ = (P(0xd) / 255.0f) * 10.0f + 0.0f;
        amp_.A = (int)p_[0xe] * 0x1b9;  amp_.D = (int)p_[0xf] * 0x1b9;
        amp_.S = (int)p_[0x11] * 0x113a; amp_.R = (int)p_[0x12] * 0x1b9;
        amp_.level = P(0x10) / 255.0f + 0.0f;
        flt_.A = (int)p_[0x13] * 0x1b9; flt_.D = (int)p_[0x14] * 0x1b9;
        flt_.S = (int)p_[0x16] * 0x113a; flt_.R = (int)p_[0x17] * 0x1b9;
        flt_.level = P(0x15) / 255.0f + 0.0f;
        envAmt_ = (P(0x18) / 255.0f) * 44100.0f - 22050.0f;
        lfoSpeed_ = (double)(((P(0x19) / 255.0f) / 44100.0f) * 32.0f);
        lfoAmt_ = (P(0x1a) / 255.0f) * 44100.0f - 22050.0f;
        width_ = P(0x1c) / 255.0f + 0.0f;
        glide_ = (int)p_[0x1b];
}

void mvxPlugMonsta_Track::Reset(uint8_t note)
{
        if (note == 0xff) {
            if (!amp_.releasing) { amp_.pos = 0; amp_.releasing = true; }
            if (!flt_.releasing) { flt_.pos = 0; flt_.releasing = true; }
            return;
        }
        const int n0 = (note & 0xf) + (note >> 4) * 12;
        if (glide_ == 0 || (amp_.releasing && amp_.R < amp_.pos)) {
            memset_filters();
            float f1 = (freq(tr1_ + n0) * 0.5f) / 44100.0f;
            float f2 = (freq(tr2_ + n0) * 0.5f) / 44100.0f;
            float f3 = freq(tr3_ + n0);
            inc1_ = f1; inc2_ = f2;
            idle_ = false; glideCnt_ = 0;
            amp_.pos = 0; amp_.releasing = false;
            flt_.pos = 0; flt_.releasing = false;
            inc3_ = (f3 * 0.5f) / 44100.0f;
            d1_ = d2_ = d3_ = 0.0;
        } else {
            float f1 = (freq(tr1_ + n0) * 0.5f) / 44100.0f;
            float f2 = (freq(tr2_ + n0) * 0.5f) / 44100.0f;
            float f3 = freq(tr3_ + n0) * 0.5f;
            idle_ = false;
            glideCnt_ = glide_ * 0x1fe;
            float steps = (float)(glide_ * 0x1fe);
            d1_ = (double)((f1 - inc1_) / steps);
            d2_ = (double)((f2 - inc2_) / steps);
            d3_ = (double)((f3 / 44100.0f - inc3_) / steps);
            amp_.RestartSustain();
            flt_.RestartSustain();
        }
}

int mvxPlugMonsta_Track::Render(float* out, int n, float gain)
{
        if (idle_) { lfoPhase_ = (double)n * lfoSpeed_ + lfoPhase_; return 0; }
        if (amp_.releasing && amp_.R < amp_.pos) {
            idle_ = true;
            lfoPhase_ = (double)n * lfoSpeed_ + lfoPhase_;
            return 0;
        }
        for (int s = 0; s < n; s++) {
            float wA = width_ * 0.5f;            // weight toward buf[0]
            float wB = 1.0f - wA;                // weight toward buf[1]
            double lp = lfoPhase_;
            lfoPhase_ = lp + lfoSpeed_;
            float lfo = ((float)sin((double)(float)lp) + 1.0f) * 0.5f;
            float envA = amp_.Get();
            float envF = flt_.Get();
            float accA = 0.0f, accB = 0.0f;       // (accB starts as the 'param_2' accumulator)
            int N = uni_;
            for (int i = 0; i < N; i++) {
                float o1 = osc(wave1_, ph1_[i]);
                float o2 = osc(wave2_, ph2_[i]);
                float o3 = osc(wave3_, ph3_[i]);
                float mix = (o3 * vol3_ + (o2 * vol2_ + o1 * vol1_)) / 3.0f;   // real association (Ghidra printed it left-to-right)
                if ((N & 1) != 0 && i == N - 1) { wB = 0.5f; wA = 0.5f; }
                accB = accB + mix * wB;
                accA = mix * wA + accA;
                double dd = ((double)i * detune_) / (double)N;
                ph1_[i] = (double)inc1_ + dd + ph1_[i];
                ph2_[i] = (double)inc2_ + dd + ph2_[i];
                ph3_[i] = (double)inc3_ + dd + ph3_[i];
                wA = 1.0f - wA;
                wB = 1.0f - wB;
            }
            float cut = envF * envAmt_ + cutBase_ + lfo * lfoAmt_;
            if (cut < 22000.0f) { if (cut <= 10.0f) cut = 10.0f; }
            else cut = 22000.0f;
            float yA = filter((accA / (float)N) * envA, cut, q_, rbjA_);
            out[0] = yA * gain + out[0];
            float yB = filter((accB / (float)N) * envA, cut, q_, rbjB_);
            out[1] = yB * gain + out[1];
            out += 2;
            if (glideCnt_ > 0) {
                glideCnt_--;
                inc1_ = inc1_ + (float)d1_;
                inc2_ = inc2_ + (float)d2_;
                inc3_ = (float)d3_ + inc3_;
            }
        }
        return 1;
}

float mvxPlugMonsta_Track::freq(int t) const
{
        int idx = ((t / 12) << 4) | (t % 12);
        if (idx < 0 || idx >= 0xff) return 0.0f;        // original would read outside the table
        return noteFreq_[idx];
}

void mvxPlugMonsta_Track::memset_filters()
{ rbjA_.Reset(); rbjB_.Reset();
}

float mvxPlugMonsta_Track::osc(int type, double p)
{
        switch (type) {
        case 0: return 0.0f;
        case 1: { float t = (float)p * 3.14f; return (float)sin((double)(t + t)); }
        case 2: return (float)(p - floor(p)) - 0.5f;
        case 3: { double fl = floor((double)(float)p); return (0.5 <= p - fl) ? -1.0f : 1.0f; }
        case 4: return (float)ctx->rnd.mrand() / 16383.5f - 1.0f;
        case 5: { float r = (float)fmod((double)(float)p, 2.0); if (1.0f < r) r = 2.0f - r; return (r - 0.5f) + (r - 0.5f); }
        default: return 0.0f;
        }
}

float mvxPlugMonsta_Track::filter(float x, float f, float q, MonstaRBJFilter& st) const
{
        if (ftype_ == 0 || ftype_ > 6) return x;       // 0 = FilterNone (>6 would index past the original table)
        st.Recalc(ftype_, f, q);
        return st.Filter(x);
}

