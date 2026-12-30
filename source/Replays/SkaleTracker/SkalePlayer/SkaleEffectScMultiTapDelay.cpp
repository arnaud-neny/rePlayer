#include "SkaleEffectScMultiTapDelay.h"

#include <algorithm>

namespace skale
{
    EffectScMultiTapDelay::EffectScMultiTapDelay(const Song::Effect& settings)
        : m_dry(settings.GetParam(12) * 2.0f)
    {
        for (uint32_t i = 0; i < kNumTaps; i++)
        {
            const auto pan = settings.GetParam(6 + i) * 2.0f - 1.0f;
            const auto level = settings.GetParam(9 + i) * 2.0f;
            m_taps[i].delay = uint32_t(std::max(settings.GetParam(i) * 4000.0f, 0.1f) * double(kSampleRate) / 1000.0);
            m_taps[i].feedback = settings.GetParam(3 + i);
            m_taps[i].left = pan > 0.0f ? (1.0f - pan) * level : level;
            m_taps[i].right = pan < 0.0f ? (1.0f + pan) * level : level;
        }
    }

    void EffectScMultiTapDelay::Process(Frame* frames, uint32_t numFrames)
    {
        for (auto* end = frames + numFrames; frames != end; frames++)
        {
            m_position = (m_position + 1) % kBufferSize;

            auto input = frames->left + frames->right;
            Frame output = { frames->left * m_dry, frames->right * m_dry };
            for (auto& tap : m_taps)
            {
                const auto delayed = m_buffer[(m_position + kBufferSize - tap.delay) % kBufferSize];
                input += delayed * tap.feedback;
                output.left += delayed * tap.left;
                output.right += delayed * tap.right;
            }
            m_buffer[m_position] = Flush(input);
            *frames = output;
        }
    }
}
// namespace skale