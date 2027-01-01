#pragma once

#include "DreamEffect.h"
#include "DreamVoice.h"

namespace dream
{
    struct Frame
    {
        float left;
        float right;
    };

    class Player
    {
    public:
        static Player* Create(const uint8_t* data, size_t size);
        Player* Clone() const;

        // the rendering stops where the song ends or loops, so the next call returns 0 frame and the one after resumes the rendering
        uint32_t Render(Frame* frames, uint32_t numFrames);
        // move without rendering (only the sequencer is updated)
        void Skip(uint32_t numFrames);
        void Reset();

        // until the end or the loop
        uint64_t GetNumFrames() const;

        const Song& GetSong() const { return *m_song; }
        uint32_t GetOrder(uint32_t track) const { return m_tracks[track].order; }
        uint32_t GetStep(uint32_t track) const { return m_tracks[track].currentStep; }
        const uint8_t* GetPattern(uint32_t track) const { return m_tracks[track].pattern; }
        bool IsPlaying(uint32_t track) const { return m_tracks[track].isPlaying; }

        // the song is over (it doesn't loop), so it will restart after the next empty rendering
        bool HasEnded() const { return m_hasEnded; }

        void EnableBassBoost(bool isEnabled);
        void EnableTrebleLimiter(bool isEnabled) { m_isTrebleLimited = isEnabled; }
        // the original mixer can play some samples one block too late
        void EnableLateBlockFix(bool isEnabled) { m_isLateBlockFixed = isEnabled; }

    private:
        // in the tracker, the size of this block is the latency of the mixer commands
        static constexpr uint32_t kNumBlockFrames = 32;
        static constexpr uint32_t kNumQuads = kNumBlockFrames / Voice::kQuad;
        static constexpr uint32_t kNotEnding = ~0u;

        struct Track
        {
            const uint8_t* pattern = nullptr;
            uint32_t order = 0;
            uint32_t step = 0; // next one
            uint32_t currentStep = 0;
            int32_t transpose = 0;
            int32_t countdown = 0;
            uint32_t tick = 0; // there are 2 ticks per step
            bool isPlaying = true;
            bool isLooping = false;
        };

        struct Channel
        {
            int32_t gain;
            int32_t pan;
            int32_t sends[2];
        };

        // bass & treble boost, and treble limiter
        struct MasterChannel
        {
            int32_t boost[5] = {};
            int32_t input = 0;
            int32_t lowPass[4] = {};
            int32_t peak = 0;
            int32_t reduction = 0;
        };

    private:
        Player(std::shared_ptr<const Song> song);

        void Tick(uint32_t trackIndex);
        bool UpdateStep(uint32_t trackIndex);
        void ExecuteCommand(uint32_t trackIndex, uint8_t command, uint8_t param);
        void Automate(const Track& track);
        // check if the song has ended or looped
        bool IsEnding() const;

        void RenderBlock();
        void Mix(int32_t (*inputs)[Voice::kQuad], Frame* frames);
        int32_t ProcessMaster(MasterChannel& channel, int32_t value) const;
        Channel GetTarget(const Song::Channel& channel) const;
        int32_t GetMasterTarget() const;

    private:
        std::shared_ptr<const Song> m_song;

        // sequencer
        int32_t m_tickLength;
        Track m_tracks[kNumTracks];
        Voice m_voices[kNumTracks];
        Offsets m_offsets;
        Song::Channel m_channels[kNumChannels]; // modified by the commands
        bool m_isStopped = false;

        // mixer
        int32_t m_inputs[kNumQuads][kNumChannels][Voice::kQuad];
        Channel m_mixerChannels[kNumChannels];
        int32_t m_masterGain;
        Effect m_effects[kNumEffects];
        MasterChannel m_master[2];
        bool m_isBassBoosted = false;
        bool m_isTrebleLimited = false;
        bool m_isLateBlockFixed = false;

        // output
        Frame m_block[kNumBlockFrames];
        uint32_t m_blockPosition;
        uint32_t m_blockEnd;
        uint32_t m_numSilentFrames; // since the end of the song
        uint32_t m_numTailFrames;
        bool m_hasEnded; // the voices and the effects are fading out
    };
}
// namespace dream
