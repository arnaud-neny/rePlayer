#include "SointuSong.h"
#include "SointuYaml.h"

#include <algorithm>
#include <string.h>

namespace sointu
{
    namespace
    {
        // the bytes are an array in yaml, but go encodes them in base 64 in json
        std::vector<uint8_t> LoadPattern(const Yaml& node)
        {
            std::vector<uint8_t> pattern;
            if (node.GetType() == Yaml::Type::kScalar)
            {
                uint32_t bits = 0;
                uint32_t numBits = 0;
                for (auto c : node.GetString())
                {
                    static const char digits[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
                    const auto* digit = c ? strchr(digits, c) : nullptr;
                    if (digit == nullptr)
                        break;
                    bits = (bits << 6) | uint32_t(digit - digits);
                    numBits += 6;
                    if (numBits >= 8)
                    {
                        numBits -= 8;
                        pattern.push_back(uint8_t(bits >> numBits));
                    }
                }
            }
            else
            {
                pattern.reserve(node.GetChildren().size());
                for (auto& note : node.GetChildren())
                    pattern.push_back(uint8_t(note.GetInt(Track::kHold)));
            }
            return pattern;
        }

        Track LoadTrack(const Yaml& node)
        {
            Track track;
            track.numVoices = uint32_t(std::clamp(node["numvoices"].GetInt(), 0, int32_t(kMaxVoices)));
            track.isEffect = node["effect"].GetBool();
            for (auto& order : node["order"].GetChildren())
                track.orders.push_back(order.GetInt(-1));
            for (auto& pattern : node["patterns"].GetChildren())
                track.patterns.push_back(LoadPattern(pattern));
            return track;
        }

        Unit LoadUnit(const Yaml& node)
        {
            Unit unit;
            unit.type = node["type"].GetString();
            unit.comment = node["comment"].GetString();
            unit.id = node["id"].GetInt();
            unit.isDisabled = node["disabled"].GetBool();
            auto& params = node["parameters"];
            for (size_t i = 0; i < params.GetChildren().size(); i++)
                unit.params[params.GetKey(i)] = params.GetChildren()[i].GetInt();
            // the older versions had their own flags for the negative filters
            for (const char* name : { "bandpass", "highpass" })
            {
                if (auto it = unit.params.find(std::string("neg") + name); it != unit.params.end())
                {
                    unit.params[name] -= it->second;
                    unit.params.erase(it);
                }
            }
            for (auto& varArg : node["varargs"].GetChildren())
                unit.varArgs.push_back(varArg.GetInt());
            return unit;
        }

        Instrument LoadInstrument(const Yaml& node)
        {
            Instrument instrument;
            instrument.name = node["name"].GetString();
            instrument.comment = node["comment"].GetString();
            instrument.numVoices = uint32_t(std::clamp(node["numvoices"].GetInt(), 0, int32_t(kMaxVoices) + 1));
            instrument.isMuted = node["mute"].GetBool();
            for (auto& unit : node["units"].GetChildren())
                instrument.units.push_back(LoadUnit(unit));
            return instrument;
        }
    }
    // namespace

    uint8_t Track::GetNote(uint32_t order, uint32_t row) const
    {
        if (order >= orders.size() || orders[order] < 0 || size_t(orders[order]) >= patterns.size())
            return kHold;
        auto& pattern = patterns[orders[order]];
        return row < pattern.size() ? pattern[row] : kHold;
    }

    int32_t Unit::GetParam(const char* name) const
    {
        const auto it = params.find(name);
        return it != params.end() ? it->second : 0;
    }

    uint32_t Song::GetNumVoices() const
    {
        uint32_t numVoices = 0;
        for (auto& instrument : instruments)
            numVoices += instrument.numVoices;
        return numVoices;
    }

    uint32_t Song::GetNumUnits() const
    {
        uint32_t numUnits = 0;
        for (auto& instrument : instruments)
            numUnits += uint32_t(std::count_if(instrument.units.begin(), instrument.units.end(), [](auto& unit) { return unit.IsActive(); }));
        return numUnits;
    }

    const Instrument* Song::GetInstrument(uint32_t voice) const
    {
        for (auto& instrument : instruments)
        {
            if (voice < instrument.numVoices)
                return &instrument;
            voice -= instrument.numVoices;
        }
        return nullptr;
    }

    uint32_t Song::GetFirstVoice(uint32_t track) const
    {
        uint32_t voice = 0;
        for (uint32_t i = 0; i < track; i++)
            voice += tracks[i].numVoices;
        return voice;
    }

    bool Song::IsValid(const uint8_t* data, size_t size)
    {
        // no binary
        if (memchr(data, 0, std::min(size, size_t(4096))))
            return false;
        // the main keys must be there
        for (const char* key : { "bpm", "score", "patch" })
        {
            const auto* end = data + size;
            if (std::search(data, end, key, key + strlen(key), [](uint8_t a, char b) { return (a >= 'A' && a <= 'Z' ? a + 'a' - 'A' : a) == b; }) == end)
                return false;
        }
        return true;
    }

    std::unique_ptr<Song> Song::Load(const uint8_t* data, size_t size)
    {
        Yaml root;
        if (!IsValid(data, size) || !Yaml::Parse(reinterpret_cast<const char*>(data), size, root))
            return nullptr;

        auto& score = root["score"];
        const auto bpm = root["bpm"].GetInt();
        const auto rowsPerBeat = root["rowsperbeat"].GetInt();
        const auto rowsPerPattern = score["rowsperpattern"].GetInt();
        const auto numOrders = score["length"].GetInt();
        if (bpm <= 0 || rowsPerBeat <= 0 || int64_t(bpm) * rowsPerBeat > kSampleRate * 60)
            return nullptr;
        if (rowsPerPattern <= 0 || numOrders <= 0 || int64_t(rowsPerPattern) * numOrders > INT32_MAX)
            return nullptr;

        auto song = std::make_unique<Song>();
        song->bpm = uint32_t(bpm);
        song->rowsPerBeat = uint32_t(rowsPerBeat);
        song->rowsPerPattern = uint32_t(rowsPerPattern);
        song->numOrders = uint32_t(numOrders);
        for (auto& track : score["tracks"].GetChildren())
            song->tracks.push_back(LoadTrack(track));
        for (auto& instrument : root["patch"].GetChildren())
            song->instruments.push_back(LoadInstrument(instrument));

        if (song->tracks.empty() || song->instruments.empty() || song->GetNumVoices() > kMaxVoices)
            return nullptr;
        for (auto& instrument : song->instruments)
        {
            if (instrument.numVoices == 0)
                return nullptr;
        }
        return song;
    }
}
// namespace sointu
