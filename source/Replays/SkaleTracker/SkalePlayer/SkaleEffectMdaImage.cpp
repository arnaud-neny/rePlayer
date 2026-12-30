#include "SkaleEffectMdaImage.h"

#include <math.h>

namespace skale
{
    EffectMdaImage::EffectMdaImage(const Song::Effect& settings)
    {
        const auto width = 4.0f * settings.GetParam(1) - 2.0f;
        const auto skew = 2.0f * settings.GetParam(2);
        const auto depth = 4.0f * settings.GetParam(3) - 2.0f;
        const auto pan = 2.0f * settings.GetParam(4);
        auto gain = float(pow(10.0, 2.0 * settings.GetParam(5) - 1.0));

        const auto mode = uint32_t(settings.GetParam(0) * 3.9);
        if (mode == 0) // SM->LR
        {
            m_leftToLeft = gain * width * (2.0f - skew);
            m_rightToLeft = gain * depth * (2.0f - pan);
            m_leftToRight = -gain * width * skew;
            m_rightToRight = gain * depth * pan;
        }
        else if (mode == 1) // MS->LR
        {
            m_leftToLeft = gain * depth * (2.0f - pan);
            m_rightToLeft = gain * width * (2.0f - skew);
            m_leftToRight = gain * depth * pan;
            m_rightToRight = -gain * width * skew;
        }
        else if (mode == 2) // LR->LR
        {
            gain *= 0.5f;
            m_leftToLeft = gain * (depth * (2.0f - pan) + width * (2.0f - skew));
            m_rightToLeft = gain * (depth * (2.0f - pan) - width * (2.0f - skew));
            m_leftToRight = gain * (depth * pan - width * skew);
            m_rightToRight = gain * (depth * pan + width * skew);
        }
        else // LR->MS
        {
            gain *= 0.5f;
            m_leftToLeft = gain * (2.0f - pan) * (2.0f - skew);
            m_rightToLeft = gain * (2.0f - pan) * skew;
            m_leftToRight = -gain * pan * (2.0f - skew);
            m_rightToRight = gain * pan * skew;
        }
    }

    void EffectMdaImage::Process(Frame* frames, uint32_t numFrames)
    {
        for (auto* end = frames + numFrames; frames != end; frames++)
        {
            const auto input = *frames;
            frames->left = m_leftToLeft * input.left + m_rightToLeft * input.right;
            frames->right = m_leftToRight * input.left + m_rightToRight * input.right;
        }
    }
}
// namespace skale