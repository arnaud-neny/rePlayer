#pragma once

#include "SkaleEffect.h"

namespace skale
{
    // SDelay.dll by Sergio Fernandez Albacete
    // the original player never sends the parameters of the song to this effect, so it always plays with the default ones; here, they are used
    class EffectSDelay : public EffectInterleaved
    {
    public:
        EffectSDelay(const Song::Effect& settings);

    private:
        float ProcessValue(float input) override;

    private:
        const uint32_t m_last;
        const float m_feedback;

        uint32_t m_position = 0;
        float m_buffer[22050] = {};
    };
}
// namespace skale