#pragma once

#include <Replay.inl.h>
#include <Audio/AudioTypes.h>

namespace skale
{
    class Player;
}
// namespace skale

namespace rePlayer
{
    class ReplaySkaleTracker : public Replay
    {
    public:
        static bool Init(SharedContexts* ctx, Window& window);

        static Replay* Load(io::Stream* stream, CommandBuffer metadata);

        static bool DisplaySettings();

        struct Settings : public Command<Settings, eReplay::SkaleTracker>
        {
            union
            {
                uint32_t value = 0;
                struct
                {
                    uint32_t overrideUseEffectG : 1;
                    uint32_t useEffectG : 1;
                };
            };

            bool IsValid() const { return numEntries == sizeof(value) / sizeof(uint32_t); } // it was the duration of the song in the previous versions

            static void Edit(ReplayMetadataContext& context);
        };

    public:
        ~ReplaySkaleTracker() override;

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
        ReplaySkaleTracker(skale::Player* player);

        std::string GetComments() const;
        void UpdateWarnings();

        static std::string GetNoteName(uint32_t note);
        static Patterns::ColorIndex GetEffectColor(uint8_t effect, uint8_t param);

    private:
        skale::Player* m_player;
        skale::Player* m_visuals; // synchronized with what is heard, for the properties and the patterns

        std::string m_warnings;
        Properties m_properties;

        static int32_t ms_useEffectG;
        static int32_t ms_patterns;
    };
}
// namespace rePlayer