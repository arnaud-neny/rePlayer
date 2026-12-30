#pragma once

#include "SkaleSong.h"

namespace skale
{
    struct Frame
    {
        float left;
        float right;
    };

    class Equalizer
    {
    public:
        void Setup(bool isEnabled, float gain, float frequency);
        void Disable() { m_isEnabled = false; }

        void Process(Frame* frames, uint32_t numFrames);

    private:
        struct State
        {
            float x[2];
            float y[2];

            float Process(const Equalizer& equalizer, float x0);
        };

    private:
        bool m_isEnabled = false;
        float m_a[3] = { 1.0f, 0.0f, 0.0f };
        float m_b[3] = { 1.0f, 0.0f, 0.0f };
        State m_states[2] = {};
    };

    class Filter
    {
    public:
        void Reset(uint32_t type);
        void Setup(float cutoff, float resonance);

        void Process(Frame* frames, uint32_t numFrames);

    private:
        enum Type : uint32_t
        {
            kNone = 0,
            kLowPass2Poles,
            kLowPass1,
            kLowPass2,
            kBandPass,
            kNotch,
            kLowPass3,
            kAllPass,
            kDcRemoval
        };

        struct State
        {
            float v[4];
        };

    private:
        template <typename Function>
        void Process(Frame* frames, uint32_t numFrames, Function&& function);

    private:
        uint32_t m_type = kNone;
        float m_coefs[5] = {};
        State m_states[2] = {};
    };

    struct EnvelopeState
    {
        const Envelope* envelope = nullptr;
        bool isEnabled = false;
        float position = 0.0f;
        int32_t value = 0;

        void Start(const Envelope& newEnvelope);
        void Update(float step, bool isReleased);
    };

    // one sample of the voice; an instrument can trigger up to 4 of them with the same note
    struct SubVoice
    {
        static constexpr uint32_t kNumRampFrames = 128;
        static constexpr uint32_t kNumKillFrames = 256;
        static constexpr uint32_t kFractionBits = 18;

        const Sample* sample = nullptr;
        Sample::LoopType loopType = Sample::kNoLoop;
        bool isBackward = false;
        int32_t position = 0;
        int32_t end = 0;
        uint32_t fraction = 0;
        uint32_t step = 0;

        double period = 0.0;
        int32_t note = 0;
        int8_t fineTune = 0;
        int8_t originalFineTune = 0;

        uint8_t pan = 0x80;
        uint8_t targetPan = 0x80;
        uint8_t basePan = 0x80;
        EnvelopeState panEnvelope;

        uint32_t numDelayFrames = 0;
        uint32_t numRampFrames = 0;
        uint32_t numKillFrames = 0;
        float gains[2] = {};
        float rampDeltas[2] = {};
        float killDeltas[2] = {};

        void Reset();
        void Start(const Sample& newSample, int32_t newNote, int8_t newFineTune);
        void Restart(bool& isActive);
        void Kill();

        void SetPeriod(double newPeriod);
        void SetNote(uint8_t newNote);
        void SetOffset(uint32_t offset);

        // returns true when the sub voice is fading out
        bool Render(Frame* frames, uint32_t numFrames, bool& isActive, bool isMixing);

    private:
        void UpdateStep();
        void Loop();
        template <bool isMixing>
        void RenderFrame(Frame* frame, int32_t nextFrame) const;
        template <bool isMixing>
        bool Render(Frame* frames, uint32_t numFrames, bool& isActive);
    };

    struct Voice
    {
        static constexpr uint32_t kMaxSubVoices = kMaxLayerSamples;
        static constexpr uint32_t kMaxFade = 0x10000;
        static constexpr uint8_t kNoInstrument = 0xff;

        SubVoice subVoices[kMaxSubVoices];
        uint32_t numSubVoices = 1;

        bool isActive = false;
        bool isFading = false; // when the last rendered block is part of the kill ramp
        bool isMuted = false;
        bool isRouted = false;
        bool isReleased = false;
        uint8_t instrument = kNoInstrument;
        uint8_t playingInstrument = kNoInstrument;
        uint8_t noteOffset = 0;
        uint8_t newNoteAction = 0;
        uint8_t groups = 0;

        float volumes[2] = { 1.0f, 1.0f };
        float sends[kMaxEffects] = {};
        uint8_t currentVolume = 0;
        uint8_t targetVolume = 0;
        int32_t channelVolume = 0;
        int32_t envelopeVolume = 0;
        int32_t fade = 0;
        uint32_t fadeSpeed = 0;

        EnvelopeState volumeEnvelope;
        EnvelopeState cutoffEnvelope;
        EnvelopeState resonanceEnvelope;

        bool isFilterEnabled = false;
        float cutoff = 0.0f;
        float resonance = 0.0f;
        Filter filter;
        Equalizer equalizer[kNumEqualizerBands];

        void Reset();
        void Kill(); // with a small ramp

        bool HasEnvelope() const { return volumeEnvelope.isEnabled && isActive; }
        uint8_t GetNote() const { return uint8_t(subVoices[0].note - noteOffset); }

        void SetNote(uint8_t note);
        void SetPeriod(double period);
        void SetOffset(uint32_t offset);
        void SetDelay(uint32_t numFrames);
        void SetPan(uint8_t pan); // new base for the envelopes
        void SetPan(SubVoice& subVoice, uint8_t pan);
        void SetChannelVolume(int32_t volume);

        void UpdateVolume();
        void UpdatePan(float step);
        void UpdateCutoff(float step);
        void UpdateResonance(float step);
        void UpdateEnvelopes(float step);
        void Update();

        // returns true if there is something to mix
        bool Render(Frame* frames, uint32_t numFrames);
        void ApplyEffects(Frame* frames, uint32_t numFrames);
    };
}
// namespace skale