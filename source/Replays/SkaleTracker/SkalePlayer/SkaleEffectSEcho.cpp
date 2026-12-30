#include "SkaleEffectSEcho.h"

namespace skale
{
    EffectSEcho::EffectSEcho(const Song::Effect& settings)
        : m_delays{ GetDelay(settings.GetParam(0, 0.1f)), GetDelay(settings.GetParam(1, 0.2f)) }
        , m_gains{ settings.GetParam(2, 0.5f), settings.GetParam(2, 0.5f) * settings.GetParam(2, 0.5f) }
    {}

    uint32_t EffectSEcho::GetDelay(float delay)
    {
        return uint32_t(int32_t(double(delay) * kBufferSize - 1.0));
    }

    float EffectSEcho::ProcessValue(float input)
    {
        m_buffer[m_position] = input;
        const auto first = double(m_buffer[(m_position - m_delays[0]) % kBufferSize]) * m_gains[0];
        const auto second = double(m_buffer[(m_position - m_delays[1]) % kBufferSize]) * m_gains[1];
        m_position = (m_position + 1) % kBufferSize;
        return float(first + second + input);
    }
}
// namespace skale