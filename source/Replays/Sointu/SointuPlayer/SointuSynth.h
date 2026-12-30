#pragma once

#include "SointuSong.h"

#include <limits>

namespace sointu
{
    struct Frame
    {
        float left;
        float right;
    };

    // Virtual analog synthesizer, ported from the go synth of sointu (vm/go_synth.go and vm/bytecode.go, b99036c)
    // - 44100hz stereo float
    // - all the active units of all the voices are always processed, in the order of the patch
    class Synth
    {
    public:
        // null if the patch is not valid
        // with isTimingOnly, only the instruments having an influence on the speed are processed, so the output is meaningless
        static std::unique_ptr<Synth> Create(const Song& song, bool isTimingOnly);

        void Reset();

        void Trigger(uint32_t voice, uint8_t note);
        void Release(uint32_t voice);

        int32_t Render(Frame& frame); // returns the elapsed time, always 1 without speed modulation
        void Skip(uint32_t numFrames); // only the envelopes and the oscillators are updated, without their modulation

        bool IsSpeedModulated() const { return m_isSpeedModulated; }
        bool IsMissingSamples() const; // gm.dls is required by the sample oscillators

    private:
        static constexpr uint32_t kMaxUnits = 63; // per instrument
        static constexpr uint32_t kMaxParams = 6;
        static constexpr uint32_t kNumPorts = 8;
        static constexpr uint32_t kSustainPort = 2; // of the envelope
        static constexpr uint32_t kFrequencyPort = 6; // of the oscillator
        static constexpr uint32_t kDelayTimePort = 4; // of the delay
        static constexpr uint32_t kNumOutputs = 8; // main and 3 auxiliaries in stereo
        static constexpr uint32_t kNumStackGuards = 4; // a valid patch can read a few values under the stack
        static constexpr uint32_t kSleepPeriod = 64; // in frames
        static constexpr uint32_t kMaxDelayFrames = 65536;
        static constexpr uint32_t kMaxDelayLines = 127; // per channel and unit
        static constexpr size_t kMaxDelayBuffer = 64 * 1024 * 1024;

        enum class Opcode : uint8_t
        {
            kAdd,
            kAddPop,
            kAux,
            kBellEq,
            kClip,
            kCompressor,
            kCrush,
            kDbGain,
            kDelay,
            kDistort,
            kEnvelope,
            kFilter,
            kGain,
            kHold,
            kIn,
            kInvGain,
            kLoadNote,
            kLoadValue,
            kMul,
            kMulPop,
            kNoise,
            kOscillator,
            kOut,
            kOutAux,
            kPan,
            kPop,
            kPush,
            kReceive,
            kSend,
            kSpeed,
            kSync,
            kExchange
        };

        // states of the envelope
        static constexpr float kEnvelopeAttack = 0.0f;
        static constexpr float kEnvelopeDecay = 1.0f;
        static constexpr float kEnvelopeRelease = 3.0f;

        enum class Oscillator : uint8_t
        {
            kSine = 0,
            kTrisaw,
            kPulse,
            kGate,
            kSample
        };

        struct UnitType
        {
            const char* name;
            Opcode opcode;
            const char* params[kMaxParams]; // the ones with a port
        };

        struct StackUse
        {
            uint32_t numInputs; // values which must be on the stack
            int32_t change;
        };

        // result of an expensive function, most of the parameters are never modulated
        struct Cache
        {
            double input = std::numeric_limits<double>::quiet_NaN();
            double output = 0.0;
        };

        struct Op
        {
            Opcode opcode;
            uint8_t numChannels = 1;
            uint8_t numParams = 0;
            uint8_t values[kMaxParams] = {};

            // oscillator
            Oscillator oscillator = Oscillator::kSine;
            bool isLfo = false;
            uint8_t unison = 0;
            uint32_t sampleStart = 0;
            uint32_t loopStart = 0;
            uint32_t loopLength = 1;
            // filter
            int8_t lowpass = 0;
            int8_t bandpass = 0;
            int8_t highpass = 0;
            // aux and in
            uint8_t channel = 0;
            // send
            bool isPopping = false;
            uint8_t port = 0;
            int32_t targetId = 0;
            int32_t targetVoice = -1; // same voice if there is none
            // delay
            bool isNoteTracking = false;
            std::vector<uint16_t> delayTimes; // for all the channels
        };

        // an unit of a voice, with everything needed by most of the units in the first cache lines
        struct Node
        {
            float params[kNumPorts] = {}; // without the modulation
            float ports[kNumPorts] = {}; // modulation of the parameters
            uint32_t portMasks[kNumPorts] = {}; // ports not automatically cleared as they aren't parameters
            float state[8] = {};
            const Op* op;
            Node* target = nullptr; // send
            uint32_t voice;
            uint32_t delayLine = 0; // first one
            uint8_t modulatedPorts = 0; // mask of the ports used by the sends
            Cache caches[8];
        };

        struct Voice
        {
            uint8_t note = 0;
            bool isSustained = false;
            uint32_t firstNode = 0;
            uint32_t numNodes = 0;
            uint32_t numRandoms = 0; // per frame
            bool canSleep = false; // the voice is silent as soon as its envelopes are
            bool isSleeping = false;
        };

        struct DelayLine
        {
            float* buffer = nullptr;
            uint32_t mask = 0;
            float time = 0.0f;
            float dampState = 0.0f;
            float dcIn = 0.0f;
            float dcFilterState = 0.0f;
        };

        struct Samples;

    private:
        Synth() = default;
        Synth(const Synth&) = delete;
        Synth& operator=(const Synth&) = delete;

        // Compiler
        static const UnitType* FindUnitType(const std::string& name);
        static StackUse GetStackUse(const Op& op);
        static std::vector<bool> GetTimingInstruments(const Song& song);
        bool CompileInstrument(const Song& song, uint32_t instrumentIndex, std::map<int32_t, uint32_t>& ids);
        bool CompileUnit(const Song& song, uint32_t instrumentIndex, const Unit& unit);
        void CompileSend(const Song& song, uint32_t instrumentIndex, const Unit& unit, const Op& op);
        bool CreateStack();
        bool CanSleep(const Voice& voice) const;
        bool CreateDelayLines();

        // Units
        bool IsSilent(const Voice& voice) const;
        float* RenderVoice(Voice& voice, float* stack, int32_t& elapsedTime);
        float* RenderOscillator(Node& node, float* params, float* stack);
        void RenderDelay(Node& node, const float* params, float* stack);
        double GetOscillatorFrequency(Node& node, uint32_t index, float transpose, float detune) const;
        float Random();

        static float ShapeWave(float value, float amount);
        static float MapNonLinear(Cache& cache, float value);

        static const Samples& GetSamples();

    private:
        std::vector<std::vector<Op>> m_ops; // per instrument
        std::vector<Node> m_nodes;
        std::vector<DelayLine> m_delayLines;
        std::vector<float> m_delayBuffer;
        std::vector<float> m_stack;
        Voice m_voices[kMaxVoices];

        const Samples* m_samples = nullptr;
        bool m_isSpeedModulated = false;

        float m_outputs[kNumOutputs + 1] = {}; // one more for a stereo access to the last one
        uint32_t m_random = 1;
        uint32_t m_time = 0;
    };
}
// namespace sointu
