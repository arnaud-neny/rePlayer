#pragma once

#include <stddef.h>
#include <stdint.h>
#include <memory>
#include <string>
#include <vector>

// Skale Tracker song (.skm), reverse engineered from SkalePlayer.dll 0.81
namespace skale
{
    static constexpr uint32_t kSampleRate = 44100;
    static constexpr uint32_t kMaxChannels = 64;
    static constexpr uint32_t kMaxOrders = 256;
    static constexpr uint32_t kMaxPatterns = 256;
    static constexpr uint32_t kMaxInstruments = 128;
    static constexpr uint32_t kMaxGroups = 4;
    static constexpr uint32_t kMaxEffects = 8;
    static constexpr uint32_t kMaxSends = 4;
    static constexpr uint32_t kMaxLayerSamples = 4;
    static constexpr uint32_t kNumEqualizerBands = 3;

    struct Cell
    {
        static constexpr uint8_t kNoNote = 0x80;
        static constexpr uint8_t kNoteOff = 0x81;
        static constexpr uint8_t kNumNotes = 0x60;
        static constexpr uint16_t kNoVolume = 0x81;

        uint8_t note = kNoNote;
        uint8_t instrument = 0; // 1 based
        uint16_t volume = kNoVolume; // [0;0x80] or 0x80xy for the volume column commands
        uint8_t effect = 0;
        uint8_t param = 0;
    };

    struct Pattern
    {
        uint32_t numRows = 64;
        std::vector<Cell> channels[kMaxChannels]; // rows after the last one are empty

        Cell GetCell(uint32_t channel, uint32_t row) const { return row < channels[channel].size() ? channels[channel][row] : Cell(); }
        bool HasNotes() const;
    };

    struct Envelope
    {
        static constexpr uint32_t kMaxPoints = 12;

        struct Point
        {
            uint16_t x;
            uint16_t y;
        } points[kMaxPoints] = {};
        uint8_t numPoints = 1;
        bool isEnabled = false;
        bool isSustainEnabled = false;
        bool isLoopEnabled = false;
        bool isTempoScaled = false;
        uint8_t sustain = 0;
        uint8_t loopStart = 0;
        uint8_t loopEnd = 0;
    };

    struct Sample
    {
        enum LoopType : uint8_t
        {
            kNoLoop = 0,
            kForwardLoop,
            kPingPongLoop
        };

        enum Format : uint8_t
        {
            kFloat = 1,
            k16Bits,
            k8Bits,
            kVorbis
        };

        // the interpolation reads around the current position, even at the boundaries
        static constexpr uint32_t kNumGuardsBefore = 2;
        static constexpr uint32_t kNumGuardsAfter = 6;

        std::string name;
        uint8_t volume = 0x80;
        uint8_t pan = 0x80;
        int8_t fineTune = 0;
        int8_t relativeNote = 0;
        LoopType loopType = kNoLoop;
        Format format = k16Bits; // in the file
        bool isStereo = false;
        bool isIncomplete = false; // some values are missing or can't be decoded
        // everything is in number of values, so twice the number of frames in stereo
        int32_t loopStart = 0;
        int32_t loopEnd = 0;
        int32_t numValues = 0;
        std::vector<float> values;

        const float* GetValues() const { return values.data() + kNumGuardsBefore; }
    };

    struct Instrument
    {
        static constexpr uint32_t kNumKeys = 128;
        static constexpr uint32_t kMaxSamples = 64;
        static constexpr uint32_t kNumEffects = 21;
        static constexpr uint32_t kNumEnvelopes = 8;

        enum EnvelopeType : uint32_t
        {
            kVolumeEnvelope = 0,
            kPanEnvelope,
            kCutoffEnvelope,
            kResonanceEnvelope,
            kNumEnvelopeTypes
        };

        enum LfoType : uint32_t
        {
            kLfoNone = 0,
            kLfoSine,
            kLfoSquare,
            kLfoRampUp,
            kLfoRampDown,
            kLfoRandom
        };

        struct Layer
        {
            uint8_t low;
            uint8_t high;
            uint8_t numSamples;
            uint8_t samples[kMaxLayerSamples];
        };

        struct Key
        {
            std::vector<Layer> layers;
            bool isFixed = false; // the note is ignored
        };

        std::string name;
        Key keys[kNumKeys];
        std::unique_ptr<Sample> samples[kMaxSamples];
        std::string synth; // path of the original plugin, not supported by the original player
        Envelope envelopes[kNumEnvelopeTypes][kNumEnvelopes];

        uint16_t fadeOut = 0;
        bool isMuted = false;
        bool isRouted = true;
        bool isMidi = false;
        uint8_t bus = 0;
        uint8_t newNoteAction = 0;
        uint8_t groups = 0; // mask
        float volume = 1.0f;
        float pan = 0.5f;
        int32_t transpose = 0;
        int32_t fineTune = 0;

        struct
        {
            bool isEnabled = false;
            float gain = 0.0f;
        } sends[kMaxEffects];

        uint8_t effects[kNumEffects] = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20 };

        struct
        {
            bool isEnabled = false;
            uint32_t type = 1;
            float cutoff = 5000.0f;
            float resonance = 0.5f;
            uint32_t lfoType = kLfoNone;
            float lfoDepth = 5000.0f;
            float lfoPeriod = 50.0f;
            float lfoPhase = 0.0f;
        } filter;

        struct
        {
            bool isEnabled = false;
            float gain = 0.0f;
            float frequency = 0.0f;
        } equalizer[kNumEqualizerBands];

        uint32_t GetNumSamples() const; // counted like the tracker: only the first 16, but with the ones without data
        const Layer* FindLayer(int32_t key, int32_t velocity) const;
        const Sample* FindSample(int32_t key, uint32_t index, int32_t velocity) const;
    };

    struct Song
    {
        // information, not used by the replay
        std::string title;
        std::string comments; // the lines are separated by carriage returns
        bool isTruncated = false;
        bool hasUnknownData = false; // probably from another version of the tracker
        bool hasMasterEffects = false; // not supported by the original player

        uint32_t bpm = 125;
        uint32_t speed = 6;
        uint32_t numChannels = 10;
        uint32_t numOrders = 1;
        uint32_t restart = 0;
        uint8_t orders[kMaxOrders] = {};
        float volume = 1.0f;

        struct Send
        {
            bool isEnabled = false;
            uint32_t effect = 0;
            float gain = 0.0f;
        };

        struct
        {
            bool isEnabled = false;
            uint8_t bus = 0;
            float volume = 1.0f;
            Send sends[kMaxSends];
        } groups[kMaxGroups];

        struct Effect
        {
            std::string path; // of the original plugin
            std::string name; // given by the user
            std::vector<float> params;
            bool isEnabled = false;
            bool isMuted = false;
            uint8_t bus = 0;
            float volume = 0.8f;
            float pan = 0.5f;
            Send sends[kMaxSends];

            float GetParam(size_t index, float defaultValue = 0.0f) const
            {
                const auto param = index < params.size() ? params[index] : defaultValue;
                return param > 1.0f ? 1.0f : param > 0.0f ? param : 0.0f;
            }
        } effects[kMaxEffects];

        struct Synth
        {
            uint32_t index;
            std::string path; // of the original plugin
            std::string name; // given by the user
            float volume;
            float pan;
        };
        std::vector<Synth> synths; // not supported by the original player

        std::unique_ptr<Pattern> patterns[kMaxPatterns];
        std::unique_ptr<Instrument> instruments[kMaxInstruments];

        uint32_t GetNumInstruments() const;
        uint32_t GetNumSamples() const;
        uint32_t GetNumEffects() const;
        const Instrument* GetInstrument(uint32_t index) const { return index < kMaxInstruments ? instruments[index].get() : nullptr; }

        static bool IsValid(const uint8_t* data, size_t size); // only check the header
        static std::unique_ptr<Song> Load(const uint8_t* data, size_t size);
    };
}
// namespace skale