#pragma once

#include "SkaleEffect.h"

namespace skale
{
    // mda Stereo.dll by Paul Kellett (Maxim Digital Audio)
    class EffectMdaStereo : public Effect
    {
    public:
        EffectMdaStereo(const Song::Effect& settings);

        void Process(Frame* frames, uint32_t numFrames) override;

    private:
        static constexpr uint32_t kMaxDelay = 4410;

        float m_direct[2];
        float m_delayed[2];
        float m_delay;
        float m_modulation;
        float m_phaseStep;

        float m_phase = 0.0f;
        uint32_t m_position = 0;
        float m_buffer[kMaxDelay + 1] = {};
    };
}
// namespace skale