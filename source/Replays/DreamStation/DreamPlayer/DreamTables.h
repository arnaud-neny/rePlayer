#pragma once

#include <stdint.h>
#include <vector>

namespace dream
{
    // Everything is precalculated by the tracker when it starts
    // - a pitch is a note * 256
    // - a level is an unsigned 32 bits fixed point
    struct Tables
    {
        static constexpr uint32_t kWaveSize = 8192;
        static constexpr uint32_t kNumPitches = 45056;
        static constexpr int32_t kMaxPitch = 38912;
        static constexpr uint32_t kNumCutoffs = 8192;
        static constexpr int32_t kMaxCutoff = 8190;
        static constexpr uint32_t kNumResonances = 32;
        static constexpr uint32_t kLfoSize = 1024;
        static constexpr uint32_t kNumLfoWaves = 3;
        static constexpr uint32_t kEnvelopeSize = 2048;
        static constexpr uint32_t kNumGains = 32;
        static constexpr uint32_t kNumRates = 81;
        static constexpr uint32_t kNumVolumes = 57;
        static constexpr uint32_t kNumPans = 41;
        static constexpr uint32_t kLimiterSize = 16384;

        struct Coefficients
        {
            int32_t a;
            int32_t b;
            int32_t c;
        };

        // oscillators
        int32_t sine[kWaveSize];
        int32_t loudSine[kWaveSize];
        int32_t triangle[kWaveSize];
        int32_t lfo[kNumLfoWaves * kLfoSize]; // sine, saw, square

        // oscillators by pitch
        std::vector<int32_t> steps;
        std::vector<int32_t> sawFeedbacks;
        std::vector<int32_t> sawOffsets;
        std::vector<int32_t> pulseFeedbacks;
        std::vector<int32_t> squareSteps;
        std::vector<int32_t> squareWarps;
        std::vector<int32_t> fmDepths;
        std::vector<int32_t> triangleGains; // the triangle turns into a sine with the high pitches
        std::vector<int32_t> triangleSineGains;
        std::vector<uint32_t> sampleSteps;
        std::vector<uint32_t> sampleStepFractions;

        // filters by resonance and cutoff
        std::vector<Coefficients> filter12;
        std::vector<Coefficients> filter24;
        int32_t highPassGains[kNumResonances];

        // envelopes by gain and position
        std::vector<uint32_t> expAttacks;
        std::vector<uint32_t> expDecays;
        std::vector<uint32_t> linearAttacks;
        std::vector<uint32_t> linearDecays;
        uint32_t attackRates[kNumRates];
        uint32_t decayRates[kNumRates];
        uint32_t sustains[kNumRates];

        // mixer
        int32_t masterVolumes[2][kNumVolumes]; // without/with the bass & treble boost
        int32_t channelVolumes[kNumVolumes];
        int32_t sends[kNumPans];
        int32_t pans[kNumPans];
        uint32_t limiter[kLimiterSize];

        static const Tables& Get();

    private:
        Tables();

        void BuildOscillators();
        void BuildFilters();
        void BuildEnvelopes();
        void BuildMixer();
    };
}
// namespace dream
