#pragma once

#include <Replay.inl.h>
#include <Audio/Surround.h>

#include "mgb/mgb.h"

namespace rePlayer
{
    class ReplayGameBoyTracker : public Replay
    {
    public:
        static bool Init(SharedContexts* ctx, Window& window);

        static Replay* Load(io::Stream* stream, CommandBuffer metadata);

        static bool DisplaySettings();

        struct Settings : public Command<Settings, eReplay::GameBoyTracker>
        {
            union
            {
                uint32_t value = 0;
                struct
                {
                    uint32_t overrideStereoSeparation : 1;
                    uint32_t overrideSurround : 1;
                    uint32_t stereoSeparation : 7;
                    uint32_t surround : 1;
                    uint32_t overridePanning : 1;
                    uint32_t panning : 1;
                    uint32_t overrideNoiseLength : 1;
                    uint32_t noiseLength : 1;
                };
            };

            static void Edit(ReplayMetadataContext& context);
        };

    public:
        ~ReplayGameBoyTracker() override;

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
        static constexpr uint32_t kSampleRate = 48000;

    private:
        ReplayGameBoyTracker(mgb_module* module);

    private:
        Surround m_surround;

        mgb_module* m_module;
        mgb_player* m_players[2];

        Properties m_properties;

        uint32_t m_stereoSeparation = 100;
        static int32_t ms_stereoSeparation;
        static int32_t ms_surround;
        static int32_t ms_panning;
        static int32_t ms_noiseLength;
        static int32_t ms_patterns;
    };
}
// namespace rePlayer