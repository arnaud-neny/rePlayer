#pragma once

#include <stddef.h>
#include <stdint.h>
#include <bit>
#include <memory>
#include <string>
#include <vector>

// Dream Station song (.dss), reverse engineered from DS1.exe
namespace dream
{
    static constexpr uint32_t kSampleRate = 44100;
    static constexpr uint32_t kNumTracks = 32; // there is one voice per track
    static constexpr uint32_t kNumChannels = 8; // of the mixer
    static constexpr uint32_t kNumEffects = 3;
    static constexpr uint32_t kNumInstruments = 100; // the first one is not used
    static constexpr uint32_t kMaxOrders = 200;
    static constexpr uint32_t kMaxPatterns = 100;
    static constexpr uint32_t kMaxSamples = 256;

    // same order as in the file
    enum Param : uint32_t
    {
        kOsc1Type = 0,
        kOsc1Tune,
        kOsc1PulseWidth,
        kOsc1PulseWidthModulation,
        kOsc1KeyTrack,
        kOsc2On,
        kOsc2Type,
        kOsc2Tune,
        kOsc2FineTune,
        kOsc2KeyTrack,
        kOsc2FmAmount,
        kOsc2Sync,
        kOsc2RingModulation,
        kOsc2Volume,
        kOsc3On,
        kOsc3Type,
        kOsc3Tune,
        kOsc3FineTune,
        kOsc3Volume,
        kUnused,
        kAmpAttack,
        kAmpDecay,
        kAmpSustain,
        kAmpRelease,
        kAmpGain,
        kFilterOn,
        kFilterType,
        kFilterCutoff,
        kFilterResonance,
        kFilterAttack,
        kFilterDecay,
        kFilterSustain,
        kFilterRelease,
        kFilterGain,
        kFilterKeyTrack,
        kLfoOn,
        kLfoDestination,
        kLfoWave,
        kLfoRate,
        kLfoDepth,
        kUserOn, // free envelope
        kUserAttack,
        kUserDecay,
        kUserSustain,
        kUserRelease,
        kUserGain,
        kUserDestination,
        kVibratoDelay,
        kVibratoDepth,
        kVibratoRate,
        kPortamento,
        kGateTime,
        kLegato,
        kDistortion,
        kMixerChannel, // 1 based
        kOsc1Sample,
        kOsc2Sample,
        kOsc3Sample,
        kOsc1Split, // 1 based, 0 to use the sample
        kOsc2Split,
        kOsc3Split,
        kNumParams
    };

    enum OscType : uint8_t
    {
        kOscNone = 0,
        kOscSine,
        kOscTriangle,
        kOscSaw,
        kOscPulse,
        kOscNoise,
        kOscSample,
        kNumOscTypes
    };

    enum Command : uint8_t
    {
        kCommandNone = 0,
        kCommandTranspose,
        kCommandInstrument,
        kCommandSlide,
        kCommandVibrato,
        kCommandVolume,
        kCommandVolumeUp,
        kCommandVolumeDown,
        kCommandPan,
        kCommandFilterCutoff,
        kCommandFilterGain,
        kCommandAmpGain,
        kCommandSend1,
        kCommandSend2,
        kCommandSampleOffset,
        kCommandRetrigger
    };

    struct Cell
    {
        static constexpr uint8_t kNumNotes = 108;
        static constexpr uint8_t kSlide = 128; // from there, it is a slide to the note, without retrigger
        static constexpr uint8_t kLastSlide = 235;
        static constexpr uint8_t kNoteKill = 252;
        static constexpr uint8_t kNoteOff = 253;
        static constexpr uint8_t kNoNote = 254;
        static constexpr uint8_t kPatternBreak = 255;

        uint8_t commands[2];
        uint8_t params[2];
        uint8_t note;
    };

    struct Sample
    {
        static constexpr uint32_t kNumGuards = 2; // for the interpolation

        std::string name;
        int32_t length = 0;
        int32_t loopStart = 0; // until the end of the sample
        std::vector<int16_t> data;
    };

    struct Automation
    {
        static constexpr uint32_t kTrackSize = 50944; // 256 values per order (2 per step)

        bool isEnabled = false;
        uint8_t instrument = 0;
        Param param = kNumParams;
        std::vector<uint8_t> track;
    };

    struct Song
    {
        static constexpr uint8_t kOrderJump = 254; // to the order from the transpose list
        static constexpr uint8_t kOrderEnd = 255;
        static constexpr uint32_t kNumAutomations = 10;
        static constexpr uint32_t kNumSplits = 32;
        static constexpr uint32_t kNumSplitKeys = 128;

        struct Effect
        {
            uint32_t type = 0;
            uint32_t params[3] = {};
        };

        struct Channel
        {
            int32_t volume = 0; // [0;56]
            int32_t pan = 0; // [-20;20]
            int32_t sends[2] = {}; // [0;40]
            int32_t mute = 0;
        };

        std::string title;
        std::string author;
        std::string comment;

        uint32_t tempo = 120;
        uint32_t numSteps = 64; // per pattern
        bool isTriplet = false; // 6 steps per beat instead of 4
        bool isDoubleSpeed = false;
        int32_t masterVolume = 0; // [0;56]
        bool isEffect1Chained = false; // effect 1 is sent to effect 2
        uint32_t effect1Send = 0;
        Effect effects[kNumEffects];
        Channel channels[kNumChannels];

        uint32_t numOrders = 0; // without what follows the end of the song
        uint8_t orders[kMaxOrders + 1]; // there is always an end
        uint8_t transposes[kMaxOrders + 1];
        std::vector<std::vector<uint8_t>> patterns;

        std::string instrumentNames[kNumInstruments];
        uint8_t instruments[kNumParams][kNumInstruments];

        uint8_t splitSamples[kNumSplits * kNumSplitKeys];
        int8_t splitTransposes[kNumSplits * kNumSplitKeys];
        std::vector<Sample> samples;

        bool isAutomated = false;
        Automation automations[kNumAutomations];

        static bool IsValid(const uint8_t* data, size_t size);
        bool Load(const uint8_t* data, size_t size);

        const uint8_t* GetPattern(uint32_t order) const { return orders[order] < patterns.size() ? patterns[orders[order]].data() : nullptr; }
        int32_t GetTranspose(uint32_t order) const;
        Cell GetCell(const uint8_t* pattern, uint32_t track, uint32_t step) const;
        uint8_t GetNextNote(const uint8_t* pattern, uint32_t track, uint32_t step) const { return pattern[(track * 4 + 3) * numSteps + step + 1]; }
        bool IsInstrumentUsed(uint32_t instrument) const { return isInstrumentUsed[instrument]; } // by the patterns
        bool IsTrackUsed(uint32_t track) const { return (usedTracks & (1u << track)) != 0; }
        uint32_t GetNumTracks() const { return 32 - std::countl_zero(usedTracks); } // without the empty tracks at the end

    private:
        void FindUsage();

    private:
        bool isInstrumentUsed[kNumInstruments] = {};
        uint32_t usedTracks = 0; // one bit per track
    };
}
// namespace dream
