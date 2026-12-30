#include "ReplaySointu.h"
#include "SointuPlayer/SointuPlayer.h"

#include <Core/String.h>
#include <Core/Window.inl.h>
#include <Imgui.h>
#include <ReplayDll.h>

namespace rePlayer
{
    ReplayPlugin g_replayPlugin = {
        .replayId = eReplay::Sointu,
        .name = "Sointu",
        .extensions = "yml;json",
        .about = "Sointu 0.6.0 b99036c\nCopyright (c) 2018 Dominik Ries"
            "\nCopyright (c) 2020-2025 Veikko Sariola, moitias, qm210, LeStahl, petersalomonsen, anticore, reaby"
            "\nCopyright (c) 2026 Arnaud Neny (Claude's C++ port)",
        .settings = "Sointu 0.6.0 b99036c",
        .init = ReplaySointu::Init,
        .load = ReplaySointu::Load,
        .displaySettings = ReplaySointu::DisplaySettings
    };

    bool ReplaySointu::Init(SharedContexts* ctx, Window& window)
    {
        ctx->Init();

        window.RegisterSerializedData(ms_patterns, "ReplaySointuPatterns");

        return false;
    }

    Replay* ReplaySointu::Load(io::Stream* stream, CommandBuffer /*metadata*/)
    {
        // it's only text, so don't waste time with the big files
        static constexpr uint64_t kMaxFileSize = 16 * 1024 * 1024;
        if (stream->GetSize() == 0 || stream->GetSize() > kMaxFileSize)
            return nullptr;

        auto data = stream->Read();
        auto* player = sointu::Player::Create(data.Items(), data.Size());
        if (player == nullptr)
            return nullptr;

        // a json file always starts with a brace, but sointu never writes the yaml this way
        const std::string_view text(pcCast<char>(data.Items()), size_t(data.Size()));
        const auto start = text.find_first_not_of(" \t\r\n");
        const auto isJson = start != text.npos && text[start] == '{';
        return new ReplaySointu(player, isJson ? eExtension::_json : eExtension::_yml);
    }

    bool ReplaySointu::DisplaySettings()
    {
        bool changed = false;
        const char* const patterns[] = { "Disable", "Enable" };
        changed |= ImGui::Combo("Show Patterns", &ms_patterns, patterns, NumItemsOf(patterns));
        return changed;
    }

    int32_t ReplaySointu::ms_patterns = 1;

    ReplaySointu::~ReplaySointu()
    {
        delete m_visuals;
        delete m_player;
    }

    ReplaySointu::ReplaySointu(sointu::Player* player, eExtension extension)
        : Replay(extension, eReplay::Sointu)
        , m_player(player)
        , m_visuals(player->CreateVisuals())
    {
        static_assert(kSampleRate == sointu::kSampleRate);
    }

    uint32_t ReplaySointu::Render(StereoSample* output, uint32_t numSamples)
    {
        static_assert(sizeof(StereoSample) == sizeof(sointu::Frame));
        return m_player->Render(pCast<sointu::Frame>(output), numSamples);
    }

    uint32_t ReplaySointu::Seek(uint32_t timeInMs)
    {
        const auto numFrames = uint32_t((uint64_t(timeInMs) * kSampleRate) / 1000);
        m_player->Seek(numFrames);
        m_visuals->Seek(numFrames);
        return timeInMs;
    }

    void ReplaySointu::ResetPlayback()
    {
        m_player->Reset();
        m_visuals->Reset();
    }

    void ReplaySointu::ApplySettings(const CommandBuffer /*metadata*/)
    {}

    void ReplaySointu::SetSubsong(uint32_t subsongIndex)
    {
        m_subsongIndex = subsongIndex;
        ResetPlayback();

        auto& song = m_player->GetSong();
        // clear properties
        m_properties.Clear();
        // push empty property info
        auto* property = m_properties.Push();
        property->label = "Info";
        property->numColumns = 2;
        // push property instruments
        property = m_properties.Push();
        property->label = "Instruments";
        property->numColumns = 5;
        property->Add("#", Property::kIsNotEditable
            , "Name", Property::kIsNotEditable
            , "Voices", Property::kIsNotEditable
            , "Units", Property::kIsNotEditable
            , "Comment", Property::kIsNotEditable);
        for (uint32_t i = 0; i < song.instruments.size(); ++i)
        {
            auto& instrument = song.instruments[i];
            property->Add(std::to_string(i + 1).c_str(), Property::kIsNotEditable
                , instrument.name.c_str(), Property::kIsEditable
                , std::to_string(instrument.numVoices).c_str(), Property::kIsNotEditable);

            // consecutive units of the same type are grouped
            std::string units;
            for (size_t j = 0, count = 1; j < instrument.units.size(); j += count, count = 1)
            {
                auto& unit = instrument.units[j];
                if (!unit.IsActive())
                    continue;
                while (j + count < instrument.units.size() && instrument.units[j + count].IsActive() && instrument.units[j + count].type == unit.type)
                    count++;
                if (!units.empty())
                    units += ' ';
                units += unit.type;
                if (count > 1)
                    units += "x" + std::to_string(count);
            }
            property->Add(units.c_str(), Property::kIsNotEditable
                , instrument.comment.c_str(), Property::kIsEditable);
        }
        // push property tracks
        property = m_properties.Push();
        property->label = "Tracks";
        property->numColumns = 5;
        property->Add("#", Property::kIsNotEditable
            , "Instrument", Property::kIsNotEditable
            , "Voices", Property::kIsNotEditable
            , "Patterns", Property::kIsNotEditable
            , "Type", Property::kIsNotEditable);
        for (uint32_t i = 0; i < song.tracks.size(); ++i)
        {
            // the voices of a track can be shared by several instruments
            auto& track = song.tracks[i];
            const sointu::Instrument* lastInstrument = nullptr;
            std::string instruments;
            for (uint32_t j = 0; j < track.numVoices; ++j)
            {
                auto* instrument = song.GetInstrument(song.GetFirstVoice(i) + j);
                if (instrument && instrument != lastInstrument)
                {
                    if (!instruments.empty())
                        instruments += ", ";
                    instruments += instrument->name;
                    lastInstrument = instrument;
                }
            }
            property->Add(std::to_string(i + 1).c_str(), Property::kIsNotEditable
                , instruments.c_str(), Property::kIsNotEditable
                , std::to_string(track.numVoices).c_str(), Property::kIsNotEditable
                , std::to_string(track.patterns.size()).c_str(), Property::kIsNotEditable
                , track.isEffect ? "effect" : "note", Property::kIsNotEditable);
        }
        // push property comments
        property = m_properties.Push();
        property->label = "Comments";
        auto comments = GetComments();
        property->data.Add(pcCast<uint8_t>(comments.c_str()), uint32_t(comments.size() + 1));
    }

    uint32_t ReplaySointu::GetDurationMs() const
    {
        return uint32_t(m_player->GetNumFrames() * 1000ull / kSampleRate);
    }

    uint32_t ReplaySointu::GetNumSubsongs() const
    {
        return 1;
    }

    std::string ReplaySointu::GetExtraInfo() const
    {
        std::string info;
        for (auto& instrument : m_player->GetSong().instruments)
        {
            if (instrument.name.empty())
                continue;
            if (!info.empty())
                info += "\n";
            info += instrument.name;
        }

        const auto comments = GetComments();
        if (!comments.empty())
        {
            if (!info.empty())
                info += "\n\n";
            info += comments;
        }

        if (m_player->IsMissingSamples())
            info += "\n\nWarning: gm.dls isn't found, so the sample oscillators are silent";

        return info;
    }

    std::string ReplaySointu::GetInfo() const
    {
        auto& song = m_player->GetSong();
        std::string info;
        info = std::to_string(song.tracks.size());
        info += song.tracks.size() > 1 ? " tracks" : " track";
        info += "\n";
        info += std::to_string(song.instruments.size());
        info += song.instruments.size() > 1 ? " instruments / " : " instrument / ";
        info += std::to_string(song.GetNumVoices());
        info += song.GetNumVoices() > 1 ? " voices" : " voice";
        info += "\nSointu 0.6.0";
        return info;
    }

    const Replay::Properties& ReplaySointu::BuildProperties()
    {
        // build realtime basic info
        auto& property = m_properties[0];
        property.numEntries = 0;
        property.data.Clear();

        auto& song = m_visuals->GetSong();
        const auto addNumber = [&](const char* label, uint32_t number)
        {
            property.Add(label, Property::kIsNotEditable, std::to_string(number).c_str(), Property::kIsNotEditable);
        };

        addNumber("Tracks", uint32_t(song.tracks.size()));
        addNumber("Instruments", uint32_t(song.instruments.size()));
        addNumber("Voices", song.GetNumVoices());
        addNumber("Units", song.GetNumUnits());
        addNumber("Tempo", song.bpm);
        addNumber("Rows per Beat", song.rowsPerBeat);
        addNumber("Orders", song.numOrders);
        addNumber("Order", m_visuals->GetOrder());
        addNumber("Row", m_visuals->GetRow());

        return m_properties;
    }

    Replay::Patterns ReplaySointu::UpdatePatterns(uint32_t numSamples, uint32_t numLines, uint32_t charWidth, uint32_t spaceWidth, Patterns::Flags flags)
    {
        m_visuals->Skip(numSamples);

        if (!ms_patterns && !(flags & Patterns::kEnablePatterns)) // kEnablePatterns has priority over internal flag
            return {};

        // there are only notes in the tracks
        auto& song = m_visuals->GetSong();
        const auto numTracks = uint32_t(song.tracks.size());

        Patterns patterns;
        patterns.lines.Reserve(65536);
        patterns.sizes.Resize(numLines);
        patterns.currentLine = m_visuals->GetRow();
        patterns.width = numTracks * 3 * charWidth + (numTracks - 1) * spaceWidth;
        uint16_t size = uint16_t(numTracks * 4 - 1);
        if (flags & Patterns::kEnableRowNumbers)
        {
            patterns.width += 4 * charWidth;
            size += uint16_t(4);
        }

        const auto addText = [&](const char* text, uint32_t numChars, Patterns::ColorIndex color)
        {
            if (flags & Patterns::kEnableColors)
                patterns.lines.Add(char(0x80 | color));
            patterns.lines.Add(text, numChars);
        };

        const auto order = m_visuals->GetOrder();
        const auto numRows = int32_t(song.rowsPerPattern);
        auto currentRow = patterns.currentLine - int32_t(numLines) / 2;

        for (uint32_t line = 0; line < numLines; currentRow++, line++)
        {
            if (currentRow >= 0 && currentRow < numRows)
            {
                char buf[16];
                if (flags & Patterns::kEnableRowNumbers)
                {
                    sprintf(buf, "%03d\x7f", currentRow % 1000);
                    addText(buf, 4, Patterns::kColorDefault);
                }

                for (uint32_t i = 0;;)
                {
                    auto& track = song.tracks[i];
                    const auto note = track.GetNote(order, currentRow);
                    if (note == sointu::Track::kHold)
                        addText("...", 3, Patterns::kColorEmpty);
                    else if (note == sointu::Track::kNoteOff)
                        addText("===", 3, Patterns::kColorEmpty);
                    else if (track.isEffect)
                    {
                        sprintf(buf, "x%02X", note);
                        addText(buf, 3, Patterns::kColorVolume);
                    }
                    else
                        addText(GetNoteName(note).c_str(), 3, Patterns::kColorText);

                    if (++i == numTracks)
                        break;
                    patterns.lines.Add(' ');
                }

                patterns.sizes[line] = size;
            }
            else
                patterns.sizes[line] = 0;
            patterns.lines.Add('\0');
        }

        return patterns;
    }

    std::string ReplaySointu::GetNoteName(uint8_t note)
    {
        // same as sointu: the first octaves are Y and Z, and the last ones are A, B...
        static const char* const names[] = { "C-", "C#", "D-", "D#", "E-", "F-", "F#", "G-", "G#", "A-", "A#", "B-" };
        static const char octaves[] = "YZ0123456789ABCDEFGHIJ";
        return std::string(names[note % 12]) + octaves[note / 12];
    }

    std::string ReplaySointu::GetComments() const
    {
        std::string comments;
        const auto addComment = [&](const std::string& name, const std::string& comment)
        {
            const auto length = comment.find_last_not_of(" \r\n") + 1;
            if (length == 0)
                return;
            if (!comments.empty())
                comments += "\n";
            comments += name;
            comments += ": ";
            comments += comment.substr(0, length);
        };
        for (auto& instrument : m_player->GetSong().instruments)
        {
            addComment(instrument.name, instrument.comment);
            for (auto& unit : instrument.units)
                addComment(instrument.name + (unit.type.empty() ? "" : "/" + unit.type), unit.comment);
        }
        return comments;
    }
}
// namespace rePlayer
