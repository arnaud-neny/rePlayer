#pragma once

#include "SkaleEffect.h"

namespace skale
{
    // sc Multi Tap Delay.dll
    class EffectScMultiTapDelay : public Effect
    {
    public:
        EffectScMultiTapDelay(const Song::Effect& settings);

        void Process(Frame* frames, uint32_t numFrames) override;

    private:
        static constexpr uint32_t kNumTaps = 3;
        static constexpr uint32_t kBufferSize = 4 * kSampleRate;

        struct
        {
            uint32_t delay;
            float feedback;
            float left;
            float right;
        } m_taps[kNumTaps];
        const float m_dry;

        uint32_t m_position = 0;
        float m_buffer[kBufferSize] = {};
    };
}
// namespace skale