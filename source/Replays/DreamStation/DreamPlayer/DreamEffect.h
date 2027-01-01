#pragma once

#include "DreamSong.h"

namespace dream
{
    // one of the 3 effects of the mixer (each one has its own list)
    class Effect
    {
    public:
        enum class Type : uint8_t
        {
            kNone = 0,
            kDelay,
            kDelaySwapped,
            kDelaySurround,
            kDelayPingPong,
            kPhaser,
            kStereoPhaser,
            kFlanger,
            kStereoFlanger,
            kChorus,
            kStereoChorus,
            kDoubleChorus,
            kSmallReverb,
            kMediumReverb,
            kLargeReverb
        };

        struct Output
        {
            int32_t left = 0;
            int32_t right = 0;
        };

    public:
        void Init(const Song& song, uint32_t index);
        void Reset();
        bool IsInitialized() const { return m_isInitialized; }

        Output Process(int32_t left, int32_t right);

        static Type GetType(uint32_t index, uint32_t type);
        static const char* GetName(Type type);

    private:
        static constexpr uint32_t kBufferSize = 131072;
        static constexpr uint32_t kReverbSize = 4096;
        static constexpr uint32_t kMaxCombs = 6;
        static constexpr uint32_t kNumAllPasses = 3;
        static constexpr uint32_t kNumLowPasses = 4;

        struct Frame
        {
            int16_t left;
            int16_t right;
        };

        struct ReverbChannel
        {
            int32_t lowPasses[kNumLowPasses];
            int32_t combLowPasses[kMaxCombs];
            int32_t preDelay[kReverbSize];
            int32_t combs[kMaxCombs][kReverbSize];
            int32_t allPasses[kNumAllPasses][kReverbSize];
        };

    private:
        Output ProcessDelay(int32_t left, int32_t right);
        Output ProcessPhaser(int32_t left, int32_t right);
        Output ProcessFlanger(int32_t left, int32_t right);
        Output ProcessChorus(int32_t left, int32_t right);
        int32_t ProcessReverb(ReverbChannel& channel, int32_t input, bool isRight);

        template <int16_t Frame::*side>
        int32_t ReadInterpolated(uint32_t lfo, uint32_t offset, uint32_t mask) const;

    private:
        bool m_isInitialized = false;
        Type m_type = Type::kNone;
        uint32_t m_delay = 0;
        uint32_t m_lfoRate = 0;
        uint32_t m_lfoDepth = 0;
        int32_t m_feedback = 0;

        uint32_t m_position = 0;
        uint32_t m_lfo = 0;
        uint32_t m_lfo2 = 0;

        std::vector<Frame> m_buffer;
        std::vector<ReverbChannel> m_reverb; // left, right
    };
}
// namespace dream
