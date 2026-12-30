#pragma once

#include "SkaleEffect.h"

namespace skale
{
    // mda Delay.dll by Paul Kellett (Maxim Digital Audio)
    class EffectMdaDelay : public Effect
    {
    public:
        EffectMdaDelay(const Song::Effect& settings);

        void Process(Frame* frames, uint32_t numFrames) override;

    private:
        static constexpr uint32_t kMaxDelay = 32766;
        static constexpr uint32_t kBufferSize = kMaxDelay + 1;

        uint32_t m_delays[2];
        float m_low;
        float m_high;
        float m_filter;
        float m_feedback;
        float m_wet;
        float m_dry;

        float m_state = 0.0f;
        uint32_t m_position = 0;
        float m_buffer[kBufferSize] = {};
    };
}
// namespace skale