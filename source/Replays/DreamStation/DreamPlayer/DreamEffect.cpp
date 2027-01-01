#include "DreamEffect.h"
#include "DreamMath.h"

#include <algorithm>
#include <iterator>
#include <string.h>

namespace dream
{
    namespace
    {
        int16_t ToInt16(int32_t value)
        {
            return int16_t(std::clamp(value, -32768, 32767));
        }

        uint32_t Abs(uint32_t value)
        {
            return int32_t(value) < 0 ? 0 - value : value;
        }
    }
    // namespace

    void Effect::Init(const Song& song, uint32_t index)
    {
        auto& effect = song.effects[index];
        m_isInitialized = true;
        m_type = GetType(index, effect.type);

        const auto* params = effect.params;
        switch (m_type)
        {
        case Type::kNone:
            break;
        case Type::kDelay:
        case Type::kDelaySwapped:
        case Type::kDelaySurround:
        case Type::kDelayPingPong:
            // in bytes for the tracker, so it's truncated
            m_delay = ((0x276db060u >> (song.isDoubleSpeed ? 1 : 0)) / song.tempo * params[0] / 250 + 3) / 4;
            m_feedback = int32_t(params[1] * 0x147ae14u);
            if (index != 2)
                m_feedback = Sub(0, m_feedback);
            break;
        case Type::kPhaser:
        case Type::kStereoPhaser:
            m_lfoRate = params[0] * params[0] * 16;
            m_delay = params[1];
            m_feedback = int32_t(params[2] * 0x147ae14u);
            break;
        case Type::kFlanger:
        case Type::kStereoFlanger:
            m_lfoRate = params[0] * params[0] * 32;
            m_delay = params[1];
            m_feedback = int32_t(params[2] * 0xa57eb5u + 0x38000000u);
            break;
        case Type::kChorus:
        case Type::kStereoChorus:
        case Type::kDoubleChorus:
            m_delay = params[0] * 44;
            m_lfoDepth = params[1] * 0x2400000u;
            m_lfoRate = params[2] * 4096 + 49152;
            break;
        case Type::kSmallReverb:
            m_delay = params[0] * 44;
            m_feedback = int32_t((256 - (((256 - params[1]) * (256 - params[1])) >> 8)) * 0x2ab980u + 0x40000000u);
            break;
        case Type::kMediumReverb:
        case Type::kLargeReverb:
            m_delay = params[0] * 44;
            m_feedback = int32_t(0u - (params[1] * 0x180000u + 0x60000000u));
            break;
        }
        Reset();
    }

    void Effect::Reset()
    {
        m_position = 0;
        m_lfo = 0;
        m_lfo2 = 0;
        if (m_type >= Type::kSmallReverb)
        {
            m_reverb.resize(2);
            memset(m_reverb.data(), 0, sizeof(ReverbChannel) * 2);
        }
        else if (m_type != Type::kNone)
            m_buffer.assign(kBufferSize, {});
    }

    Effect::Output Effect::Process(int32_t left, int32_t right)
    {
        switch (m_type)
        {
        case Type::kNone:
            break;
        case Type::kDelay:
        case Type::kDelaySwapped:
        case Type::kDelaySurround:
        case Type::kDelayPingPong:
            return ProcessDelay(left, right);
        case Type::kPhaser:
        case Type::kStereoPhaser:
            return ProcessPhaser(left, right);
        case Type::kFlanger:
        case Type::kStereoFlanger:
            return ProcessFlanger(left, right);
        case Type::kChorus:
        case Type::kStereoChorus:
        case Type::kDoubleChorus:
            return ProcessChorus(left, right);
        case Type::kSmallReverb:
        case Type::kMediumReverb:
        case Type::kLargeReverb:
            {
                Output output;
                output.left = ProcessReverb(m_reverb[0], left, false);
                output.right = ProcessReverb(m_reverb[1], right, true);
                m_position++;
                return output;
            }
        }
        return {};
    }

    Effect::Type Effect::GetType(uint32_t index, uint32_t type)
    {
        static constexpr Type types[kNumEffects][12] = {
            { Type::kNone, Type::kDelay, Type::kDelaySwapped, Type::kDelaySurround, Type::kDelayPingPong, Type::kPhaser, Type::kStereoPhaser
                , Type::kFlanger, Type::kStereoFlanger, Type::kChorus, Type::kStereoChorus, Type::kDoubleChorus },
            { Type::kNone, Type::kDelay, Type::kDelaySwapped, Type::kDelaySurround, Type::kDelayPingPong, Type::kStereoPhaser, Type::kStereoFlanger
                , Type::kStereoChorus },
            { Type::kNone, Type::kDelay, Type::kDelaySwapped, Type::kDelaySurround, Type::kDelayPingPong, Type::kSmallReverb, Type::kMediumReverb
                , Type::kLargeReverb }
        };
        return type < std::size(types[0]) ? types[index][type] : Type::kNone;
    }

    const char* Effect::GetName(Type type)
    {
        static const char* const names[] = {
            "", "delay", "swapped delay", "surround delay", "ping-pong delay", "phaser", "stereo phaser", "flanger", "stereo flanger"
            , "chorus", "stereo chorus", "double chorus", "small reverb", "medium reverb", "large reverb"
        };
        return names[uint32_t(type)];
    }

    Effect::Output Effect::ProcessDelay(int32_t left, int32_t right)
    {
        m_position = (m_position + 1) % kBufferSize;
        const auto delayed = m_buffer[(m_position - m_delay) % kBufferSize];

        auto feedbackLeft = delayed.left;
        auto feedbackRight = delayed.right;
        auto inputLeft = left;
        auto inputRight = right;
        if (m_type != Type::kDelay)
        {
            inputLeft = m_type == Type::kDelaySwapped ? right : Sub(0, right);
            inputRight = left;
            if (m_type == Type::kDelayPingPong)
                std::swap(feedbackLeft, feedbackRight);
        }
        auto& frame = m_buffer[m_position];
        frame.left = ToInt16(Add(inputLeft >> 1, MulHigh(feedbackLeft, m_feedback) * 2));
        frame.right = ToInt16(Add(inputRight >> 1, MulHigh(feedbackRight, m_feedback) * 2));

        return { delayed.left, delayed.right };
    }

    template <int16_t Effect::Frame::*side>
    int32_t Effect::ReadInterpolated(uint32_t lfo, uint32_t offset, uint32_t mask) const
    {
        const auto position = ((m_position & mask) - ((lfo >> 24) + offset + m_delay)) & mask;
        const int32_t value = m_buffer[position].*side;
        const int32_t previousValue = m_buffer[(position - 1) & mask].*side;
        const auto fraction = int32_t((lfo & 0xffffff) >> 9);
        return int16_t(value + ((int16_t(previousValue - value) * fraction) >> 16) * 2);
    }

    Effect::Output Effect::ProcessPhaser(int32_t left, int32_t right)
    {
        static constexpr uint32_t kMask = kBufferSize - 1;
        static constexpr uint32_t kOffset = 100;
        static constexpr int32_t kGain = -0x60000000;
        static constexpr uint32_t kStereoRate = 4096;

        const auto lfoLeft = Abs(m_lfo);
        m_lfo += m_lfoRate;
        auto lfoRight = lfoLeft;
        if (m_type == Type::kStereoPhaser)
        {
            lfoRight = Abs(m_lfo + m_lfo2);
            m_lfo2 += kStereoRate;
        }

        const auto delayedLeft = ReadInterpolated<&Frame::left>(lfoLeft, kOffset, kMask);
        const auto delayedRight = ReadInterpolated<&Frame::right>(lfoRight, kOffset, kMask);
        Output output;
        output.left = Add(MulHigh(left, kGain), delayedLeft);
        output.right = Add(MulHigh(right, kGain), delayedRight);

        auto& frame = m_buffer[m_position++ & kMask];
        frame.left = ToInt16(Add(MulHigh(output.left, -kGain), left, MulHigh(delayedLeft, m_feedback)));
        frame.right = ToInt16(Add(MulHigh(output.right, -kGain), right, MulHigh(delayedRight, m_feedback)));
        return output;
    }

    Effect::Output Effect::ProcessFlanger(int32_t left, int32_t right)
    {
        static constexpr uint32_t kMask = kBufferSize - 1;
        static constexpr uint32_t kOffset = 100;

        const auto lfoLeft = Abs(m_lfo);
        m_lfo += m_lfoRate;
        const auto lfoRight = m_type == Type::kStereoFlanger ? Abs(m_lfo + 0x40000000) : lfoLeft;

        const auto delayedLeft = ReadInterpolated<&Frame::left>(lfoLeft, kOffset, kMask);
        const auto delayedRight = ReadInterpolated<&Frame::right>(lfoRight, kOffset, kMask);

        auto& frame = m_buffer[m_position++ & kMask];
        frame.left = ToInt16(Add(left, MulHigh(delayedLeft, m_feedback) * 2));
        frame.right = ToInt16(Add(right, MulHigh(delayedRight, m_feedback) * 2));
        return { Add(left, delayedLeft), Add(right, delayedRight) };
    }

    Effect::Output Effect::ProcessChorus(int32_t left, int32_t right)
    {
        static constexpr uint32_t kMask = 65535;
        static constexpr uint32_t kOffset = 1;
        static constexpr uint32_t kOffset2 = 1200;
        static constexpr uint32_t kRate2 = 16384;

        const auto lfoLeft = MulHighUnsigned(Abs(m_lfo), m_lfoDepth) * 2;
        m_lfo += m_lfoRate;
        // the depth is missing in the tracker
        const auto lfoRight = m_type == Type::kChorus ? lfoLeft : Abs(m_lfo + 0x40000000);

        Output output;
        output.left = ReadInterpolated<&Frame::left>(lfoLeft, kOffset, kMask);
        output.right = ReadInterpolated<&Frame::right>(lfoRight, kOffset, kMask);
        if (m_type == Type::kDoubleChorus)
        {
            const auto lfo2Left = MulHighUnsigned(Abs(m_lfo2), m_lfoDepth) * 2;
            m_lfo2 += m_lfoRate + kRate2;
            const auto lfo2Right = Abs(m_lfo2 + 0x40000000);
            output.left = (output.left >> 1) + (ReadInterpolated<&Frame::left>(lfo2Left, kOffset2, kMask) >> 1);
            output.right = (output.right >> 1) + (ReadInterpolated<&Frame::right>(lfo2Right, kOffset2, kMask) >> 1);
        }

        m_buffer[m_position++ & kMask] = { ToInt16(left), ToInt16(right) };
        return output;
    }

    int32_t Effect::ProcessReverb(ReverbChannel& channel, int32_t input, bool isRight)
    {
        static constexpr uint32_t kMask = kReverbSize - 1;
        static constexpr uint32_t kCombDelays[] = { 0, 172, 357, 513, 682, 861 };
        static constexpr uint32_t kAllPassDelays[] = { 660, 264, 88 };
        static constexpr int32_t kAllPassGain = 0x59999999;

        const bool isSmall = m_type == Type::kSmallReverb;
        const bool isLarge = m_type == Type::kLargeReverb;
        const auto position = m_position & kMask;

        input = MulLow(input, isSmall ? 32 : isLarge ? 96 : 48);
        if (!isSmall && !isRight)
            input = Sub(0, input);
        for (uint32_t i = 0; i < (isLarge ? 2u : 4u); i++)
        {
            input = Add(input, channel.lowPasses[i] >> 1);
            channel.lowPasses[i] = input;
        }

        const auto delayed = channel.preDelay[(position - m_delay) & kMask];
        channel.preDelay[position] = input;

        const auto combDelay = isSmall ? 2200u : isRight ? 2024u : 1980u;
        int32_t output = 0;
        for (uint32_t i = 0; i < (isSmall ? 4u : 6u); i++)
        {
            auto& comb = channel.combs[i];
            auto value = MulHigh(comb[(position - combDelay - kCombDelays[i]) & kMask], m_feedback);
            if (isLarge)
            {
                comb[position] = Add(delayed, Shl(value, 1));
                output = Add(output, comb[position]);
            }
            else
            {
                if (!isSmall)
                    output = Add(output, Shl(value, 1));
                value = Add(value, channel.combLowPasses[i] >> 1);
                channel.combLowPasses[i] = value;
                comb[position] = Add(value, delayed);
                if (isSmall)
                    output = Add(output, comb[position]);
            }
        }

        for (uint32_t i = 0; i < kNumAllPasses; i++)
        {
            auto& allPass = channel.allPasses[i];
            const auto gain = isLarge && i == 1 ? -kAllPassGain : kAllPassGain;
            const auto value = allPass[(position - kAllPassDelays[i]) & kMask];
            output = Add(output, Shl(MulHigh(value, gain), 1));
            allPass[position] = output;
            output = Add(value, Shl(MulHigh(Sub(0, output), gain), 1));
        }
        output >>= 12;
        return isSmall && isRight ? -output : output;
    }
}
// namespace dream
