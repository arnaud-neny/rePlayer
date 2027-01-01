#include "ReplayDreamStation.h"
#include "DreamPlayer/DreamPlayer.h"

#include <Audio/AudioTypes.inl.h>
#include <Core/String.h>
#include <Core/Window.inl.h>
#include <Imgui.h>
#include <ReplayDll.h>

#include <algorithm>
#include <ranges>

namespace rePlayer
{
    ReplayPlugin g_replayPlugin = {
        .replayId = eReplay::DreamStation,
        .name = "Dream Station",
        .extensions = "dss",
        .about = "Dream Station\nCopyright (c) 1997-2007 Audio Simulation"
            "\nCopyright (c) 2027 Arnaud Neny (Claude's reversed engineering)",
        .settings = "Dream Station",
        .init = ReplayDreamStation::Init,
        .load = ReplayDreamStation::Load,
        .displaySettings = ReplayDreamStation::DisplaySettings,
        .editMetadata = ReplayDreamStation::Settings::Edit
    };

    bool ReplayDreamStation::Init(SharedContexts* ctx, Window& window)
    {
        ctx->Init();

        window.RegisterSerializedData(ms_bassBoost, "ReplayDreamStationBassBoost");
        window.RegisterSerializedData(ms_trebleLimiter, "ReplayDreamStationTrebleLimiter");
        window.RegisterSerializedData(ms_lateBlockFix, "ReplayDreamStationLateBlockFix");
        window.RegisterSerializedData(ms_patterns, "ReplayDreamStationPatterns");

        return false;
    }

    Replay* ReplayDreamStation::Load(io::Stream* stream, CommandBuffer /*metadata*/)
    {
        // check header
        uint8_t header[8] = {};
        if (stream->Read(header, sizeof(header)) != sizeof(header) || !dream::Song::IsValid(header, sizeof(header)))
            return nullptr;
        stream->Seek(0, io::Stream::kSeekBegin);

        auto data = stream->Read();
        auto* player = dream::Player::Create(data.Items(), data.Size());
        if (player == nullptr)
            return nullptr;

        return new ReplayDreamStation(player);
    }

    bool ReplayDreamStation::DisplaySettings()
    {
        bool changed = false;
        const char* const states[] = { "Disable", "Enable" };
        changed |= ImGui::Combo("Bass & Treble Boost", &ms_bassBoost, states, NumItemsOf(states));
        changed |= ImGui::Combo("Treble Limiter", &ms_trebleLimiter, states, NumItemsOf(states));
        changed |= ImGui::Combo("Mixer Late Block Fix", &ms_lateBlockFix, states, NumItemsOf(states));
        changed |= ImGui::Combo("Show Patterns", &ms_patterns, states, NumItemsOf(states));
        return changed;
    }

    void ReplayDreamStation::Settings::Edit(ReplayMetadataContext& context)
    {
        Settings dummy;
        auto* entry = context.metadata.Find<Settings>(&dummy);

        ComboOverride("BassBoost", GETSET(entry, overrideBassBoost), GETSET(entry, bassBoost),
            ms_bassBoost, "Bass & Treble Boost: Disable", "Bass & Treble Boost: Enable");
        ComboOverride("TrebleLimiter", GETSET(entry, overrideTrebleLimiter), GETSET(entry, trebleLimiter),
            ms_trebleLimiter, "Treble Limiter: Disable", "Treble Limiter: Enable");
        ComboOverride("LateBlockFix", GETSET(entry, overrideLateBlockFix), GETSET(entry, lateBlockFix),
            ms_lateBlockFix, "Mixer Late Block Fix: Disable", "Mixer Late Block Fix: Enable");

        context.metadata.Update(entry, entry->value == 0);
    }

    // both are disabled by default in the tracker
    int32_t ReplayDreamStation::ms_bassBoost = 0;
    int32_t ReplayDreamStation::ms_trebleLimiter = 0;
    // not in the tracker, so disabled by default to be identical to it
    int32_t ReplayDreamStation::ms_lateBlockFix = 0;
    int32_t ReplayDreamStation::ms_patterns = 1;

    ReplayDreamStation::~ReplayDreamStation()
    {
        delete m_visuals;
        delete m_player;
    }

    ReplayDreamStation::ReplayDreamStation(dream::Player* player)
        : Replay(eExtension::_dss, eReplay::DreamStation)
        , m_player(player)
        , m_visuals(player->Clone())
    {
        static_assert(kSampleRate == dream::kSampleRate);
    }

    uint32_t ReplayDreamStation::Render(StereoSample* output, uint32_t numSamples)
    {
        static_assert(sizeof(StereoSample) == sizeof(dream::Frame));
        const bool hasEnded = m_player->HasEnded();
        const auto numRenderedSamples = m_player->Render(pCast<dream::Frame>(output), numSamples);
        if (hasEnded && numRenderedSamples == 0)
            m_restartPosition = m_numRenderedSamples;
        m_numRenderedSamples += numRenderedSamples;
        return numRenderedSamples;
    }

    void ReplayDreamStation::ResetPlayback()
    {
        m_player->Reset();
        m_visuals->Reset();
        m_numRenderedSamples = 0;
        m_numVisualSamples = 0;
        m_restartPosition = 0;
    }

    void ReplayDreamStation::ApplySettings(const CommandBuffer metadata)
    {
        auto* settings = metadata.Find<Settings>();
        m_player->EnableBassBoost((settings && settings->overrideBassBoost) ? settings->bassBoost : ms_bassBoost != 0);
        m_player->EnableTrebleLimiter((settings && settings->overrideTrebleLimiter) ? settings->trebleLimiter : ms_trebleLimiter != 0);
        m_player->EnableLateBlockFix((settings && settings->overrideLateBlockFix) ? settings->lateBlockFix : ms_lateBlockFix != 0);
    }

    void ReplayDreamStation::SetSubsong(uint32_t subsongIndex)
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
        property->numColumns = 8;
        property->Add("#", Property::kIsNotEditable
            , "Name", Property::kIsNotEditable
            , "Channel", Property::kIsNotEditable
            , "Oscillator 1", Property::kIsNotEditable
            , "Oscillator 2", Property::kIsNotEditable
            , "Oscillator 3", Property::kIsNotEditable
            , "Filter", Property::kIsNotEditable
            , "LFO", Property::kIsNotEditable);
        for (uint32_t i = 1; i < dream::kNumInstruments; ++i)
        {
            if (!song.IsInstrumentUsed(i))
                continue;

            const auto getName = [](auto&& names, uint32_t index) { return index < NumItemsOf(names) ? names[index] : ""; };
            const auto getParam = [&](dream::Param param) { return song.instruments[param][i]; };
            static const char* const oscillators[] = { "", "sine", "triangle", "saw", "pulse", "noise", "sample" };
            static const char* const filters[] = { "", "LP 12dB", "LP 24dB", "HP 12dB", "BP 12dB", "LP 24dB+" };
            static const char* const waves[] = { "", "sine", "saw", "square", "random" };

            const bool hasOsc2 = getParam(dream::kOsc2On) != 0;
            const bool hasOsc3 = hasOsc2 && getParam(dream::kOsc3On) != 0;
            property->Add(std::to_string(i).c_str(), Property::kIsNotEditable
                , song.instrumentNames[i].c_str(), Property::kIsEditable
                , std::to_string(getParam(dream::kMixerChannel)).c_str(), Property::kIsNotEditable
                , getName(oscillators, getParam(dream::kOsc1Type)), Property::kIsNotEditable
                , getName(oscillators, hasOsc2 ? getParam(dream::kOsc2Type) : 0), Property::kIsNotEditable
                , getName(oscillators, hasOsc3 ? getParam(dream::kOsc3Type) : 0), Property::kIsNotEditable
                , getName(filters, getParam(dream::kFilterOn) ? getParam(dream::kFilterType) : 0), Property::kIsNotEditable
                , getName(waves, getParam(dream::kLfoOn) ? getParam(dream::kLfoWave) : 0), Property::kIsNotEditable);
        }
        // push property mixer
        property = m_properties.Push();
        property->label = "Mixer";
        property->numColumns = 6;
        property->Add("Channel", Property::kIsNotEditable
            , "Volume", Property::kIsNotEditable
            , "Pan", Property::kIsNotEditable
            , "Send 1", Property::kIsNotEditable
            , "Send 2", Property::kIsNotEditable
            , "Mute", Property::kIsNotEditable);
        for (uint32_t i = 0; i < dream::kNumChannels; ++i)
        {
            auto& channel = song.channels[i];
            property->Add(std::to_string(i + 1).c_str(), Property::kIsNotEditable
                , std::to_string(channel.volume).c_str(), Property::kIsNotEditable
                , std::to_string(channel.pan).c_str(), Property::kIsNotEditable
                , std::to_string(channel.sends[0]).c_str(), Property::kIsNotEditable
                , std::to_string(channel.sends[1]).c_str(), Property::kIsNotEditable
                , channel.mute ? "yes" : "", Property::kIsNotEditable);
        }
        // push property samples
        property = m_properties.Push();
        property->label = "Samples";
        if (!song.samples.empty())
        {
            property->numColumns = 4;
            property->Add("#", Property::kIsNotEditable
                , "Name", Property::kIsNotEditable
                , "Size", Property::kIsNotEditable
                , "Loop Start", Property::kIsNotEditable);
            for (size_t i = 0; i < song.samples.size(); ++i)
            {
                auto& sample = song.samples[i];
                property->Add(std::to_string(i + 1).c_str(), Property::kIsNotEditable
                    , sample.name.c_str(), Property::kIsEditable
                    , std::to_string(sample.length).c_str(), Property::kIsNotEditable
                    , sample.loopStart < sample.length ? std::to_string(sample.loopStart).c_str() : "", Property::kIsNotEditable);
            }
        }
        else
            property->data.Add(0);
        // push property comments
        property = m_properties.Push();
        property->label = "Comments";
        property->data.Add(pcCast<uint8_t>(song.comment.c_str()), uint32_t(song.comment.size() + 1));
    }

    uint32_t ReplayDreamStation::GetDurationMs() const
    {
        return uint32_t(m_player->GetNumFrames() * 1000ull / kSampleRate);
    }

    uint32_t ReplayDreamStation::GetNumSubsongs() const
    {
        return 1;
    }

    std::string ReplayDreamStation::GetExtraInfo() const
    {
        auto& song = m_player->GetSong();
        std::string info;
        info = "Title: ";
        info += song.title;
        info += "\nAuthor: ";
        info += song.author;
        if (!song.comment.empty())
        {
            info += "\n\n";
            info += song.comment;
        }
        return info;
    }

    std::string ReplayDreamStation::GetInfo() const
    {
        auto& song = m_player->GetSong();
        std::string info;
        info = std::to_string(song.GetNumTracks());
        info += song.GetNumTracks() > 1 ? " channels" : " channel";
        info += "\n";
        const auto numInstruments = std::ranges::count_if(std::views::iota(1u, dream::kNumInstruments), [&](uint32_t i) { return song.IsInstrumentUsed(i); });
        info += std::to_string(numInstruments);
        info += numInstruments > 1 ? " instruments" : " instrument";
        if (!song.samples.empty())
        {
            info += " / ";
            info += std::to_string(song.samples.size());
            info += song.samples.size() > 1 ? " samples" : " sample";
        }
        info += "\nDream Station";
        return info;
    }

    const Replay::Properties& ReplayDreamStation::BuildProperties()
    {
        // build realtime basic info
        auto& song = m_visuals->GetSong();
        auto& property = m_properties[0];
        property.numEntries = 0;
        property.data.Clear();

        const auto addNumber = [&](const char* label, uint32_t number)
        {
            property.Add(label, Property::kIsNotEditable, std::to_string(number).c_str(), Property::kIsNotEditable);
        };
        addNumber("Channels", song.GetNumTracks());
        addNumber("Tempo", song.tempo);
        for (uint32_t i = 0; i < dream::kNumEffects; ++i)
        {
            const auto type = dream::Effect::GetType(i, song.effects[i].type);
            property.Add(("Effect " + std::to_string(i + 1)).c_str(), Property::kIsNotEditable
                , type == dream::Effect::Type::kNone ? "off" : dream::Effect::GetName(type), Property::kIsNotEditable);
        }
        // each track has its own position, as a pattern can be broken on some of them only
        // the values are padded to be aligned between the lines, with the same width during the whole song
        uint32_t maxValue = std::max(song.numSteps, uint32_t(song.patterns.size())) - 1;
        for (uint32_t i = 0; i < dream::kMaxOrders; ++i)
        {
            if (song.orders[i] < song.patterns.size())
                maxValue = std::max(maxValue, i);
        }
        const auto width = int32_t(std::to_string(maxValue).size());
        std::string orders, patterns, rows;
        for (uint32_t i = 0; i < dream::kNumTracks; ++i)
        {
            if (!song.IsTrackUsed(i))
                continue;

            const bool isPlaying = m_visuals->IsPlaying(i);
            const auto order = m_visuals->GetOrder(i);
            const auto addValue = [&](std::string& values, uint32_t value)
            {
                char buf[16];
                sprintf(buf, "%*s", width, isPlaying ? std::to_string(value).c_str() : "-");
                if (!values.empty())
                    values += ',';
                values += buf;
            };
            addValue(orders, order);
            addValue(patterns, song.orders[order]);
            addValue(rows, m_visuals->GetStep(i));
        }
        property.Add("Orders", Property::kIsNotEditable, orders.c_str(), Property::kIsNotEditable);
        property.Add("Patterns", Property::kIsNotEditable, patterns.c_str(), Property::kIsNotEditable);
        property.Add("Rows", Property::kIsNotEditable, rows.c_str(), Property::kIsNotEditable);

        return m_properties;
    }

    Replay::Patterns ReplayDreamStation::UpdatePatterns(uint32_t numSamples, uint32_t numLines, uint32_t charWidth, uint32_t spaceWidth, Patterns::Flags flags)
    {
        SkipVisuals(numSamples);

        if (!ms_patterns && !(flags & Patterns::kEnablePatterns)) // kEnablePatterns has priority over internal flag
            return {};

        auto& song = m_visuals->GetSong();
        uint32_t tracks[dream::kNumTracks];
        uint32_t numTracks = 0;
        for (uint32_t i = 0; i < dream::kNumTracks; i++)
        {
            if (song.IsTrackUsed(i))
                tracks[numTracks++] = i;
        }

        // the instruments and the volumes are set by the commands
        Patterns patterns;
        patterns.lines.Reserve(65536);
        patterns.sizes.Resize(numLines);
        patterns.currentLine = m_visuals->GetStep(GetMainTrack());
        uint16_t size = uint16_t(numTracks * 4 - 1);
        if (flags & Patterns::kEnableEffects)
        {
            patterns.width = (numTracks * 4 - 1) * charWidth + numTracks * 2 * (3 * charWidth + spaceWidth);
            size += uint16_t(numTracks * 2 * 4);
        }
        else
            patterns.width = numTracks * 3 * charWidth + (numTracks - 1) * spaceWidth;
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

        const auto numSteps = int32_t(song.numSteps);
        auto lineOffset = -int32_t(numLines) / 2;
        for (uint32_t line = 0; line < numLines; lineOffset++, line++)
        {
            const auto currentStep = patterns.currentLine + lineOffset;
            if (currentStep >= 0 && currentStep < numSteps)
            {
                char buf[16];
                if (flags & Patterns::kEnableRowNumbers)
                {
                    sprintf(buf, "%03d\x7f", currentStep % 1000);
                    addText(buf, 4, Patterns::kColorDefault);
                }

                for (uint32_t i = 0;;)
                {
                    // the tracks can be at different positions as a pattern can be broken on some of them only
                    const auto track = tracks[i];
                    const auto step = int32_t(m_visuals->GetStep(track)) + lineOffset;
                    const auto* pattern = m_visuals->IsPlaying(track) ? m_visuals->GetPattern(track) : nullptr;
                    dream::Cell cell = { {}, {}, dream::Cell::kNoNote };
                    if (pattern != nullptr && step >= 0 && step < numSteps)
                        cell = song.GetCell(pattern, track, step);

                    if (cell.note < dream::Cell::kNumNotes)
                        addText(GetNoteName(cell.note).c_str(), 3, Patterns::kColorText);
                    else if (cell.note >= dream::Cell::kSlide && cell.note <= dream::Cell::kLastSlide)
                        addText(GetNoteName(cell.note - dream::Cell::kSlide).c_str(), 3, Patterns::kColorPitch);
                    else if (cell.note == dream::Cell::kPatternBreak)
                        addText("---", 3, Patterns::kColorGlobal);
                    else
                        addText(cell.note == dream::Cell::kNoteOff ? "===" : cell.note == dream::Cell::kNoteKill ? "^^^" : "...", 3, Patterns::kColorEmpty);

                    if (flags & Patterns::kEnableEffects)
                    {
                        for (uint32_t j = 0; j < NumItemsOf(cell.commands); j++)
                        {
                            patterns.lines.Add(' ');
                            if (const auto command = cell.commands[j])
                            {
                                // same letters as the tracker
                                static const char letters[] = ".TISBVkmPFGE12OX";
                                sprintf(buf, "%c%02u", letters[command & 15], cell.params[j] % 100u);
                                addText(buf, 3, GetCommandColor(command));
                            }
                            else
                                addText("...", 3, Patterns::kColorEmpty);
                        }
                    }

                    if (++i == numTracks)
                        break;
                    patterns.lines.Add(flags & Patterns::kEnableEffects ? '\x7f' : ' ');
                }

                patterns.sizes[line] = size;
            }
            else
                patterns.sizes[line] = 0;
            patterns.lines.Add('\0');
        }

        return patterns;
    }

    void ReplayDreamStation::SkipVisuals(uint32_t numSamples)
    {
        const auto restartPosition = m_restartPosition.load();
        if (restartPosition != 0 && m_numVisualSamples + numSamples >= restartPosition)
        {
            m_visuals->Reset();
            numSamples = uint32_t(m_numVisualSamples + numSamples - restartPosition);
            m_numVisualSamples = restartPosition;
            m_restartPosition = 0;
        }
        m_visuals->Skip(numSamples);
        m_numVisualSamples += numSamples;
    }

    uint32_t ReplayDreamStation::GetMainTrack() const
    {
        // the first one still playing
        auto& song = m_visuals->GetSong();
        uint32_t mainTrack = dream::kNumTracks;
        for (uint32_t i = 0; i < dream::kNumTracks; i++)
        {
            if (!song.IsTrackUsed(i))
                continue;
            if (m_visuals->IsPlaying(i))
                return i;
            mainTrack = std::min(mainTrack, i);
        }
        return mainTrack;
    }

    std::string ReplayDreamStation::GetNoteName(uint32_t note)
    {
        static const char* const names[] = { "C-", "C#", "D-", "D#", "E-", "F-", "F#", "G-", "G#", "A-", "A#", "B-" };
        return names[note % 12] + std::to_string(note / 12);
    }

    Replay::Patterns::ColorIndex ReplayDreamStation::GetCommandColor(uint8_t command)
    {
        switch (command)
        {
        case dream::kCommandTranspose:
        case dream::kCommandSlide:
        case dream::kCommandVibrato:
            return Patterns::kColorPitch;
        case dream::kCommandInstrument:
        case dream::kCommandPan:
            return Patterns::kColorInstrument;
        case dream::kCommandVolume:
        case dream::kCommandVolumeUp:
        case dream::kCommandVolumeDown:
        case dream::kCommandAmpGain:
            return Patterns::kColorVolume;
        case dream::kCommandSend1:
        case dream::kCommandSend2:
            return Patterns::kColorGlobal;
        }
        return Patterns::kColorText;
    }
}
// namespace rePlayer
