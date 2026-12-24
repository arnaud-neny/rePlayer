#include "mvxPlug_BandSaw_Osc.h"

mvxPlugBandSaw_Osc::mvxPlugBandSaw_Osc()
{
        // 0x3f3496b7c0000000 == 0.000314159260597...
        const uint64_t bits = 0x3f3496b7c0000000ull; double d; memcpy(&d, &bits, 8);
        float a0 = (float)atan(d);
        c_ = (-(1.0f - a0)) / (a0 + 1.0f);
}

float mvxPlugBandSaw_Osc::GetSample(double freq)
{
        float ph = phase_, f;
        bool recompute;
        if (ph >= 1.0f) { ph = ph - 1.0f; recompute = true; f = 0.0f; }
        else { f = lastFreq_; recompute = (f == 0.0f); }          // NaN -> keep cached values (ucomiss/jp)
        if (recompute) {
            f = (float)freq;
            invF_ = 1.0f / f;
            float half = invF_ * 0.5f;
            lastFreq_ = f;
            N_ = (float)floor((double)half) + 1.0f;
            a_  = (float)pow((double)base_, (double)(1.0f / half));
            aN_ = (float)pow((double)a_, (double)N_);
        }
        float w  = ph * 6.2831855f;
        float t2 = w * N_;
        float c1 = (float)cos((double)w);
        phase_ = f + ph;
        float c2 = (float)cos((double)t2);
        float num1 = 1.0f - c2 * aN_;
        float c3 = (float)cos((double)(t2 - w));
        float num = num1 - (c1 - c3 * aN_) * a_;
        float den = ((a_ - (c1 + c1)) * a_ + 1.0f) * invF_;
        float y = num / den - f;
        float o = (y + y1_) * k_ - c_ * z_;
        y1_ = y;
        z_ = o;
        return o;
}

