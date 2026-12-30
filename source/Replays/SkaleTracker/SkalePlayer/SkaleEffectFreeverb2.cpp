#include "SkaleEffectFreeverb2.h"

#include <algorithm>

namespace skale
{
    EffectFreeverb2::EffectFreeverb2(const Song::Effect& settings)
        : m_feedback(settings.GetParam(0) * 0.3f + 0.7f)
        , m_damp(settings.GetParam(1) / 2.5f)
        , m_lowPass(settings.GetParam(3) * 0.96f + 0.04f)
        , m_highPass(settings.GetParam(4) * 0.5f)
        , m_wet(settings.GetParam(5) * 4.0f)
        , m_dry(settings.GetParam(6) * 2.0f)
        , m_gain(m_feedback == 1.0f ? 0.0f : 0.5f) // no input when the reverb is frozen
    {
        m_predelay.buffer.resize(std::max(uint32_t(settings.GetParam(2) * (kSampleRate / 2)), 1u));
        for (uint32_t channel = 0; channel < 2; channel++)
        {
            static constexpr uint32_t kStereoSpread = 23;
            static constexpr uint32_t kCombs[kNumCombs] = { 1116, 1188, 1277, 1356, 1422, 1491, 1557, 1617 };
            static constexpr uint32_t kAllPasses[kNumAllPasses] = { 225, 341, 441, 556 };
            for (uint32_t i = 0; i < kNumCombs; i++)
                m_combs[channel][i].buffer.resize(kCombs[i] + channel * kStereoSpread);
            for (uint32_t i = 0; i < kNumAllPasses; i++)
                m_allPasses[channel][i].buffer.resize(kAllPasses[i] + channel * kStereoSpread);
        }
    }

    void EffectFreeverb2::Process(Frame* frames, uint32_t numFrames)
    {
        for (auto* end = frames + numFrames; frames != end; frames++)
        {
            const auto input = m_predelay.Get();
            m_predelay.Push((frames->left + frames->right) * m_gain);

            m_lowPassState = Flush(m_lowPassState * (1.0f - m_lowPass) + input * m_lowPass);
            m_highPassState = Flush(m_highPassState * (1.0f - m_highPass) + m_lowPassState * m_highPass);
            const auto filtered = m_lowPassState - m_highPassState;

            frames->left = ProcessChannel(0, filtered) * m_wet + frames->left * m_dry;
            frames->right = ProcessChannel(1, filtered) * m_wet + frames->right * m_dry;
        }
    }

    float EffectFreeverb2::ProcessChannel(uint32_t channel, float input)
    {
        float output = 0.0f;
        for (auto& comb : m_combs[channel])
        {
            const auto delayed = comb.Get();
            comb.state = Flush(delayed * (1.0f - m_damp) + comb.state * m_damp);
            comb.Push(input * 0.1f + comb.state * m_feedback);
            output += delayed;
        }
        for (auto& allPass : m_allPasses[channel])
        {
            const auto delayed = allPass.Get();
            allPass.Push(output + delayed * 0.5f);
            output = delayed * 0.75f - output * 0.5f;
        }
        return output;
    }
}
// namespace skale