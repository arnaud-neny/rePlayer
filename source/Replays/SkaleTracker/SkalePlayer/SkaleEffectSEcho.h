#pragma once

#include "SkaleEffect.h"

namespace skale
{
    // SEcho.dll by Sergio Fernandez Albacete
    // the original player never sends the parameters of the song to this effect, so it always plays with the default ones; here, they are used
    class EffectSEcho : public EffectInterleaved
    {
    public:
        EffectSEcho(const Song::Effect& settings);

    private:
        static constexpr uint32_t kBufferSize = 131072;

    private:
        // the shortest delay is -1, which is the oldest value of the buffer
        static uint32_t GetDelay(float delay);

        float ProcessValue(float input) override;

    private:
        const uint32_t m_delays[2];
        const float m_gains[2];

        uint32_t m_position = 0;
        float m_buffer[kBufferSize] = {};
    };
}
// namespace skale