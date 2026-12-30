#include "SkaleSong.h"

#include <vorbis/codec.h>
#include <vorbis/vorbisfile.h>

#include <algorithm>
#include <string.h>

namespace skale
{
    namespace
    {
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
            void SetTruncated() { m_isTruncated = true; }

            bool HasUnknownData() const { return m_hasUnknownData; }

            void Skip(size_t size)
            {
                m_isTruncated |= size > NumRemainingBytes();
                m_position += std::min(size, NumRemainingBytes());
            }

            void SkipUnknownData(size_t size)
            {
                m_hasUnknownData = true;
                Skip(size);
            }

            const uint8_t* ReadBytes(size_t size)
            {
                auto* data = m_data + m_position;
                Skip(size);
                return data;
            }

            uint8_t ReadU8() { return uint8_t(ReadLittleEndian(1)); }
            uint16_t ReadU16() { return uint16_t(ReadLittleEndian(2)); }
            int16_t ReadS16() { return int16_t(ReadU16()); }
            uint32_t ReadU32() { return ReadLittleEndian(4); }

            float ReadFloat()
            {
                auto value = ReadU32();
                float f;
                memcpy(&f, &value, sizeof(f));
                return f;
            }

            std::string ReadString()
            {
                std::string str;
                while (NumRemainingBytes())
                {
                    auto c = m_data[m_position++];
                    if (c == 0)
                        break;
                    str += char(c);
                }
                return str;
            }

        private:
            uint32_t ReadLittleEndian(uint32_t numBytes)
            {
                uint32_t value = 0;
                if (NumRemainingBytes() >= numBytes)
                {
                    for (uint32_t i = 0; i < numBytes; i++)
                        value |= uint32_t(m_data[m_position + i]) << (i * 8);
                }
                Skip(numBytes);
                return value;
            }

        private:
            const uint8_t* m_data;
            size_t m_size;
            size_t m_position = 0;
            bool m_isTruncated = false;
            bool m_hasUnknownData = false;
        };

        struct Chunk
        {
            static constexpr uint32_t kEnd = 0xffff;

            uint32_t type;
            uint32_t version;
            uint32_t size;

            bool Read(Reader& reader)
            {
                if (reader.NumRemainingBytes() < 8)
                {
                    reader.SetTruncated(); // there is always a chunk to end the list
                    return false;
                }
                auto id = reader.ReadU32();
                type = id >> 16;
                version = id & 0xffff;
                size = reader.ReadU32();
                return type != kEnd;
            }
        };

        void LoadInfo(Reader& reader, uint32_t version, Song& song)
        {
            // the tracker has no author, style, time and image: it always saves empty strings and zeros in the skipped fields
            song.title = reader.ReadString();
            reader.ReadString();
            song.comments = reader.ReadString();
            reader.ReadString();
            reader.Skip(8);
            song.bpm = reader.ReadU8();
            song.speed = reader.ReadU8();
            song.numChannels = std::clamp(uint32_t(reader.ReadU8()), 2u, kMaxChannels);
            if (version >= 2)
                reader.ReadString();
            if (version >= 3)
                reader.Skip(4); // version of the tracker
        }

        void LoadChannel(Reader& reader, Pattern& pattern)
        {
            auto channel = reader.ReadU8();
            uint32_t lastRow = reader.ReadU8();
            uint32_t firstRow = reader.ReadU8();

            std::vector<Cell> cells;
            if (firstRow <= lastRow)
                cells.resize(lastRow + 1);
            for (auto row = firstRow; row <= lastRow; row++)
            {
                auto& cell = cells[row];
                auto flags = reader.ReadU8();
                if (flags & 0x80)
                {
                    if (flags & 1)
                        cell.effect = reader.ReadU8();
                    if (flags & 2)
                        cell.note = reader.ReadU8();
                    if (flags & 4)
                        cell.instrument = reader.ReadU8();
                    if (flags & 8)
                        cell.volume = reader.ReadU16();
                    if (flags & 16)
                        cell.param = reader.ReadU8();
                }
                else
                {
                    cell.effect = flags;
                    cell.note = reader.ReadU8();
                    cell.instrument = reader.ReadU8();
                    cell.volume = reader.ReadU16();
                    cell.param = reader.ReadU8();
                }
            }
            if (channel < kMaxChannels)
                pattern.channels[channel] = std::move(cells);
        }

        void LoadPattern(Reader& reader, Song& song)
        {
            auto pattern = std::make_unique<Pattern>();
            auto index = reader.ReadU8();
            pattern->numRows = reader.ReadU16();

            // smaller chunks than everywhere else
            while (reader.NumRemainingBytes() >= 4)
            {
                auto id = reader.ReadU16();
                auto size = reader.ReadU16();
                if ((id >> 8) == 0xff)
                    break;
                if (id == 0x0101)
                    LoadChannel(reader, *pattern);
                else
                    reader.SkipUnknownData(size);
            }
            song.patterns[index] = std::move(pattern);
        }

        void LoadPatterns(Reader& reader, Song& song)
        {
            reader.Skip(1);
            for (auto& order : song.orders)
                order = reader.ReadU8();
            song.numOrders = reader.ReadU8();
            song.restart = reader.ReadU8();

            for (Chunk chunk; chunk.Read(reader);)
            {
                if (chunk.type == 1 && chunk.version == 1)
                    LoadPattern(reader, song);
                else
                    reader.SkipUnknownData(chunk.size);
            }
        }

        std::vector<float> LoadVorbis(const uint8_t* data, size_t size, uint32_t numValues)
        {
            ov_callbacks callbacks = {
                .read_func = [](void* buffer, size_t itemSize, size_t numItems, void* reader)
                {
                    auto numBytes = std::min(itemSize * numItems, reinterpret_cast<Reader*>(reader)->NumRemainingBytes());
                    if (numBytes)
                        memcpy(buffer, reinterpret_cast<Reader*>(reader)->ReadBytes(numBytes), numBytes);
                    return itemSize ? numBytes / itemSize : 0;
                },
                .seek_func = nullptr,
                .close_func = nullptr,
                .tell_func = nullptr
            };

            std::vector<float> values;
            Reader reader(data, size);
            OggVorbis_File vorbis;
            if (ov_open_callbacks(&reader, &vorbis, nullptr, 0, callbacks) == 0)
            {
                while (values.size() < numValues)
                {
                    float** pcm;
                    int bitstream;
                    auto numFrames = ov_read_float(&vorbis, &pcm, 1024, &bitstream);
                    if (numFrames == OV_HOLE)
                        continue;
                    if (numFrames <= 0)
                        break;
                    auto numChannels = ov_info(&vorbis, -1)->channels;
                    for (long i = 0; i < numFrames; i++)
                    {
                        for (int channel = 0; channel < numChannels; channel++)
                            values.push_back(pcm[channel][i]);
                    }
                }
                ov_clear(&vorbis);
            }
            if (values.size() > numValues)
                values.resize(numValues);
            return values;
        }

        void LoadSampleData(Reader& reader, const Chunk& chunk, Sample& sample)
        {
            if (chunk.version < 1 || chunk.version > 4)
            {
                sample.isIncomplete = true;
                reader.Skip(chunk.size);
                return;
            }

            auto numValues = reader.ReadU32();
            sample.format = Sample::Format(chunk.version);
            sample.isStereo = reader.ReadU8() != 1;

            std::vector<float> values;
            if (chunk.version == 4)
            {
                size_t size = reader.ReadU32();
                size = std::min(size > 4 ? size - 4 : 0, reader.NumRemainingBytes());
                values = LoadVorbis(reader.ReadBytes(size), size, numValues);
            }
            else
            {
                const size_t valueSize = chunk.version == 1 ? 4 : chunk.version == 2 ? 2 : 1;
                values.resize(std::min(size_t(numValues), reader.NumRemainingBytes() / valueSize));
                for (auto& value : values)
                {
                    if (chunk.version == 1)
                        value = reader.ReadFloat() / 32768.0f; // stored in the 16 bits range
                    else if (chunk.version == 2)
                        value = reader.ReadS16() / 32768.0f;
                    else
                        value = int8_t(reader.ReadU8()) / 128.0f;
                }
            }

            sample.numValues = int32_t(values.size());
            sample.isIncomplete = values.size() != numValues;
            sample.values.assign(Sample::kNumGuardsBefore, 0.0f);
            sample.values.insert(sample.values.end(), values.begin(), values.end());
            sample.values.insert(sample.values.end(), Sample::kNumGuardsAfter, 0.0f);
        }

        void LoadSample(Reader& reader, Instrument& instrument)
        {
            auto sample = std::make_unique<Sample>();
            auto index = reader.ReadU8();
            sample->name = reader.ReadString();
            sample->volume = reader.ReadU8();
            sample->pan = reader.ReadU8();
            sample->fineTune = int8_t(reader.ReadU8());
            sample->relativeNote = int8_t(reader.ReadU8());
            reader.Skip(1);
            auto loopStart = reader.ReadU32();
            auto loopEnd = reader.ReadU32();
            auto loopType = reader.ReadU8();

            for (Chunk chunk; chunk.Read(reader);)
            {
                if (chunk.type == 1)
                    LoadSampleData(reader, chunk, *sample);
                else
                    reader.SkipUnknownData(chunk.size);
            }

            // sanitize
            if (sample->numValues)
            {
                sample->loopType = loopType <= Sample::kPingPongLoop ? Sample::LoopType(loopType) : Sample::kNoLoop;
                sample->loopEnd = int32_t(std::min(loopEnd, uint32_t(sample->numValues)));
                sample->loopStart = int32_t(std::min(loopStart, uint32_t(sample->loopEnd)));
                // the original only does it on the first samples
                if (!sample->isStereo && index < 16)
                {
                    auto* end = sample->values.data() + Sample::kNumGuardsBefore + sample->numValues;
                    end[-1] = end[0] = end[1] = end[-2];
                }
            }

            if (index < Instrument::kMaxSamples)
                instrument.samples[index] = std::move(sample);
        }

        void LoadEnvelope(Reader& reader, uint32_t version, Instrument& instrument)
        {
            Envelope envelope;
            uint32_t index = version >= 2 ? reader.ReadU8() : 0;
            uint32_t type = reader.ReadU8() - 1u;
            envelope.isEnabled = reader.ReadU8() != 0;
            uint32_t numPoints = reader.ReadU8();
            for (uint32_t i = 0; i < numPoints; i++)
            {
                auto x = reader.ReadU16();
                auto y = reader.ReadU16();
                if (i < Envelope::kMaxPoints)
                    envelope.points[i] = { x, y };
            }
            envelope.isSustainEnabled = reader.ReadU8() != 0;
            envelope.sustain = reader.ReadU8();
            envelope.isLoopEnabled = reader.ReadU8() != 0;
            envelope.loopStart = reader.ReadU8();
            envelope.loopEnd = reader.ReadU8();
            if (version >= 3)
                envelope.isTempoScaled = reader.ReadU8() == 1;

            // sanitize
            envelope.numPoints = uint8_t(std::clamp(numPoints, 1u, Envelope::kMaxPoints));
            envelope.points[0].x = 0;
            for (uint32_t i = 0; i < envelope.numPoints; i++)
            {
                auto& point = envelope.points[i];
                if (i > 0)
                    point.x = std::max(point.x, envelope.points[i - 1].x);
                point.x = std::min(point.x, uint16_t(420));
                point.y = std::min(point.y, uint16_t(64));
            }
            auto lastPoint = uint8_t(envelope.numPoints - 1);
            envelope.sustain = std::min(envelope.sustain, lastPoint);
            envelope.loopStart = std::min(envelope.loopStart, lastPoint);
            envelope.loopEnd = std::max(std::min(envelope.loopEnd, lastPoint), envelope.loopStart);

            if (type < Instrument::kNumEnvelopeTypes && index < Instrument::kNumEnvelopes)
                instrument.envelopes[type][index] = envelope;
        }

        void LoadKeys(Reader& reader, uint32_t version, Instrument& instrument)
        {
            for (auto& key : instrument.keys)
            {
                if (version < 5)
                {
                    key.layers.push_back({ .low = 0, .high = 0x7f, .numSamples = 1, .samples = { reader.ReadU8() } });
                    continue;
                }

                for (uint32_t numLayers = reader.ReadU8(); numLayers; numLayers--)
                {
                    Instrument::Layer newLayer = {};
                    for (uint32_t numSamples = reader.ReadU8(); numSamples; numSamples--)
                    {
                        auto sample = reader.ReadU8();
                        if (newLayer.numSamples < kMaxLayerSamples)
                            newLayer.samples[newLayer.numSamples++] = sample;
                    }
                    newLayer.low = reader.ReadU8();
                    newLayer.high = reader.ReadU8();
                    if (newLayer.numSamples == 0)
                        continue;

                    // layers are sorted and merged
                    auto layer = std::find_if(key.layers.begin(), key.layers.end(), [&](auto& l) { return l.low == newLayer.low && l.high == newLayer.high; });
                    if (layer == key.layers.end())
                        key.layers.insert(std::find_if(key.layers.begin(), key.layers.end(), [&](auto& l) { return l.low >= newLayer.low; }), newLayer);
                    else for (uint32_t i = 0; i < newLayer.numSamples && layer->numSamples < kMaxLayerSamples; i++)
                        layer->samples[layer->numSamples++] = newLayer.samples[i];
                }
                key.isFixed = reader.ReadU8() != 0;
            }
        }

        void LoadFilter(Reader& reader, uint32_t version, Instrument& instrument)
        {
            auto& filter = instrument.filter;
            filter.isEnabled = reader.ReadU8() != 0;
            filter.cutoff = reader.ReadFloat();
            filter.lfoDepth = reader.ReadFloat();
            if (version >= 2)
            {
                filter.lfoType = reader.ReadU32();
                filter.lfoPeriod = reader.ReadFloat();
                filter.resonance = reader.ReadFloat();
                reader.Skip(4 * 3);
                filter.type = reader.ReadU32();
            }
            else
            {
                reader.Skip(5);
                filter.lfoPeriod = reader.ReadFloat();
                filter.lfoPhase = reader.ReadFloat();
                reader.Skip(5);
                filter.resonance = reader.ReadFloat();
                reader.Skip(4 + 5 + 4 * 2 + 5);
            }

            // sanitize
            if (!(filter.lfoPeriod >= 0.001f)) // also catch the nan
                filter.lfoType = Instrument::kLfoNone;
            if (!(filter.lfoPhase > -360.0f && filter.lfoPhase < 360.0f))
                filter.lfoPhase = 0.0f;
        }

        void LoadInstrumentSynth(Reader& reader, Instrument& instrument)
        {
            instrument.synth = reader.ReadString();
            reader.Skip(4 + 1 + 1);
            reader.Skip(std::min(size_t(reader.ReadU32()), reader.NumRemainingBytes() / sizeof(float)) * sizeof(float));
        }

        void LoadInstrument(Reader& reader, uint32_t version, Song& song)
        {
            auto instrument = std::make_unique<Instrument>();
            auto index = reader.ReadU8();
            instrument->name = reader.ReadString();
            LoadKeys(reader, version, *instrument);
            instrument->fadeOut = std::min(reader.ReadU16(), uint16_t(0xfff));
            reader.Skip(4);
            instrument->isMuted = reader.ReadU8() != 0;
            auto route = reader.ReadU8();
            instrument->isRouted = route != 0;
            if (version >= 5)
                instrument->bus = route >> 1;
            instrument->newNoteAction = reader.ReadU8();
            instrument->volume = reader.ReadFloat();
            if (version >= 3)
            {
                instrument->pan = reader.ReadFloat() + 0.5f;
                instrument->transpose = reader.ReadS16();
                instrument->fineTune = reader.ReadS16();
                reader.Skip(4);
            }
            else
                reader.Skip(version == 2 ? 12 : 4);
            if (version >= 2)
            {
                for (uint32_t i = 0; i < 64; i++)
                {
                    auto effect = reader.ReadU8();
                    if (i < Instrument::kNumEffects)
                        instrument->effects[i] = effect;
                }
            }
            LoadFilter(reader, version, *instrument);

            // midi
            if (version >= 4)
                reader.Skip(1 + 1 + 2 + 1 + 1 + 16 + 1);
            else
                reader.Skip(2 + 1 + 1 + 1 + 1);
            instrument->isMidi = reader.ReadU8() != 0;
            reader.Skip(6);

            // effects routing
            for (uint32_t i = 0; i < 16; i++)
            {
                const bool isEnabled = reader.ReadU8() != 0;
                auto gain = reader.ReadFloat();
                if (i < kMaxEffects)
                    instrument->sends[i] = { isEnabled, gain };
                static constexpr uint32_t kNumUnusedBytes[] = { 0, 8, 8, 1, 1, 1 };
                reader.Skip(kNumUnusedBytes[version - 1]);
            }

            if (version >= 3)
            {
                if (version == 3)
                    reader.Skip(1 + 5 * 4 + 1);
                instrument->isRouted = reader.ReadU8() == 0;
                for (uint32_t i = 0; i < kMaxGroups; i++)
                    instrument->groups |= reader.ReadU8() ? 1 << i : 0;
                if (version >= 5)
                {
                    static constexpr float kDefaultFrequencies[] = { 32.0f, 2540.0f, 13500.0f };
                    for (uint32_t i = 0; i < kNumEqualizerBands; i++)
                    {
                        auto& band = instrument->equalizer[i];
                        band.isEnabled = reader.ReadU8() != 0;
                        auto gain = reader.ReadFloat();
                        auto frequency = reader.ReadFloat();
                        band.gain = band.isEnabled ? gain : 0.0f;
                        band.frequency = band.isEnabled ? frequency : kDefaultFrequencies[i];
                    }
                    if (version >= 6)
                        reader.Skip(4); // color
                }
                else
                    reader.Skip(3 + 6 * 4);
            }

            for (Chunk chunk; chunk.Read(reader);)
            {
                if (chunk.type == 1 && chunk.version == 1)
                    LoadSample(reader, *instrument);
                else if (chunk.type == 2 && chunk.version >= 1 && chunk.version <= 3)
                    LoadEnvelope(reader, chunk.version, *instrument);
                else if (chunk.type == 3 && chunk.version == 1)
                    LoadInstrumentSynth(reader, *instrument);
                else
                    reader.SkipUnknownData(chunk.size);
            }

            if (index < kMaxInstruments)
                song.instruments[index] = std::move(instrument);
        }

        void LoadEffect(Reader& reader, uint32_t version, Song& song)
        {
            auto index = reader.ReadU8();
            Song::Effect unused;
            auto& effect = index < kMaxEffects ? song.effects[index] : unused;
            effect.path = reader.ReadString();
            effect.name = reader.ReadString();
            auto flags = reader.ReadU8();
            if (version >= 2)
            {
                effect.isEnabled = (flags & 1) != 0;
                effect.bus = flags >> 1;
                effect.volume = reader.ReadFloat();
                effect.pan = reader.ReadFloat();
                effect.isMuted = reader.ReadU8() != 0;
            }
            else
                effect.isEnabled = flags != 0;
            effect.params.resize(std::min(size_t(reader.ReadU32()), reader.NumRemainingBytes() / sizeof(float)));
            for (auto& param : effect.params)
                param = reader.ReadFloat();
            song.hasMasterEffects |= index >= kMaxEffects && effect.isEnabled && !effect.path.empty();
        }

        void LoadSynth(Reader& reader, Song& song)
        {
            Song::Synth synth;
            synth.index = reader.ReadU8();
            synth.path = reader.ReadString();
            synth.name = reader.ReadString();
            reader.Skip(std::min(size_t(reader.ReadU32()), reader.NumRemainingBytes() / sizeof(float)) * sizeof(float));
            reader.Skip(1 + 16 * (1 + 4 + 1)); // effects routing
            synth.pan = reader.ReadFloat() + 0.5f;
            synth.volume = reader.ReadFloat();
            reader.Skip(1 + 4); // groups routing
            song.synths.push_back(std::move(synth));
        }

        void LoadMixer(Reader& reader, uint32_t version, Song& song)
        {
            song.volume = reader.ReadFloat();
            if (version >= 2)
            {
                for (auto& group : song.groups)
                {
                    auto flags = reader.ReadU8();
                    group.isEnabled = (flags & 1) != 0;
                    group.bus = flags >> 1;
                    group.volume = reader.ReadFloat();
                    reader.Skip(4); // unused pan
                    for (auto& send : group.sends)
                    {
                        send.isEnabled = reader.ReadU8() != 0;
                        send.gain = reader.ReadFloat();
                        send.effect = reader.ReadU8();
                    }
                }
                for (auto& effect : song.effects)
                {
                    for (auto& send : effect.sends)
                    {
                        send.isEnabled = reader.ReadU8() != 0;
                        send.effect = reader.ReadU32();
                        send.gain = reader.ReadFloat();
                    }
                }
            }
        }
    }
    // namespace

    const Instrument::Layer* Instrument::FindLayer(int32_t key, int32_t velocity) const
    {
        if (key >= 0 && key < int32_t(kNumKeys))
        {
            for (auto& layer : keys[key].layers)
            {
                if (layer.low <= velocity && layer.high >= velocity)
                    return &layer;
            }
        }
        return nullptr;
    }

    const Sample* Instrument::FindSample(int32_t key, uint32_t index, int32_t velocity) const
    {
        auto* layer = FindLayer(key, velocity);
        if (layer && index < layer->numSamples && layer->samples[index] < kMaxSamples)
        {
            // no data means no sample (the previous note isn't stopped), but it's not the same with 0 value (it's stopped)
            auto* sample = samples[layer->samples[index]].get();
            return sample && !sample->values.empty() ? sample : nullptr;
        }
        return nullptr;
    }

    uint32_t Instrument::GetNumSamples() const
    {
        return uint32_t(std::count_if(samples, samples + 16, [](auto& sample) { return sample != nullptr; }));
    }

    uint32_t Song::GetNumInstruments() const
    {
        return uint32_t(std::count_if(std::begin(instruments), std::end(instruments), [](auto& instrument) { return instrument != nullptr; }));
    }

    uint32_t Song::GetNumSamples() const
    {
        uint32_t numSamples = 0;
        for (auto& instrument : instruments)
        {
            if (instrument)
                numSamples += instrument->GetNumSamples();
        }
        return numSamples;
    }

    uint32_t Song::GetNumEffects() const
    {
        return uint32_t(std::count_if(std::begin(effects), std::end(effects), [](auto& effect) { return !effect.path.empty(); }));
    }

    bool Song::IsValid(const uint8_t* data, size_t size)
    {
        // chunk id with version 0 or 1, size and signature
        static constexpr uint8_t kHeader[] = { 0, 0xfe, 0xff, 9, 0, 0, 0, 'A', 'L', 'I', 'M', '3' };
        return size > sizeof(kHeader) && data[0] <= 1 && memcmp(data + 1, kHeader, sizeof(kHeader)) == 0;
    }

    bool Pattern::HasNotes() const
    {
        for (auto& channel : channels)
        {
            if (std::any_of(channel.begin(), channel.end(), [](auto& cell) { return cell.note < Cell::kNumNotes; }))
                return true;
        }
        return false;
    }

    std::unique_ptr<Song> Song::Load(const uint8_t* data, size_t size)
    {
        if (!IsValid(data, size))
            return nullptr;

        auto song = std::make_unique<Song>();
        Reader reader(data, size);
        reader.Skip(4 + 4 + 5 + 4); // header and version of the tracker

        bool hasPatterns = false;
        for (Chunk chunk; chunk.Read(reader);)
        {
            if (chunk.type == 1 && chunk.version >= 1 && chunk.version <= 3)
                LoadInfo(reader, chunk.version, *song);
            else if (chunk.type == 2 && chunk.version == 1)
            {
                LoadPatterns(reader, *song);
                hasPatterns = true;
            }
            else if (chunk.type == 3 && chunk.version == 1)
            {
                for (Chunk instrumentChunk; instrumentChunk.Read(reader);)
                {
                    if (instrumentChunk.type == 1 && instrumentChunk.version >= 1 && instrumentChunk.version <= 6)
                        LoadInstrument(reader, instrumentChunk.version, *song);
                    else
                        reader.SkipUnknownData(instrumentChunk.size);
                }
            }
            else if (chunk.type == 4 && chunk.version == 1)
            {
                for (Chunk effectChunk; effectChunk.Read(reader);)
                {
                    if (effectChunk.type == 1 && effectChunk.version >= 1 && effectChunk.version <= 2)
                        LoadEffect(reader, effectChunk.version, *song);
                    else
                        reader.SkipUnknownData(effectChunk.size);
                }
            }
            else if (chunk.type == 5 && chunk.version >= 1 && chunk.version <= 2)
                LoadMixer(reader, chunk.version, *song);
            else if (chunk.type == 6 && chunk.version == 1)
            {
                for (Chunk synthChunk; synthChunk.Read(reader);)
                {
                    if (synthChunk.type == 1 && synthChunk.version == 1)
                        LoadSynth(reader, *song);
                    else
                        reader.SkipUnknownData(synthChunk.size);
                }
            }
            else
                reader.SkipUnknownData(chunk.size);
        }
        if (!hasPatterns)
            return nullptr;

        song->isTruncated = reader.IsTruncated();
        song->hasUnknownData = reader.HasUnknownData();

        // sanitize
        song->bpm = std::clamp(song->bpm, 32u, 255u);
        song->speed = std::clamp(song->speed, 1u, 31u);
        song->numOrders = std::clamp(song->numOrders, 1u, kMaxOrders);
        song->restart = std::min(song->restart, song->numOrders - 1);
        return song;
    }
}
// namespace skale