#pragma once

#include <Replay.inl.h>

namespace sointu
{
    class Player;
}
// namespace sointu

namespace rePlayer
{
    class ReplaySointu : public Replay
    {
    public:
        static bool Init(SharedContexts* ctx, Window& window);

        static Replay* Load(io::Stream* stream, CommandBuffer metadata);

        static bool DisplaySettings();

    public:
        ~ReplaySointu() override;

        uint32_t GetSampleRate() const override { return kSampleRate; }
        bool IsSeekable() const override { return true; }

        uint32_t Render(StereoSample* output, uint32_t numSamples) override;
        uint32_t Seek(uint32_t timeInMs) override;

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
        ReplaySointu(sointu::Player* player, eExtension extension);

        std::string GetComments() const;

        static std::string GetNoteName(uint8_t note);

    private:
        sointu::Player* m_player;
        sointu::Player* m_visuals; // synchronized with what is heard, for the properties and the patterns

        Properties m_properties;

        static int32_t ms_patterns;
    };
}
// namespace rePlayer
