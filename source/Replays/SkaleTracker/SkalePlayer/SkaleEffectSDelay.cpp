#include "SkaleEffectSDelay.h"

#include <algorithm>

namespace skale
{
    EffectSDelay::EffectSDelay(const Song::Effect& settings)
        : m_last(uint32_t(std::max(settings.GetParam(0, 1.0f) * 22050.0 - 1.0, 0.0)))
        , m_feedback(settings.GetParam(1, 0.75f))
    {}

    float EffectSDelay::ProcessValue(float input)
    {
        const auto output = m_buffer[m_position] = Flush(m_buffer[m_position] * m_feedback + input);
        m_position = m_position < m_last ? m_position + 1 : 0;
        return output;
    }
}
// namespace skale