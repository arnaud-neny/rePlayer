#pragma once

#include "SkaleEffect.h"

namespace skale
{
    // Freeverb2.dll by Jezar at Dreampoint
    class EffectFreeverb2 : public Effect
    {
    public:
        EffectFreeverb2(const Song::Effect& settings);

        void Process(Frame* frames, uint32_t numFrames) override;

    private:
        static constexpr uint32_t kNumCombs = 8;
        static constexpr uint32_t kNumAllPasses = 4;

        struct DelayLine
        {
            std::vector<float> buffer;
            uint32_t position = 0;
            float state = 0.0f;

            float Get() const { return buffer[position]; }
            void Push(float value)
            {
                buffer[position] = Flush(value);
                if (++position == buffer.size())
                    position = 0;
            }
        };

    private:
        float ProcessChannel(uint32_t channel, float input);

    private:
        const float m_feedback;
        const float m_damp;
        const float m_lowPass;
        const float m_highPass;
        const float m_wet;
        const float m_dry;
        const float m_gain;

        float m_lowPassState = 0.0f;
        float m_highPassState = 0.0f;
        DelayLine m_predelay;
        DelayLine m_combs[2][kNumCombs];
        DelayLine m_allPasses[2][kNumAllPasses];
    };
}
// namespace skale