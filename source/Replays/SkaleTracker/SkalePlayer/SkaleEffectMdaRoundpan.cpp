#include "SkaleEffectMdaRoundpan.h"

#include <math.h>

namespace skale
{
    EffectMdaRoundpan::EffectMdaRoundpan(const Song::Effect& settings)
        : m_angle(float((settings.GetParam(0) - 0.5) * kPi2))
    {
        // the middle of the range doesn't rotate
        const auto speed = double(settings.GetParam(1));
        if (speed > 0.55)
            m_step = float(20.0 * (speed - 0.55) / kSampleRate);
        else if (speed < 0.45)
            m_step = float(-20.0 * (0.45 - speed) / kSampleRate);
    }

    void EffectMdaRoundpan::Process(Frame* frames, uint32_t numFrames)
    {
        for (auto* end = frames + numFrames; frames != end; frames++)
        {
            const auto input = 0.5f * (frames->left + frames->right);
            frames->left = float(-sin(0.5f * m_angle - 0.7854f) * input);
            frames->right = float(sin(0.5f * m_angle + 0.7854f) * input);
            m_angle += m_step;
        }
        if (m_angle < 0.0f)
            m_angle += kMaxAngle;
        else if (m_angle > kMaxAngle)
            m_angle -= kMaxAngle;
    }
}
// namespace skale