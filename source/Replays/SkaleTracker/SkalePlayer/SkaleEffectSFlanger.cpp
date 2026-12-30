#include "SkaleEffectSFlanger.h"

#include <math.h>

namespace skale
{
    EffectSFlanger::EffectSFlanger(const Song::Effect& settings)
        : m_period(settings.GetParam(1, 0.02f) * (1.0f / 8820.0f))
        , m_feedback(settings.GetParam(3, 0.5f))
    {
        if (m_period != 0.0f)
            m_period = 1.0f / m_period;
        const auto delay = double(settings.GetParam(4, 0.5f)) * 352.8f + 1.0;
        m_depth = float(delay * settings.GetParam(2, 0.8f));
        m_delay = float(delay * 2.0);
    }

    float EffectSFlanger::ProcessValue(float input)
    {
        // the original reads at the beginning of the buffer when there is no frequency
        const auto position = m_period != 0.0f ? uint32_t(int64_t(double(m_position) - m_delay + GetLfo() * m_depth)) % kBufferSize : 0;
        const auto output = m_buffer[m_position] = Flush(m_buffer[position] * m_feedback + input);

        m_time++;
        m_position = (m_position + 1) % kBufferSize;
        return output;
    }

    double EffectSFlanger::GetLfo() const
    {
        // the first parameter is the waveform, but the original never uses the triangle
        return sin(double(m_time) * float(kPi2) / m_period);
    }
}
// namespace skale