#pragma once

#include <Replay.inl.h>
#include <Audio/AudioTypes.h>

#include <atomic>

namespace dream
{
    class Player;
}
// namespace dream

namespace rePlayer
{
    class ReplayDreamStation : public Replay
    {
    public:
        static bool Init(SharedContexts* ctx, Window& window);

        static Replay* Load(io::Stream* stream, CommandBuffer metadata);

        static bool DisplaySettings();

        struct Settings : public Command<Settings, eReplay::DreamStation>
        {
            union
            {
                uint32_t value = 0;
                struct
                {
                    uint32_t overrideBassBoost : 1;
                    uint32_t bassBoost : 1;
                    uint32_t overrideTrebleLimiter : 1;
                    uint32_t trebleLimiter : 1;
                    uint32_t overrideLateBlockFix : 1;
                    uint32_t lateBlockFix : 1;
                };
            };

            static void Edit(ReplayMetadataContext& context);
        };

    public:
        ~ReplayDreamStation() override;

        uint32_t GetSampleRate() const override { return kSampleRate; }
        bool IsSeekable() const override { return false; }

        uint32_t Render(StereoSample* output, uint32_t numSamples) override;

        void ResetPlayback() override;

        void ApplySettings(const CommandBuffer metadata) override;
        void SetSubsong(uint32_t subsongIndex) override;

        uint32_t GetDurationMs() const override;
        uint32_t GetNumSubsongs() const override;
        std::string GetExtraInfo() const override;
        std::string GetInfo() const override;
        const Properties& BuildProperties() override;

        Patterns UpdatePatterns(uint32_t numSamples, uint32_t numLines, uint32_t charWidth, uint32_t spaceWidth, Patterns::Flags flags) override;

    private:
        static constexpr uint32_t kSampleRate = 44100;

    private:
        ReplayDreamStation(dream::Player* player);

        void SkipVisuals(uint32_t numSamples);
        uint32_t GetMainTrack() const;

        static std::string GetNoteName(uint32_t note);
        static Patterns::ColorIndex GetCommandColor(uint8_t command);

    private:
        dream::Player* m_player;
        dream::Player* m_visuals; // synchronized with what is heard, for the properties and the patterns

        // to restart the visuals with the song
        uint64_t m_numRenderedSamples = 0;
        uint64_t m_numVisualSamples = 0;
        std::atomic<uint64_t> m_restartPosition = 0;

        Properties m_properties;

        static int32_t ms_bassBoost;
        static int32_t ms_trebleLimiter;
        static int32_t ms_lateBlockFix;
        static int32_t ms_patterns;
    };
}
// namespace rePlayer
