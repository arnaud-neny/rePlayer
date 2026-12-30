#pragma once

#include "SkaleEffect.h"

#include <unordered_set>

namespace skale
{
    // Sequencer and mixer, reverse engineered from SkalePlayer.dll 0.81
    // - 44100hz stereo float
    // - the plugins are not supported, except the effects from SkaleEffect
    class Player
    {
    public:
        static Player* Create(const uint8_t* data, size_t size); // null if it's not a valid song
        Player* Clone() const { return new Player(*this); } // from the beginning of the first subsong, the song is shared

        const Song& GetSong() const { return *m_song; }
        std::vector<std::string> GetWarnings() const; // everything that can make the song sound different from the tracker

        // the first subsong is the song itself, the others are the sections it never reaches
        uint32_t GetNumSubsongs() const { return uint32_t(m_subsongs.size()); }
        void SetSubsong(uint32_t subsongIndex); // resets the playback
        uint32_t GetNumFrames(uint32_t subsongIndex) const; // until the end or the first loop, 0 if there is none

        // the rendering stops where the song ends or loops, so the next call returns 0 frame and the one after resumes the rendering
        uint32_t Render(Frame* frames, uint32_t numFrames);
        void Skip(uint32_t numFrames); // same as Render but without the mixer, so don't use both between two resets
        void Reset();

        // the command G switches the effects on and off in the tracker, but the original player ignores it; it can be changed while playing
        bool IsUsingEffectG() const { return m_isUsingEffectG; }
        void UseEffectG(bool isEnabled) { m_isUsingEffectG = isEnabled; }

        uint32_t GetTempo() const { return m_bpm; }
        uint32_t GetSpeed() const { return m_speed; }
        uint32_t GetOrder() const { return m_order; }
        uint32_t GetRow() const { return m_row; }

    private:
        // the tempo is only updated at the beginning of the block, so changing the size changes the output
        static constexpr uint32_t kNumBlockFrames = 1024;
        static constexpr uint32_t kNotLooping = ~0u;
        static constexpr uint32_t kMaxRows = 65536;
        static constexpr uint32_t kMaxScannedFrames = 3 * 3600 * kSampleRate; // for all the subsongs

        enum class Command : uint8_t
        {
            kNone = 0,
            kPortamentoUp,
            kPortamentoDown,
            kTonePortamento,
            kVibrato,
            kTonePortamentoVolumeSlide,
            kVibratoVolumeSlide,
            kTremolo,
            kVolumeSlide,
            kArpeggio,
            kRetrigger,
            kNoteCut,
            kNoteDelay
        };

        struct Oscillator
        {
            uint8_t param = 0;
            uint8_t position = 0;
            bool isNegative = false;

            void Reset() { position = 0; isNegative = false; }
            void Update();
            int32_t GetValue() const;
        };

        struct Channel
        {
            Voice* voice = nullptr;
            bool isStopping = false;

            Command command = Command::kNone;
            uint8_t param = 0;
            int8_t volumeSlide = 0; // from the volume column

            uint8_t arpeggioNote = 0;
            Cell delayedCell;

            // effects memory
            uint8_t portamentoUp = 0;
            uint8_t portamentoDown = 0;
            uint8_t tonePortamento = 0;
            uint8_t tonePortamentoNote = Cell::kNoNote;
            uint8_t volumeSlideParam = 0;
            uint8_t sampleOffset = 0;
            Oscillator vibrato;
            float vibratoPeriod = 0.0f;
            Oscillator tremolo;
            uint8_t tremoloVolume = 0;

            uint8_t loopRow = 0;
            int32_t loopCount = -1;
        };

        // the part of the instrument modified by the replay
        struct InstrumentState
        {
            bool isFilterEnabled = false;
            bool isMixed = false;
            float lfoPhase = 0.0f;
            uint32_t envelopes[Instrument::kNumEnvelopeTypes] = {};
            std::unique_ptr<Frame[]> frames;
        };

        struct Subsong
        {
            uint32_t order;
            uint32_t numFrames;
        };

    private:
        Player(std::unique_ptr<Song>&& song);
        Player(const Player& other);

        void SetTempo(uint32_t bpm);

        // Sequencer
        void FindSubsongs();
        uint32_t GetNumFramesToSkip(); // same timing as the mixer
        bool SkipFrames(uint32_t numFrames); // returns true when the song is ending or looping
        uint32_t GetNumFramesToTick(uint32_t numTickFrames, uint32_t maxFrames) const;
        bool Advance(uint32_t numTickFrames, uint32_t numFrames); // returns true when the song is ending or looping
        bool Tick(); // returns true when the song is ending or looping
        bool NextRow();
        bool VisitRow(bool isNewOrder, bool isEnding);
        bool SetOrder(uint32_t order);
        void ProcessRow();
        void ProcessVolumeColumn(Channel& channel, uint16_t volume);
        void ProcessEffect(Channel& channel, const Cell& cell, uint8_t effect, bool wasVibrato, bool wasTremolo);
        void ProcessExtendedEffect(Channel& channel, const Cell& cell);
        void ProcessTick();

        void TonePortamento(Channel& channel);
        void Vibrato(Channel& channel);
        void Tremolo(Channel& channel);
        void SlideVolume(Channel& channel, int32_t delta);
        void SlideVolume(Channel& channel, uint8_t param);

        // Notes
        bool Trigger(Channel& channel, const Cell& cell, bool isRestartingEnvelopes);
        void NoteOn(Channel& channel, uint32_t instrumentIndex, uint8_t note, uint8_t volume);
        void ReleaseVoice(Channel& channel);
        void StartEnvelopes(Voice& voice, uint32_t instrumentIndex, uint8_t pan, float cutoff, float resonance);
        float UpdateLfo(uint32_t instrumentIndex);

        // Mixer
        void RenderBlock();
        void Mix(Frame* frames, uint32_t numFrames);
        void MixEffects(Frame* frames, uint32_t numFrames, uint32_t mixedGroups);

    private:
        std::shared_ptr<const Song> m_song;
        InstrumentState m_instruments[kMaxInstruments];
        std::unique_ptr<Effect> m_effects[kMaxEffects];
        Effect* m_activeEffects[kMaxEffects]; // for the current mix
        bool m_areEffectsCreated; // only when they are needed by the mixer
        bool m_areEffectsEnabled[kMaxEffects]; // by the command G, always updated even when it's not used
        bool m_isUsingEffectG = true;

        Voice m_voices[kMaxChannels * 2];
        Voice* m_backgroundVoices[kMaxChannels];
        uint32_t m_backgroundVoiceIndex;
        bool m_isAudible[kMaxChannels * 2] = {}; // left channel of the voices, for the effects
        Channel m_channels[kMaxChannels];

        uint32_t m_bpm;
        uint32_t m_speed;
        float m_numTickFrames;
        float m_envelopeStep;

        uint32_t m_tickPosition;
        uint32_t m_tick;
        uint32_t m_row;
        uint32_t m_rowStep;
        uint32_t m_order;
        uint32_t m_patternDelay;

        bool m_isLoopingPattern;
        bool m_isJumping;
        bool m_isBreaking;
        uint8_t m_loopRow;
        uint8_t m_jumpOrder;
        uint8_t m_breakRow;

        std::unordered_set<uint64_t> m_visitedRows;

        std::vector<Subsong> m_subsongs;
        uint32_t m_firstOrder = 0;

        uint32_t m_random;

        uint32_t m_numSkippedFrames; // not enough to reach the next tick
        uint32_t m_numBlockTickFrames;
        uint32_t m_blockPosition;
        uint32_t m_blockLoopPosition;
        Frame m_block[kNumBlockFrames];
        Frame m_voiceFrames[kNumBlockFrames];
        Frame m_groupFrames[kMaxGroups][kNumBlockFrames];
        Frame m_effectFrames[kMaxEffects][kNumBlockFrames];
    };
}
// namespace skale