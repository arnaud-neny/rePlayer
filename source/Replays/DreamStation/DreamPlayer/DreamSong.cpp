#include "DreamSong.h"

#include <algorithm>
#include <string.h>

namespace dream
{
    namespace
    {
        constexpr char kHeader[] = "DSFmt1";

        // little endian reader; reading after the end returns 0
        class Reader
        {
        public:
            Reader(const uint8_t* data, size_t size)
                : m_data(data)
                , m_size(size)
            {}

            size_t NumRemainingBytes() const { return m_size - m_position; }
            bool IsTruncated() const { return m_isTruncated; }

            uint8_t ReadU8()
            {
                uint8_t value = 0;
                Read(&value, 1);
                return value;
            }

            uint32_t ReadU32()
            {
                uint8_t bytes[4] = {};
                Read(bytes, sizeof(bytes));
                return bytes[0] | (bytes[1] << 8) | (bytes[2] << 16) | (uint32_t(bytes[3]) << 24);
            }

            int32_t ReadS32() { return int32_t(ReadU32()); }
            int32_t ReadS32(int32_t low, int32_t high) { return std::clamp(ReadS32(), low, high); }

            void Read(void* output, size_t size)
            {
                const auto numBytes = std::min(size, NumRemainingBytes());
                memcpy(output, m_data + m_position, numBytes);
                m_position += numBytes;
                m_isTruncated |= numBytes != size;
            }

            void Skip(size_t size)
            {
                m_isTruncated |= size > NumRemainingBytes();
                m_position += std::min(size, NumRemainingBytes());
            }

            std::string ReadLine()
            {
                std::string line;
                while (NumRemainingBytes())
                {
                    const auto c = char(m_data[m_position++]);
                    if (c == '\n')
                        break;
                    line += c;
                }
                if (!line.empty() && line.back() == '\r')
                    line.pop_back();
                return ToUtf8(line);
            }

            static std::string ToUtf8(const std::string& latin1)
            {
                std::string utf8;
                for (const auto c : latin1)
                {
                    const auto code = uint8_t(c);
                    if (code >= 0x80)
                    {
                        utf8 += char(0xc0 | (code >> 6));
                        utf8 += char(0x80 | (code & 0x3f));
                    }
                    else
                        utf8 += c;
                }
                return utf8;
            }

            // the last run is often too long
            void ReadPacked(void* output, size_t size)
            {
                static constexpr uint8_t kRun = 0xf0;

                auto* bytes = reinterpret_cast<uint8_t*>(output);
                for (size_t i = 0; i < size && !m_isTruncated;)
                {
                    auto value = ReadU8();
                    size_t count = 1;
                    if (value == kRun)
                    {
                        count = ReadU8();
                        value = ReadU8();
                    }
                    for (; count && i < size; count--)
                        bytes[i++] = value;
                }
            }

        private:
            const uint8_t* m_data;
            size_t m_size;
            size_t m_position = 0;
            bool m_isTruncated = false;
        };

        // what can be automated, in the order of the tracker
        constexpr Param kAutomatedParams[] = {
            kOsc1Tune, kOsc1PulseWidth, kOsc1PulseWidthModulation, kOsc2Tune, kOsc2FmAmount, kOsc2Volume, kOsc3Tune, kOsc3Volume,
            kAmpAttack, kAmpDecay, kAmpSustain, kAmpRelease, kAmpGain,
            kFilterCutoff, kFilterResonance, kFilterAttack, kFilterDecay, kFilterSustain, kFilterRelease, kFilterGain,
            kLfoDepth, kLfoRate,
            kUserAttack, kUserDecay, kUserSustain, kUserRelease, kUserGain,
            kVibratoDepth, kVibratoRate, kPortamento, kDistortion
        };
    }
    // namespace

    bool Song::IsValid(const uint8_t* data, size_t size)
    {
        return size > sizeof(kHeader) && memcmp(data, kHeader, sizeof(kHeader) - 1) == 0 && (data[sizeof(kHeader) - 1] == '\r' || data[sizeof(kHeader) - 1] == '\n');
    }

    bool Song::Load(const uint8_t* data, size_t size)
    {
        if (!IsValid(data, size))
            return false;

        Reader reader(data, size);
        reader.ReadLine();
        reader.Skip(3 * sizeof(uint32_t)); // identifiers

        tempo = reader.ReadU32();
        numSteps = reader.ReadU32();
        if (tempo == 0 || tempo > 65536 || numSteps == 0 || numSteps > 128)
            return false;
        isTriplet = numSteps != 16 && numSteps != 32 && numSteps != 64 && numSteps != 128;

        for (auto& effect : effects)
            effect.type = reader.ReadU32();
        isEffect1Chained = reader.ReadU32() != 0;
        effect1Send = uint32_t(reader.ReadS32(0, 40));
        for (auto& effect : effects)
        {
            for (auto& param : effect.params)
                param = reader.ReadU32();
        }

        for (auto& channel : channels)
            channel.volume = reader.ReadS32(0, 56);
        masterVolume = reader.ReadS32(0, 56);
        for (auto& channel : channels)
            channel.pan = reader.ReadS32(-20, 20);
        for (uint32_t i = 0; i < 2; i++)
        {
            for (auto& channel : channels)
                channel.sends[i] = reader.ReadS32(0, 40);
        }
        for (auto& channel : channels)
            channel.mute = reader.ReadS32();
        reader.Skip(2 * sizeof(uint32_t)); // play mode (song/pattern) of the tracker

        const auto numPatterns = reader.ReadU32();
        const auto numSamples = reader.ReadU32();
        if (numPatterns > kMaxPatterns || numSamples > kMaxSamples)
            return false;

        isAutomated = reader.ReadU32() != 0;
        for (auto& automation : automations)
            automation.isEnabled = reader.ReadU32() != 0;
        for (auto& automation : automations)
            automation.instrument = uint8_t(reader.ReadS32(0, kNumInstruments - 1));
        for (auto& automation : automations)
        {
            const auto param = reader.ReadU32();
            automation.param = param < std::size(kAutomatedParams) ? kAutomatedParams[param] : kNumParams;
        }

        reader.Skip(2 * 16 * sizeof(uint32_t)); // midi setup
        isDoubleSpeed = reader.ReadU32() != 0;

        const auto orderListSize = reader.ReadU32();
        if (orderListSize > kMaxOrders)
            return false;
        memset(orders, kOrderEnd, sizeof(orders));
        memset(transposes, 0, sizeof(transposes));
        reader.Read(orders, orderListSize);
        reader.Read(transposes, orderListSize);
        while (orders[numOrders] < kMaxPatterns)
            numOrders++;

        patterns.resize(numPatterns);
        for (auto& pattern : patterns)
        {
            const auto patternSize = numSteps * kNumTracks * 4;
            pattern.resize(patternSize + 1); // the slides read the next step, even for the last one
            reader.ReadPacked(pattern.data(), patternSize);
        }

        for (auto& name : instrumentNames)
            name = reader.ReadLine();
        memset(instruments, 0, sizeof(instruments));
        for (auto& param : instruments)
            reader.ReadPacked(param, sizeof(param));

        memset(splitSamples, 255, sizeof(splitSamples));
        memset(splitTransposes, 0, sizeof(splitTransposes));
        if (numSamples)
        {
            reader.ReadPacked(splitSamples, sizeof(splitSamples));
            reader.ReadPacked(splitTransposes, sizeof(splitTransposes));
            samples.resize(numSamples);
            for (auto& sample : samples)
            {
                sample.name = reader.ReadLine();
                const auto length = reader.ReadU32();
                reader.Skip(sizeof(uint32_t)); // unused
                const auto loopStart = reader.ReadU32();
                if (length > reader.NumRemainingBytes() / sizeof(int16_t))
                    return false;

                sample.length = int32_t(length);
                sample.loopStart = int32_t(std::min(loopStart, length));
                sample.data.resize(length + Sample::kNumGuards);
                reader.Read(sample.data.data(), length * sizeof(int16_t));
                if (length)
                    sample.data[length - 1] = 0; // as the tracker does
            }
        }
        if (reader.IsTruncated())
            return false;

        for (auto& automation : automations)
        {
            static_assert(Automation::kTrackSize % 2 == 0);
            automation.track.resize(Automation::kTrackSize);
            reader.ReadPacked(automation.track.data(), Automation::kTrackSize / 2);
            reader.ReadPacked(automation.track.data() + Automation::kTrackSize / 2, Automation::kTrackSize / 2);
        }

        // this is only to display the comment when loading the song in the tracker
        reader.ReadU8();
        title = reader.ReadLine();
        author = reader.ReadLine();
        comment.resize(std::min(size_t(512), reader.NumRemainingBytes()));
        reader.Read(comment.data(), comment.size());
        comment = Reader::ToUtf8(comment.c_str());

        FindUsage();
        return true;
    }

    int32_t Song::GetTranspose(uint32_t order) const
    {
        static constexpr uint8_t kNoTranspose = 128;
        static constexpr int32_t kMaxTranspose = 24;
        const auto transpose = transposes[order];
        return transpose == kNoTranspose ? 0 : std::clamp(int32_t(int8_t(transpose)), -kMaxTranspose, kMaxTranspose);
    }

    Cell Song::GetCell(const uint8_t* pattern, uint32_t track, uint32_t step) const
    {
        auto* data = pattern + track * numSteps * 4 + step;
        Cell cell;
        cell.commands[0] = data[0] >> 4;
        cell.commands[1] = data[0] & 15;
        cell.params[0] = data[numSteps];
        cell.params[1] = data[numSteps * 2];
        cell.note = data[numSteps * 3];
        return cell;
    }

    void Song::FindUsage()
    {
        for (auto& pattern : patterns)
        {
            for (uint32_t track = 0; track < kNumTracks; track++)
            {
                for (uint32_t step = 0; step < numSteps; step++)
                {
                    const auto cell = GetCell(pattern.data(), track, step);
                    for (uint32_t i = 0; i < 2; i++)
                    {
                        if (cell.commands[i] == kCommandInstrument && cell.params[i] < kNumInstruments)
                            isInstrumentUsed[cell.params[i]] = true;
                    }
                    if (cell.commands[0] || cell.commands[1] || (cell.note != Cell::kNoNote && cell.note != Cell::kPatternBreak))
                        usedTracks |= 1u << track;
                }
            }
        }
        if (usedTracks == 0)
            usedTracks = 1;
    }
}
// namespace dream
