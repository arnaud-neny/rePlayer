#include "SkaleEffectMdaThruZero.h"

#include <math.h>

namespace skale
{
    EffectMdaThruZero::EffectMdaThruZero(const Song::Effect& settings)
        : m_depth(1400.0f * float(pow(settings.GetParam(1), 3.0)))
        , m_wet(settings.GetParam(2))
        , m_dry(1.0f - settings.GetParam(2))
        , m_feedback(1.9f * settings.GetParam(3) - 0.95f)
    {
        // no rate, the flanger is stuck to the zero point
        if (settings.GetParam(0) == 0.0f)
            m_phase = 1.0f;
        else
            m_phaseStep = float(2.0 * pow(10.0, 3.0 * settings.GetParam(0) - 2.0) / kSampleRate);
    }

    void EffectMdaThruZero::Process(Frame* frames, uint32_t numFrames)
    {
        for (auto* end = frames + numFrames; frames != end; frames++)
        {
            m_phase += m_phaseStep;
            if (m_phase > 1.0f)
                m_phase -= 2.0f;
            const auto delay = uint32_t((1.0 - double(m_phase) * m_phase) * m_depth);

            m_position = m_position ? m_position - 1 : kBufferSize - 1;
            m_buffer[m_position] = { Flush(frames->left + m_feedback * m_delayed.left), Flush(frames->right + m_feedback * m_delayed.right) };
            m_delayed = m_buffer[(m_position + delay) % kBufferSize];

            frames->left = m_dry * frames->left - m_wet * m_delayed.left;
            frames->right = m_dry * frames->right - m_wet * m_delayed.right;
        }
    }
}
// namespace skale