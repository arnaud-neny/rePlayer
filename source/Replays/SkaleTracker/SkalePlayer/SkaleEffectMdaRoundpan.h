#pragma once

#include "SkaleEffect.h"

namespace skale
{
    // mda Roundpan.dll by Paul Kellett (Maxim Digital Audio)
    class EffectMdaRoundpan : public Effect
    {
    public:
        EffectMdaRoundpan(const Song::Effect& settings);

        void Process(Frame* frames, uint32_t numFrames) override;

    private:
        static constexpr float kMaxAngle = float(2.0 * kPi2);

        float m_angle;
        float m_step = 0.0f;
    };
}
// namespace skale