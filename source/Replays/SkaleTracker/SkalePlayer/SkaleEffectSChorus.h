#pragma once

#include "SkaleEffect.h"

namespace skale
{
    // SChorus.dll by Sergio Fernandez Albacete
    // the original player never sends the parameters of the song to this effect, so it always plays with the default ones; here, they are used
    class EffectSChorus : public EffectInterleaved
    {
    public:
        EffectSChorus(const Song::Effect& settings);

    private:
        static constexpr uint32_t kBufferSize = 65536;

    private:
        float ProcessValue(float input) override;

        double GetLfo() const;

    private:
        const bool m_isSine;
        float m_period; // in number of values
        const float m_gain;
        float m_depth;
        float m_delay;

        uint32_t m_time = 0;
        uint32_t m_position = 0;
        float m_buffer[kBufferSize] = {};
    };
}
// namespace skale