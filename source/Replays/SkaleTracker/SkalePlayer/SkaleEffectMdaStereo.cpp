#include "SkaleEffectMdaStereo.h"

#include <math.h>

namespace skale
{
    EffectMdaStereo::EffectMdaStereo(const Song::Effect& settings)
    {
        const auto width = settings.GetParam(0);
        const auto delay = settings.GetParam(1);
        const auto balance = settings.GetParam(2);
        const auto modulation = settings.GetParam(3);

        if (width < 0.5f) // haas
        {
            m_direct[0] = 0.25f + 1.5f * width;
            m_delayed[0] = 0.0f;
            m_direct[1] = 2.0f * width;
            m_delayed[1] = 1.0f - m_direct[1];
        }
        else // comb
        {
            m_direct[0] = m_direct[1] = 1.5f - width;
            m_delayed[0] = width - 0.5f;
            m_delayed[1] = -m_delayed[0];
        }
        const auto gain = 0.5f + fabsf(width - 0.5f);
        const float balances[] = { balance > 0.5f ? (1.0f - balance) * 2.0f : 1.0f, balance > 0.5f ? 1.0f : balance * 2.0f };
        for (uint32_t i = 0; i < 2; i++)
        {
            m_direct[i] *= balances[i] * gain;
            m_delayed[i] *= balances[i] * gain;
        }

        m_delay = float(20.0 + 2080.0 * delay * delay);
        m_modulation = float(2100.0 * modulation * modulation);
        m_phaseStep = float(3.141 * pow(10.0, -2.0 + 3.0 * settings.GetParam(4)) / kSampleRate);
    }

    void EffectMdaStereo::Process(Frame* frames, uint32_t numFrames)
    {
        for (auto* end = frames + numFrames; frames != end; frames++)
        {
            const auto input = frames->left + frames->right;
            m_buffer[m_position] = input;

            auto delay = double(m_delay);
            if (m_modulation > 0.0f)
            {
                delay += fabs(m_modulation * sin(m_phase));
                m_phase += m_phaseStep;
            }
            const auto delayed = m_buffer[(m_position + uint32_t(delay)) % kMaxDelay];
            m_position = m_position ? m_position - 1 : kMaxDelay;

            frames->left = input * m_direct[0] - delayed * m_delayed[0];
            frames->right = input * m_direct[1] - delayed * m_delayed[1];
        }
        m_phase = float(fmod(m_phase, kPi2));
    }
}
// namespace skale