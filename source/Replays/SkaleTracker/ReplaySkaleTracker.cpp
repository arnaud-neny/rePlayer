#include "ReplaySkaleTracker.h"
#include "SkalePlayer/SkalePlayer.h"

#include <Audio/AudioTypes.inl.h>
#include <Core/String.h>
#include <Core/Window.inl.h>
#include <Imgui.h>
#include <ReplayDll.h>

#include <bit>

namespace rePlayer
{
    ReplayPlugin g_replayPlugin = {
        .replayId = eReplay::SkaleTracker,
        .name = "Skale Tracker",
        .extensions = "skm",
        .about = "Skale Tracker 0.81\nCopyright (c) 2005 Ruben Ramos Salvador aka Baktery/Chanka"
            "\nCopyright (c) 2026 Arnaud Neny (Claude's reversed engineering)",
        .settings = "Skale Tracker 0.81",
        .init = ReplaySkaleTracker::Init,
        .load = ReplaySkaleTracker::Load,
        .displaySettings = ReplaySkaleTracker::DisplaySettings,
        .editMetadata = ReplaySkaleTracker::Settings::Edit
    };

    bool ReplaySkaleTracker::Init(SharedContexts* ctx, Window& window)
    {
        ctx->Init();

        window.RegisterSerializedData(ms_useEffectG, "ReplaySkaleTrackerUseEffectG");
        window.RegisterSerializedData(ms_patterns, "ReplaySkaleTrackerPatterns");

        return false;
    }

    Replay* ReplaySkaleTracker::Load(io::Stream* stream, CommandBuffer /*metadata*/)
    {
        // check header
        uint8_t header[13] = {};
        if (stream->Read(header, sizeof(header)) != sizeof(header) || !skale::Song::IsValid(header, sizeof(header)))
            return nullptr;
        stream->Seek(0, io::Stream::kSeekBegin);

        auto data = stream->Read();
        auto* player = skale::Player::Create(data.Items(), data.Size());
        if (player == nullptr)
            return nullptr;

        return new ReplaySkaleTracker(player);
    }

    bool ReplaySkaleTracker::DisplaySettings()
    {
        bool changed = false;
        const char* const useEffectG[] = { "Disable", "Enable" };
        changed |= ImGui::Combo("Effect G (FX On/Off)", &ms_useEffectG, useEffectG, NumItemsOf(useEffectG));
        const char* const patterns[] = { "Disable", "Enable" };
        changed |= ImGui::Combo("Show Patterns", &ms_patterns, patterns, NumItemsOf(patterns));
        return changed;
    }

    void ReplaySkaleTracker::Settings::Edit(ReplayMetadataContext& context)
    {
        Settings dummy;
        auto* entry = context.metadata.Find<Settings>(&dummy);
        if (!entry->IsValid())
            entry = &dummy; // the old one is removed by the update

        ComboOverride("UseEffectG", GETSET(entry, overrideUseEffectG), GETSET(entry, useEffectG),
            ms_useEffectG, "Effect G (FX On/Off): Disable", "Effect G (FX On/Off): Enable");

        context.metadata.Update(entry, entry->value == 0);
    }

    int32_t ReplaySkaleTracker::ms_useEffectG = 0;
    int32_t ReplaySkaleTracker::ms_patterns = 1;

    ReplaySkaleTracker::~ReplaySkaleTracker()
    {
        delete m_visuals;
        delete m_player;
    }

    ReplaySkaleTracker::ReplaySkaleTracker(skale::Player* player)
        : Replay(eExtension::_skm, eReplay::SkaleTracker)
        , m_player(player)
        , m_visuals(player->Clone())
    {
        UpdateWarnings();
    }

    uint32_t ReplaySkaleTracker::Render(StereoSample* output, uint32_t numSamples)
    {
        static_assert(sizeof(StereoSample) == sizeof(skale::Frame));
        return m_player->Render(pCast<skale::Frame>(output), numSamples);
    }

    void ReplaySkaleTracker::ResetPlayback()
    {
        m_player->Reset();
        m_visuals->Reset();
    }

    void ReplaySkaleTracker::ApplySettings(const CommandBuffer metadata)
    {
        auto* settings = metadata.Find<Settings>();
        const bool useEffectG = (settings && settings->IsValid() && settings->overrideUseEffectG) ? settings->useEffectG : ms_useEffectG != 0;
        if (useEffectG != m_player->IsUsingEffectG())
        {
            m_player->UseEffectG(useEffectG);
            UpdateWarnings();
        }
    }

    void ReplaySkaleTracker::SetSubsong(uint32_t subsongIndex)
    {
        m_subsongIndex = subsongIndex;
        m_player->SetSubsong(subsongIndex);
        m_visuals->SetSubsong(subsongIndex);

        auto& song = m_player->GetSong();
        char buf[64];

        const auto getFilename = [](const std::string& path)
        {
            return path.c_str() + path.find_last_of("/\\") + 1;
        };
        const auto addPlugin = [&](Property* property, uint32_t index, const std::string& name, const std::string& path, float volume, float pan)
        {
            sprintf(buf, "%u", index + 1);
            property->Add(buf, Property::kIsNotEditable
                , name.c_str(), Property::kIsEditable
                , getFilename(path), Property::kIsNotEditable);
            sprintf(buf, "%.2f", volume);
            property->Add(buf, Property::kIsNotEditable);
            sprintf(buf, "%.2f", pan);
            property->Add(buf, Property::kIsNotEditable);
        };

        // clear properties
        m_properties.Clear();
        // push empty property info
        auto* property = m_properties.Push();
        property->label = "Info";
        property->numColumns = 2;
        // push property samples
        property = m_properties.Push();
        property->label = "Samples";
        for (uint32_t i = 0; i < skale::kMaxInstruments; ++i)
        {
            auto* instrument = song.GetInstrument(i);
            for (uint32_t j = 0; instrument && j < skale::Instrument::kMaxSamples; ++j)
            {
                // the samples without data are often used to write a message
                auto* sample = instrument->samples[j].get();
                if (sample == nullptr || (sample->numValues == 0 && !sample->isIncomplete && sample->name.find_first_not_of(' ') == std::string::npos))
                    continue;

                if (property->numColumns == 0)
                {
                    property->numColumns = 11;
                    property->Add("#", Property::kIsNotEditable
                        , "Name", Property::kIsNotEditable
                        , "Format", Property::kIsNotEditable
                        , "Frames", Property::kIsNotEditable
                        , "Volume", Property::kIsNotEditable
                        , "Pan", Property::kIsNotEditable
                        , "Fine Tune", Property::kIsNotEditable
                        , "Relative Note", Property::kIsNotEditable
                        , "Loop", Property::kIsNotEditable
                        , "Loop Start", Property::kIsNotEditable
                        , "Loop End", Property::kIsNotEditable);
                }

                const auto addNumber = [&](bool isVisible, int32_t value)
                {
                    sprintf(buf, "%d", value);
                    property->Add(isVisible ? buf : "", Property::kIsNotEditable);
                };
                static const char* const formats[] = { "", "float", "16bit", "8bit", "ogg" };
                static const char* const loops[] = { "", "forward", "ping-pong" };
                const bool hasValues = sample->numValues != 0;
                const bool hasLoop = hasValues && sample->loopType != skale::Sample::kNoLoop;
                const int32_t numChannels = sample->isStereo ? 2 : 1;
                std::string format = hasValues ? formats[sample->format] : "";
                if (hasValues && sample->isStereo)
                    format += " stereo";

                sprintf(buf, "%02X:%02u", i + 1, j);
                property->Add(buf, Property::kIsNotEditable
                    , sample->name.c_str(), Property::kIsEditable
                    , format.c_str(), Property::kIsNotEditable);
                addNumber(hasValues, sample->numValues / numChannels);
                addNumber(hasValues, sample->volume);
                addNumber(hasValues, sample->pan);
                addNumber(hasValues, sample->fineTune);
                // like in the tracker, this is the note heard when playing a C-4
                const int32_t relativeNote = sample->relativeNote + 4 * 12;
                if (relativeNote >= 0 && relativeNote < 128)
                    property->Add(hasValues ? GetNoteName(relativeNote).c_str() : "", Property::kIsNotEditable);
                else
                    addNumber(hasValues, sample->relativeNote);
                property->Add(hasLoop ? loops[sample->loopType] : "", Property::kIsNotEditable);
                addNumber(hasLoop, sample->loopStart / numChannels);
                addNumber(hasLoop, sample->loopEnd / numChannels);
            }
        }
        if (property->numColumns == 0)
            property->data.Add(0);
        // push property instruments
        property = m_properties.Push();
        property->label = "Instruments";
        if (song.GetNumInstruments())
        {
            static const char* const names[] = {
                "#", "Name", "Source", "Volume", "Pan", "Transpose", "Fine Tune", "Fade Out", "New Note", "Envelopes",
                // only displayed when at least one instrument uses it
                "Keys", "Filter", "LFO", "Equalizer", "Sends", "Groups", "Output", "Commands"
            };
            static constexpr uint32_t kNumFixedColumns = 10;
            static constexpr uint32_t kNumColumns = NumItemsOf(names);

            uint32_t columns = (1 << kNumFixedColumns) - 1;
            std::vector<std::string> cells(names, names + kNumColumns);
            const auto addCell = [&](const std::string& cell, const char* defaultCell = "")
            {
                if (cell != defaultCell)
                    columns |= 1 << (cells.size() % kNumColumns);
                cells.push_back(cell);
            };
            const auto addItem = [](std::string& items, const char* item)
            {
                if (!items.empty())
                    items += ",";
                items += item;
            };

            for (uint32_t i = 0; i < skale::kMaxInstruments; ++i)
            {
                auto* instrument = song.GetInstrument(i);
                if (instrument == nullptr)
                    continue;

                sprintf(buf, "%02X", i + 1);
                addCell(buf);
                addCell(instrument->name);

                std::string source;
                if (auto numSamples = instrument->GetNumSamples())
                {
                    sprintf(buf, numSamples > 1 ? "%u samples" : "%u sample", numSamples);
                    addItem(source, buf);
                }
                if (!instrument->synth.empty())
                    addItem(source, getFilename(instrument->synth));
                if (instrument->isMidi)
                    addItem(source, "midi");
                addCell(source);

                sprintf(buf, "%.2f", instrument->volume);
                addCell(buf);
                sprintf(buf, "%.2f", instrument->pan);
                addCell(buf);
                addCell(std::to_string(instrument->transpose));
                addCell(std::to_string(instrument->fineTune));
                addCell(std::to_string(instrument->fadeOut));
                addCell(instrument->newNoteAction == 1 ? "continue" : "cut");

                std::string envelopes;
                for (uint32_t type = 0; type < skale::Instrument::kNumEnvelopeTypes; ++type)
                {
                    static const char* const types[] = { "vol", "pan", "cutoff", "resonance" };
                    for (auto& envelope : instrument->envelopes[type])
                    {
                        if (envelope.isEnabled)
                        {
                            addItem(envelopes, types[type]);
                            break;
                        }
                    }
                }
                addCell(envelopes);

                // samples depending on the velocity, played together, or always with the same note
                std::string keys;
                size_t numLayers = 0;
                uint32_t numLayerSamples = 0;
                bool isFixed = false;
                for (auto& key : instrument->keys)
                {
                    numLayers = Max(numLayers, key.layers.size());
                    for (auto& layer : key.layers)
                        numLayerSamples = Max(numLayerSamples, uint32_t(layer.numSamples));
                    isFixed |= key.isFixed;
                }
                if (numLayers > 1)
                    addItem(keys, (std::to_string(numLayers) + " layers").c_str());
                if (numLayerSamples > 1)
                    addItem(keys, (std::to_string(numLayerSamples) + " stacked").c_str());
                if (isFixed)
                    addItem(keys, "fixed");
                addCell(keys);

                auto& filter = instrument->filter;
                std::string filterCell, lfoCell;
                if (filter.isEnabled)
                {
                    static const char* const types[] = { "none", "LPF 2P", "LPF", "LPF 2", "Bandpass", "Notch", "LPF 3", "Allpass", "DC Removal" };
                    sprintf(buf, "%s %gHz %.2g", types[filter.type < NumItemsOf(types) ? filter.type : 0], filter.cutoff, filter.resonance);
                    filterCell = buf;
                    if (filter.lfoType != skale::Instrument::kLfoNone && filter.lfoType <= skale::Instrument::kLfoRandom)
                    {
                        static const char* const lfoTypes[] = { "", "sine", "square", "ramp up", "ramp down", "random" };
                        sprintf(buf, "%s %gHz /%g @%g", lfoTypes[filter.lfoType], filter.lfoDepth, filter.lfoPeriod, filter.lfoPhase);
                        lfoCell = buf;
                    }
                }
                addCell(filterCell);
                addCell(lfoCell);

                std::string equalizer;
                for (auto& band : instrument->equalizer)
                {
                    if (band.isEnabled)
                    {
                        sprintf(buf, "%gHz %+.3gdB", band.frequency, band.gain * 25.0f);
                        addItem(equalizer, buf);
                    }
                }
                addCell(equalizer);

                std::string sends;
                for (uint32_t effect = 0; effect < skale::kMaxEffects; ++effect)
                {
                    if (instrument->sends[effect].isEnabled)
                    {
                        sprintf(buf, "%u:%.2f", effect + 1, instrument->sends[effect].gain);
                        addItem(sends, buf);
                    }
                }
                addCell(sends);

                std::string groups;
                for (uint32_t group = 0; group < skale::kMaxGroups; ++group)
                {
                    if (instrument->groups & (1 << group))
                        addItem(groups, std::to_string(group + 1).c_str());
                }
                addCell(groups);

                std::string output = "none";
                if (instrument->isRouted)
                    output = instrument->bus ? "bus " + std::to_string(instrument->bus + 1) : "main";
                if (instrument->isMuted)
                    addItem(output, "muted");
                addCell(output, "main");

                std::string commands;
                for (uint32_t command = 0; command < skale::Instrument::kNumEffects; ++command)
                {
                    if (instrument->effects[command] != command)
                    {
                        const auto getCommand = [](uint32_t c) { return char(c < 10 ? '0' + c : c < 36 ? 'A' + c - 10 : '?'); };
                        sprintf(buf, "%c>%c", getCommand(command), getCommand(instrument->effects[command]));
                        addItem(commands, buf);
                    }
                }
                addCell(commands);
            }

            property->numColumns = std::popcount(columns);
            for (uint32_t i = 0; i < cells.size(); ++i)
            {
                const auto column = i % kNumColumns;
                if (columns & (1 << column))
                    property->Add(cells[i].c_str(), column == 1 && i > kNumColumns ? Property::kIsEditable : Property::kIsNotEditable);
            }
        }
        else
            property->data.Add(0);
        // push property effects
        property = m_properties.Push();
        property->label = "Effects";
        if (song.GetNumEffects())
        {
            property->numColumns = 6;
            property->Add("#", Property::kIsNotEditable
                , "Name", Property::kIsNotEditable
                , "Plugin", Property::kIsNotEditable
                , "Volume", Property::kIsNotEditable
                , "Pan", Property::kIsNotEditable
                , "State", Property::kIsNotEditable);
            for (uint32_t i = 0; i < skale::kMaxEffects; ++i)
            {
                auto& effect = song.effects[i];
                if (effect.path.empty())
                    continue;
                addPlugin(property, i, effect.name, effect.path, effect.volume, effect.pan);
                property->Add(!effect.isEnabled ? "off" : effect.isMuted ? "muted" : "on", Property::kIsNotEditable);
            }
        }
        else
            property->data.Add(0);
        // push property synths
        property = m_properties.Push();
        property->label = "Synths";
        if (!song.synths.empty())
        {
            property->numColumns = 5;
            property->Add("#", Property::kIsNotEditable
                , "Name", Property::kIsNotEditable
                , "Plugin", Property::kIsNotEditable
                , "Volume", Property::kIsNotEditable
                , "Pan", Property::kIsNotEditable);
            for (auto& synth : song.synths)
                addPlugin(property, synth.index, synth.name, synth.path, synth.volume, synth.pan);
        }
        else
            property->data.Add(0);
        // push property comments
        property = m_properties.Push();
        property->label = "Comments";
        auto comments = GetComments();
        property->data.Add(pcCast<uint8_t>(comments.c_str()), uint32_t(comments.size() + 1));
    }

    uint32_t ReplaySkaleTracker::GetDurationMs() const
    {
        return uint32_t(m_player->GetNumFrames(m_subsongIndex) * 1000ull / skale::kSampleRate);
    }

    uint32_t ReplaySkaleTracker::GetNumSubsongs() const
    {
        return m_player->GetNumSubsongs();
    }

    std::string ReplaySkaleTracker::GetExtraInfo() const
    {
        auto& song = m_player->GetSong();
        std::string info;

        info = "Title: ";
        info += song.title;

        auto comments = GetComments();
        if (!comments.empty())
        {
            info += "\n";
            info += comments;
        }

        if (!m_warnings.empty())
        {
            info += "\n\n";
            info += m_warnings;
        }

        return info;
    }

    std::string ReplaySkaleTracker::GetInfo() const
    {
        std::string info;
        char buf[8];
        sprintf(buf, "%u", m_player->GetSong().numChannels);

        info = buf;
        info += " channels\n";
        if (m_player->GetSong().GetNumEffects())
        {
            sprintf(buf, "%u", m_player->GetSong().GetNumEffects());
            info += buf;
            info += " effect";
            if (m_player->GetSong().GetNumEffects() > 1)
                info += 's';
        }
        if (m_player->GetSong().GetNumEffects() && m_player->GetSong().synths.size())
            info += " / ";
        if (m_player->GetSong().synths.size())
        {
            sprintf(buf, "%u", m_player->GetSong().synths.size());
            info += buf;
            info += " synth";
            if (m_player->GetSong().synths.size() > 1)
                info += 's';
        }
        info += "\nSkale Tracker 0.81";
        return info;
    }

    const Replay::Properties& ReplaySkaleTracker::BuildProperties()
    {
        // build realtime basic info
        auto& property = m_properties[0];
        property.numEntries = 0;
        property.data.Clear();

        auto& song = m_visuals->GetSong();
        char buf[16];
        const auto addNumber = [&](const char* label, uint32_t number)
        {
            sprintf(buf, "%u", number);
            property.Add(label, Property::kIsNotEditable, buf, Property::kIsNotEditable);
        };

        property.Add("Title", Property::kIsNotEditable, song.title.c_str(), Property::kIsEditable);
        addNumber("Channels", song.numChannels);
        addNumber("Instruments", song.GetNumInstruments());
        addNumber("Samples", song.GetNumSamples());
        addNumber("Effects", song.GetNumEffects());
        addNumber("Synths", uint32_t(song.synths.size()));
        addNumber("Tempo", m_visuals->GetTempo());
        addNumber("Speed", m_visuals->GetSpeed());
        addNumber("Order", m_visuals->GetOrder());
        addNumber("Row", m_visuals->GetRow());
        addNumber("Pattern", song.orders[m_visuals->GetOrder()]);

        return m_properties;
    }

    Replay::Patterns ReplaySkaleTracker::UpdatePatterns(uint32_t numSamples, uint32_t numLines, uint32_t charWidth, uint32_t spaceWidth, Patterns::Flags flags)
    {
        m_visuals->Skip(numSamples);

        if (!ms_patterns && !(flags & Patterns::kEnablePatterns)) // kEnablePatterns has priority over internal flag
            return {};

        auto& song = m_visuals->GetSong();
        const auto numChannels = song.numChannels;

        Patterns patterns;
        patterns.lines.Reserve(65536);
        patterns.sizes.Resize(numLines);
        patterns.currentLine = m_visuals->GetRow();
        if (flags & (Patterns::kEnableInstruments | Patterns::kEnableVolume | Patterns::kEnableEffects))
            patterns.width = (numChannels * 4 - 1) * charWidth;
        else
            patterns.width = (numChannels * 3) * charWidth + (numChannels - 1) * spaceWidth;
        uint16_t size = uint16_t(numChannels * 4 - 1);
        if (flags & Patterns::kEnableRowNumbers)
        {
            patterns.width += 4 * charWidth;
            size += uint16_t(4);
        }
        if (flags & Patterns::kEnableInstruments)
        {
            patterns.width += numChannels * 2 * charWidth + spaceWidth * numChannels;
            size += uint16_t(numChannels * 3);
        }
        if (flags & Patterns::kEnableVolume)
        {
            patterns.width += numChannels * 3 * charWidth + spaceWidth * numChannels;
            size += uint16_t(numChannels * 4);
        }
        if (flags & Patterns::kEnableEffects)
        {
            patterns.width += numChannels * 3 * charWidth + spaceWidth * numChannels;
            size += uint16_t(numChannels * 4);
        }

        const auto addText = [&](const char* text, uint32_t numChars, Patterns::ColorIndex color)
        {
            if (flags & Patterns::kEnableColors)
                patterns.lines.Add(char(0x80 | color));
            patterns.lines.Add(text, numChars);
        };

        static const skale::Pattern emptyPattern;
        const auto* pattern = song.patterns[song.orders[m_visuals->GetOrder()]].get();
        if (pattern == nullptr)
            pattern = &emptyPattern;
        const auto numRows = int32_t(pattern->numRows);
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

                for (uint32_t channel = 0;;)
                {
                    const auto cell = pattern->GetCell(channel, currentRow);

                    if (cell.note < skale::Cell::kNumNotes)
                    {
                        addText(GetNoteName(cell.note).c_str(), 3, Patterns::kColorText);
                    }
                    else
                        addText(cell.note == skale::Cell::kNoteOff ? "===" : "...", 3, Patterns::kColorEmpty);

                    if (flags & Patterns::kEnableInstruments)
                    {
                        patterns.lines.Add(' ');
                        if (cell.instrument)
                        {
                            sprintf(buf, "%02X", cell.instrument);
                            addText(buf, 2, Patterns::kColorInstrument);
                        }
                        else
                            addText("..", 2, Patterns::kColorEmpty);
                    }

                    if (flags & Patterns::kEnableVolume)
                    {
                        patterns.lines.Add(' ');
                        if (cell.volume < skale::Cell::kNoVolume)
                        {
                            sprintf(buf, "v%02X", cell.volume);
                            addText(buf, 3, Patterns::kColorVolume);
                        }
                        else if (cell.volume & 0x8000)
                        {
                            // same letters as OpenMPT: slide down, slide up, fine slide down, fine slide up and pan
                            static const char commands[] = "??????dcba??p???";
                            const auto command = commands[(cell.volume >> 4) & 0xf];
                            sprintf(buf, "%c%02X", command, command == '?' ? cell.volume & 0xff : cell.volume & 0xf);
                            addText(buf, 3, command == '?' ? Patterns::kColorDefault : command == 'p' ? Patterns::kColorInstrument : Patterns::kColorVolume);
                        }
                        else
                            addText("...", 3, Patterns::kColorEmpty);
                    }

                    if (flags & Patterns::kEnableEffects)
                    {
                        patterns.lines.Add(' ');
                        if (cell.effect || cell.param)
                        {
                            sprintf(buf, "%c%02X", cell.effect < 10 ? '0' + cell.effect : cell.effect < 34 ? 'A' + cell.effect - 10 : '?', cell.param);
                            addText(buf, 3, GetEffectColor(cell.effect, cell.param));
                        }
                        else
                            addText("...", 3, Patterns::kColorEmpty);
                    }

                    if (++channel == numChannels)
                        break;
                    if (flags & (Patterns::kEnableInstruments | Patterns::kEnableVolume | Patterns::kEnableEffects))
                        patterns.lines.Add('\x7f');
                    else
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

    std::string ReplaySkaleTracker::GetNoteName(uint32_t note)
    {
        static const char* const names[] = { "C-", "C#", "D-", "D#", "E-", "F-", "F#", "G-", "G#", "A-", "A#", "B-" };
        char buf[16];
        sprintf(buf, "%s%X", names[note % 12], note / 12);
        return buf;
    }

    Replay::Patterns::ColorIndex ReplaySkaleTracker::GetEffectColor(uint8_t effect, uint8_t param)
    {
        switch (effect)
        {
        case 0x0: // arpeggio
        case 0x1: // portamento up
        case 0x2: // portamento down
        case 0x3: // tone portamento
        case 0x4: // vibrato
            return Patterns::kColorPitch;
        case 0x5: // tone portamento + volume slide
        case 0x6: // vibrato + volume slide
        case 0x7: // tremolo
        case 0xa: // volume slide
        case 0xc: // volume
            return Patterns::kColorVolume;
        case 0x8: // pan
            return Patterns::kColorInstrument;
        case 0xb: // jump to order
        case 0xd: // next order
        case 0xf: // tempo/speed
            return Patterns::kColorGlobal;
        case 0xe:
            switch (param >> 4)
            {
            case 0x1: // fine portamento up
            case 0x2: // fine portamento down
                return Patterns::kColorPitch;
            case 0x6: // pattern loop
            case 0xe: // pattern delay
                return Patterns::kColorGlobal;
            case 0xa: // fine volume slide up
            case 0xb: // fine volume slide down
                return Patterns::kColorVolume;
            }
            break;
        }
        return Patterns::kColorText;
    }

    std::string ReplaySkaleTracker::GetComments() const
    {
        // the lines of the comments are separated by carriage returns and are often padded with spaces
        std::string comments;
        for (auto c : m_player->GetSong().comments)
        {
            if (c == '\r' || c == '\n')
            {
                comments.erase(comments.find_last_not_of(' ') + 1);
                comments += '\n';
            }
            else
                comments += uint8_t(c) < ' ' ? ' ' : c;
        }
        comments.erase(comments.find_last_not_of(" \n") + 1);
        return comments;
    }

    void ReplaySkaleTracker::UpdateWarnings()
    {
        m_warnings.clear();
        for (auto& warning : m_player->GetWarnings())
        {
            m_warnings += m_warnings.empty() ? "Warnings:\n- " : "\n- ";
            m_warnings += warning;
        }
    }
}
// namespace rePlayer