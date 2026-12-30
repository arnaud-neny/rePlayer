#pragma once

#include "SkaleVoice.h"

namespace skale
{
    // Portable versions of the plugins distributed with Skale Tracker, reverse engineered from the original dlls (one file per dll)
    class Effect
    {
    public:
        virtual ~Effect() = default;

        virtual void Process(Frame* frames, uint32_t numFrames) = 0;

        static std::unique_ptr<Effect> Create(const Song::Effect& settings); // null if the plugin is unknown

    protected:
        static constexpr double kPi2 = 6.283185307179586;

    protected:
        // the denormals are slow and useless, and a feedback out of control must not poison the output forever
        static float Flush(float value)
        {
            const auto level = value < 0.0f ? -value : value;
            return level >= 1.0e-15f && level < 1.0e15f ? value : 0.0f;
        }
    };

    // The effects of Skale Tracker don't know about stereo: they process the interleaved values one by one
    class EffectInterleaved : public Effect
    {
    public:
        void Process(Frame* frames, uint32_t numFrames) override;

    private:
        virtual float ProcessValue(float input) = 0;
    };
}
// namespace skale