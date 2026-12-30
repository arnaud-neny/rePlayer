#pragma once

#include "SkaleEffect.h"

namespace skale
{
    // mda ThruZero.dll by Paul Kellett (Maxim Digital Audio)
    class EffectMdaThruZero : public Effect
    {
    public:
        EffectMdaThruZero(const Song::Effect& settings);

        void Process(Frame* frames, uint32_t numFrames) override;

    private:
        static constexpr uint32_t kBufferSize = 1500;

        const float m_depth;
        const float m_wet;
        const float m_dry;
        const float m_feedback;
        float m_phaseStep = 0.0f;

        float m_phase = 0.0f;
        uint32_t m_position = 0;
        Frame m_delayed = {};
        Frame m_buffer[kBufferSize] = {};
    };
}
// namespace skale