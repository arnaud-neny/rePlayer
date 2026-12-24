#pragma once

#include <Replay.h>
#include <Audio/AudioTypes.h>

#include <mvx.h>

namespace rePlayer
{
    class ReplayMVX : public Replay
    {
    public:
        static Replay* Load(io::Stream* stream, CommandBuffer metadata);

    public:
        ~ReplayMVX() override;

        uint32_t GetSampleRate() const override { return MVX_SAMPLERATE; }
        bool IsSeekable() const override { return false; }

        uint32_t Render(StereoSample* output, uint32_t numSamples) override;

        void ResetPlayback() override;

        void ApplySettings(const CommandBuffer metadata) override;
        void SetSubsong(uint32_t subsongIndex) override;

        uint32_t GetDurationMs() const override;
        uint32_t GetNumSubsongs() const override;
        std::string GetExtraInfo() const override;
        std::string GetInfo() const override;

    private:
        ReplayMVX(mvxInstance* instance, io::Stream* stream);

    private:
        SmartPtr<io::Stream> m_stream;
        mvxInstance* m_instance;

        enum class State
        {
            IsPlaying,
            HasEnded,
            IsEndingAgain
        } m_state = State::IsPlaying;
        int32_t m_extraSamples = 0;
        uint32_t m_numSamples = 0;
    };
}
// namespace rePlayer