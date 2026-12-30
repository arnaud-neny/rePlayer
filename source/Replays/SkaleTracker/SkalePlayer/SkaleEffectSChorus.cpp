#include "SkaleEffectSChorus.h"

#include <math.h>

namespace skale
{
    EffectSChorus::EffectSChorus(const Song::Effect& settings)
        : m_isSine(settings.GetParam(0, 1.0f) < 0.5f)
        , m_period(settings.GetParam(1, 0.02f) * (1.0f / 8820.0f))
        , m_gain(settings.GetParam(3, 1.0f))
    {
        if (m_period != 0.0f)
            m_period = 1.0f / m_period;
        const auto delay = double(settings.GetParam(4, 1.0f)) * 352.8f + 1.0;
        m_depth = float(delay * settings.GetParam(2, 0.5f));
        m_delay = float(delay * 2.0);
    }

    float EffectSChorus::ProcessValue(float input)
    {
        m_buffer[m_position] = m_gain * input;

        // the original reads at the beginning of the buffer when there is no frequency
        const auto position = m_period != 0.0f ? uint32_t(int64_t(double(m_position) - m_delay + GetLfo() * m_depth)) % kBufferSize : 0;
        const auto output = m_buffer[position] + input;

        m_time++;
        m_position = (m_position + 1) % kBufferSize;
        return output;
    }

    double EffectSChorus::GetLfo() const
    {
        if (m_isSine)
            return sin(double(m_time) * float(kPi2) / m_period);

        // the triangle is asymmetric
        const auto numPeriods = double(m_time) / m_period;
        const auto x = (numPeriods - floor(numPeriods)) * m_period;
        const auto half = m_period * 0.5;
        const auto peak = m_period * 0.125;
        if (x < peak)
            return x / peak;
        if (x < half)
            return 1.0 - (x - peak) / (half - peak);
        if (x < m_period - peak)
            return -(x - half) / (half - peak);
        return (x - (m_period - peak)) / peak - 1.0;
    }
}
// namespace skale