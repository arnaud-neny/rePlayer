#pragma once

#include "SkaleEffect.h"

namespace skale
{
    // mda Image.dll by Paul Kellett (Maxim Digital Audio)
    class EffectMdaImage : public Effect
    {
    public:
        EffectMdaImage(const Song::Effect& settings);

        void Process(Frame* frames, uint32_t numFrames) override;

    private:
        float m_leftToLeft;
        float m_rightToLeft;
        float m_leftToRight;
        float m_rightToRight;
    };
}
// namespace skale