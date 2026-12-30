#include "SkaleEffectMdaDelay.h"

#include <algorithm>
#include <math.h>

namespace skale
{
    EffectMdaDelay::EffectMdaDelay(const Song::Effect& settings)
    {
        const auto delay = settings.GetParam(0);
        const auto ratio = settings.GetParam(1);
        const auto tone = settings.GetParam(3);
        const auto mix = settings.GetParam(4);
        const auto output = settings.GetParam(5);

        static constexpr float kRatios[] = { 2.0f, 1.5f, 1.3333f, 1.2f, 1.0f, 0.8333f, 0.75f, 0.6667f, 0.5f };
        static constexpr uint32_t kFirstRatio = 9;
        const auto ratioIndex = uint32_t(ratio * 17.9f);
        const auto rightRatio = ratioIndex >= kFirstRatio ? kRatios[ratioIndex - kFirstRatio] : 4.0f * ratio;
        const auto length = float(double(delay) * delay * kMaxDelay);
        m_delays[0] = std::clamp(uint32_t(length), 4u, kMaxDelay);
        m_delays[1] = std::clamp(uint32_t(double(length) * rightRatio), 4u, kMaxDelay);

        // the tone changes the crossover frequency and the high/low mix
        auto filter = tone;
        if (tone > 0.5f)
        {
            filter = 0.5f * filter - 0.25f;
            m_low = -2.0f * filter;
            m_high = 1.0f;
        }
        else
        {
            m_high = 2.0f * filter;
            m_low = 1.0f - m_high;
        }
        m_filter = float(exp(-kPi2 * pow(10.0, 2.2f + 4.5f * filter) / kSampleRate));

        m_feedback = 0.495f * settings.GetParam(2);
        m_wet = output * (1.0f - (1.0f - mix) * (1.0f - mix));
        m_dry = output * 2.0f * (1.0f - mix * mix);
    }

    void EffectMdaDelay::Process(Frame* frames, uint32_t numFrames)
    {
        for (auto* end = frames + numFrames; frames != end; frames++)
        {
            const auto left = m_buffer[(m_position + m_delays[0]) % kBufferSize];
            const auto right = m_buffer[(m_position + m_delays[1]) % kBufferSize];

            const auto input = m_wet * (frames->left + frames->right) + m_feedback * (left + right);
            m_state = Flush(m_filter * (m_state - input) + input);
            m_buffer[m_position] = Flush(m_low * m_state + m_high * input);
            m_position = m_position ? m_position - 1 : kBufferSize - 1;

            *frames = { m_dry * frames->left + left, m_dry * frames->right + right };
        }
    }
}
// namespace skale