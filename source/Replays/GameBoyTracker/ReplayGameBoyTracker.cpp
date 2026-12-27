#include "ReplayGameBoyTracker.h"

#include <Audio/AudioTypes.inl.h>
#include <Core/String.h>
#include <Core/Window.inl.h>
#include <Imgui.h>
#include <ReplayDll.h>

namespace rePlayer
{
    ReplayPlugin g_replayPlugin = {
        .replayId = eReplay::GameBoyTracker,
        .name = "GameBoy Tracker",
        .extensions = "mgb",
        .about = "GameBoy Tracker 2.6.1\nCopyright (c) 2014 Stephane Hockenhull"
            "\nCopyright (c) 2026 Arnaud Neny",
        .settings = "GameBoy Tracker 2.6.1",
        .init = ReplayGameBoyTracker::Init,
        .load = ReplayGameBoyTracker::Load,
        .displaySettings = ReplayGameBoyTracker::DisplaySettings,
        .editMetadata = ReplayGameBoyTracker::Settings::Edit
    };

    bool ReplayGameBoyTracker::Init(SharedContexts* ctx, Window& window)
    {
        ctx->Init();

        window.RegisterSerializedData(ms_stereoSeparation, "ReplayGameBoyTrackerStereoSeparation");
        window.RegisterSerializedData(ms_surround, "ReplayGameBoyTrackerSurround");
        window.RegisterSerializedData(ms_surround, "ReplayGameBoyTrackerPanning");
        window.RegisterSerializedData(ms_patterns, "ReplayGameBoyTrackerPatterns");

        return false;
    }

    Replay* ReplayGameBoyTracker::Load(io::Stream* stream, CommandBuffer /*metadata*/)
    {
        if (stream->GetSize() == 0)
            return nullptr;

        auto data = stream->Read();
        if (auto* module = mgb_load(data.Items(), data.NumItems()))
            return new ReplayGameBoyTracker(module);
        return nullptr;
    }

    bool ReplayGameBoyTracker::DisplaySettings()
    {
        bool changed = false;
        changed |= ImGui::SliderInt("Stereo", &ms_stereoSeparation, 0, 100, "%d%%", ImGuiSliderFlags_NoInput);
        const char* const surround[] = { "Stereo", "Surround" };
        changed |= ImGui::Combo("Output", &ms_surround, surround, NumItemsOf(surround));
        const char* const panning[] = { "Default", "Forced LRLR" };
        changed |= ImGui::Combo("Panning", &ms_panning, panning, NumItemsOf(panning));
        const char* const noiseLength[] = { "Disable", "Enable" };
        changed |= ImGui::Combo("Noise Length", &ms_noiseLength, noiseLength, NumItemsOf(noiseLength));
        const char* const patterns[] = { "Disable", "Enable" };
        changed |= ImGui::Combo("Show Patterns", &ms_patterns, patterns, NumItemsOf(patterns));
        return changed;
    }

    void ReplayGameBoyTracker::Settings::Edit(ReplayMetadataContext& context)
    {
        Settings dummy;
        auto* entry = context.metadata.Find<Settings>(&dummy);

        SliderOverride("StereoSeparation", GETSET(entry, overrideStereoSeparation), GETSET(entry, stereoSeparation),
            ms_stereoSeparation, 0, 100, "Stereo Separation %d%%");
        ComboOverride("Surround", GETSET(entry, overrideSurround), GETSET(entry, surround),
            ms_surround, "Output: Stereo", "Output: Surround");
        ComboOverride("Panning", GETSET(entry, overridePanning), GETSET(entry, panning),
            ms_panning, "Panning: Default", "Panning: Forced LRLR");
        ComboOverride("NoiseLength", GETSET(entry, overrideNoiseLength), GETSET(entry, noiseLength),
            ms_noiseLength, "Noise Length: Disable", "Noise Length: Enable");

        context.metadata.Update(entry, entry->value == 0);
    }

    int32_t ReplayGameBoyTracker::ms_stereoSeparation = 100;
    int32_t ReplayGameBoyTracker::ms_surround = 0;
    int32_t ReplayGameBoyTracker::ms_panning = 0;
    int32_t ReplayGameBoyTracker::ms_noiseLength = 0;
    int32_t ReplayGameBoyTracker::ms_patterns = 1;

    ReplayGameBoyTracker::~ReplayGameBoyTracker()
    {
        mgb_player_free(m_players[0]);
        mgb_player_free(m_players[1]);
        mgb_free(m_module);
    }

    ReplayGameBoyTracker::ReplayGameBoyTracker(mgb_module* module)
        : Replay(eExtension::_mgb, eReplay::GameBoyTracker)
        , m_surround(kSampleRate)
        , m_module(module)
        , m_players{ mgb_player_new(module, kSampleRate), mgb_player_new(module, kSampleRate) }
    {}

    uint32_t ReplayGameBoyTracker::Render(StereoSample* output, uint32_t numSamples)
    {
        auto framesWritten = mgb_render(m_players[0], pCast<float>(output), numSamples);

        output->Convert(m_surround, framesWritten, m_stereoSeparation);

        return framesWritten;
    }

    uint32_t ReplayGameBoyTracker::Seek(uint32_t timeInMs)
    {
        auto frames = (timeInMs * uint64_t(kSampleRate)) / 1000ull;
        ResetPlayback();

        for (auto f = frames; f;)
            f -= mgb_render(m_players[1], nullptr, f);
        float buf[1024 * 2];
        for (auto f = frames; f;)
            f -= mgb_render(m_players[0], buf, Min(f, 1024));

        return timeInMs;
    }

    void ReplayGameBoyTracker::ResetPlayback()
    {
        for (auto* player : m_players)
            mgb_player_start(player, m_subsongIndex);
        m_surround.Reset();
    }

    void ReplayGameBoyTracker::ApplySettings(const CommandBuffer metadata)
    {
        auto settings = metadata.Find<Settings>();
        m_stereoSeparation = (settings && settings->overrideStereoSeparation) ? settings->stereoSeparation : ms_stereoSeparation;
        m_surround.Enable((settings && settings->overrideSurround) ? settings->surround : ms_surround);
        mgb_player_panning(m_players[0], (settings && settings->overridePanning) ? settings->panning : ms_panning);
        mgb_player_set_flags(m_players[0], (settings && settings->overrideNoiseLength) ? settings->noiseLength : ms_noiseLength);
    }

    void ReplayGameBoyTracker::SetSubsong(uint32_t subsongIndex)
    {
        m_subsongIndex = subsongIndex;
        ResetPlayback();
        // clear properties
        m_properties.Clear();
        // push empty property info
        auto* property = m_properties.Push();
        property->label = "Info";
        property->numColumns = 2;
        // push property instruments
        property = m_properties.Push();
        property->label = "Instruments";
        property->numColumns = 3;
        for (int i = 0; i < mgb_instrument_count(m_module); ++i)
        {
            auto* inst = mgb_instrument_info(m_module, i);
            property->Add(inst->name, Property::kIsEditable);
            property->Add(inst->file_name, Property::kIsEditable);
            if (inst->channel == 0)
                property->Add("square 0", Property::kIsNotEditable);
            else if (inst->channel == 1)
                property->Add("square 1", Property::kIsNotEditable);
            else if (inst->channel == 2)
                property->Add("wave", Property::kIsNotEditable);
            else if (inst->channel == 3)
                property->Add("noise", Property::kIsNotEditable);
            else
                property->Add("", Property::kIsNotEditable);
        }
        // push property waves
        property = m_properties.Push();
        property->label = "Waves";
        property->numColumns = 2;
        for (int i = 0; i < mgb_wave_count(m_module); ++i)
        {
            auto* wave = mgb_wave_info(m_module, i);
            property->Add(wave->name, Property::kIsEditable);
            char buf[16];
            sprintf(buf, "%d", wave->length);
            property->Add(buf, Property::kIsNotEditable);
        }
    }

    uint32_t ReplayGameBoyTracker::GetDurationMs() const
    {
        return mgb_subsong_duration(m_module, m_subsongIndex);
    }

    uint32_t ReplayGameBoyTracker::GetNumSubsongs() const
    {
        return uint32_t(Max(mgb_subsong_count(m_module), 1));
    }

    std::string ReplayGameBoyTracker::GetExtraInfo() const
    {
        std::string metadata;

        metadata = "Title: ";
        metadata += mgb_title(m_module);
        for (int i = 0; i < mgb_instrument_count(m_module); ++i)
        {
            auto* inst = mgb_instrument_info(m_module, i);
            metadata += "\n";
            metadata += inst->name;
        }

        return metadata;
    }

    std::string ReplayGameBoyTracker::GetInfo() const
    {
        std::string info;
        info = "4 channels";
        if (m_surround.IsEnabled())
            info += " + surround";
        info += "\nVersion ";
        char buf[16];
        auto ver = mgb_version(m_module);
        sprintf(buf, "%d.%d.%d", ver >> 16, (ver >> 8) & 0xff, ver & 0xff);
        info += buf;
        info += "\nGameBoy Tracker 2.6.1";
        return info;
    }

    const Replay::Properties& ReplayGameBoyTracker::BuildProperties()
    {
        // build realtime basic info
        auto& property = m_properties[0];
        property.numEntries = 0;
        property.data.Clear();

        property.Add("Title", Property::kIsNotEditable, mgb_title(m_module), Property::kIsEditable);

        auto state = mgb_player_state(m_players[1]);

        char buf[64];
        sprintf(buf, "%d", state.speed);
        property.Add("Speed", Property::kIsNotEditable, buf, Property::kIsNotEditable);
        sprintf(buf, "%d", state.order);
        property.Add("Order", Property::kIsNotEditable, buf, Property::kIsNotEditable);
        sprintf(buf, "%d", state.pattern);
        property.Add("Pattern", Property::kIsNotEditable, buf, Property::kIsNotEditable);
        sprintf(buf, "%d", state.row);
        property.Add("Row", Property::kIsNotEditable, buf, Property::kIsNotEditable);

        return m_properties;
    }

    Replay::Patterns ReplayGameBoyTracker::UpdatePatterns(uint32_t numSamples, uint32_t numLines, uint32_t charWidth, uint32_t spaceWidth, Patterns::Flags flags)
    {
        while (numSamples)
            numSamples -= mgb_render(m_players[1], nullptr, numSamples);

        if (!ms_patterns && !(flags & Patterns::kEnablePatterns)) // kEnablePatterns has priority over internal flag
            return {};

        auto* pattern = mgb_player_current_pattern(m_players[1]);
        auto state = mgb_player_state(m_players[1]);
        int32_t numChannels = 4;

        Patterns patterns;
        patterns.lines.Reserve(65536);
        patterns.sizes.Resize(numLines);
        patterns.currentLine = state.row;
        if (flags & (Patterns::kEnableInstruments | Patterns::kEnableEffects))
            patterns.width = (numChannels * 4 - 1) * charWidth;
        else
            patterns.width = (numChannels * 3) * charWidth + (numChannels - 1) * spaceWidth;
        uint16_t size = uint16_t(numChannels * 4 - 1);
        if (flags & Patterns::kEnableRowNumbers)
        {
            patterns.width += 3 * charWidth;
            size += uint16_t(3);
        }
        if (flags & Patterns::kEnableInstruments)
        {
            patterns.width += numChannels * 2 * charWidth + spaceWidth * numChannels;
            size += uint16_t(numChannels * 3);
        }
        if (flags & Patterns::kEnableEffects)
        {
            patterns.width += numChannels * 9 * charWidth + spaceWidth * numChannels;
            size += uint16_t(numChannels * 10);
        }

        int32_t numRows = pattern->row_count;
        auto currentRow = patterns.currentLine - int32_t(numLines) / 2;

        for (uint32_t line = 0; line < numLines; currentRow++, line++)
        {
            if (currentRow >= 0 && currentRow < numRows)
            {
                char colorBit = -128; // 0x80
                if (flags & Patterns::kEnableRowNumbers)
                {
                    if (flags & Patterns::kEnableColors)
                        patterns.lines.Add(colorBit | Patterns::kColorDefault);
                    patterns.lines.Add('0' + ((currentRow / 10) % 10));
                    patterns.lines.Add('0' + (currentRow % 10));
                    patterns.lines.Add('\x7f');
                }

                for (int32_t channel = 0;;)
                {
                    char notename[4] = "...";
                    static const char* names[12] = { "C-", "C#", "D-", "D#", "E-", "F-", "F#", "G-", "G#", "A-", "A#", "B-" };
                    auto note = pattern->rows[currentRow][channel].note;
                    if (note == MGB_NOTE_OFF)
                        memcpy(notename, "^^^", 3);
                    else if (note < 120)
                        sprintf(notename, "%s%d", names[note % 12], note / 12);
                    else if (note != MGB_EMPTY)
                        memcpy(notename, "???", 3);

                    if (flags & Patterns::kEnableColors)
                        patterns.lines.Add(colorBit | (note < MGB_EMPTY ? Patterns::kColorText : Patterns::kColorEmpty));
                    patterns.lines.Add(notename, 3);
                    if (flags & Patterns::kEnableInstruments)
                    {
                        auto instrument = pattern->rows[currentRow][channel].instrument;
                        patterns.lines.Add(' ');
                        if (instrument != MGB_EMPTY)
                        {
                            if (flags & Patterns::kEnableColors)
                                patterns.lines.Add(colorBit | Patterns::kColorInstrument);
                            patterns.lines.Add('0' + ((instrument / 10) % 10));
                            patterns.lines.Add('0' + (instrument % 10));
                        }
                        else
                        {
                            if (flags & Patterns::kEnableColors)
                                patterns.lines.Add(colorBit | Patterns::kColorEmpty);
                            patterns.lines.Add("..", 2);
                        }
                    }
                    if (flags & Patterns::kEnableEffects)
                    {
                        patterns.lines.Add(' ');
                        for (int i = 0; i < 3; ++i)
                        {
                            auto command = pattern->rows[currentRow][channel].command[i];
                            if (command == MGB_EMPTY)
                                command = '.';
                            if (flags & Patterns::kEnableColors)
                            {
                                auto color = colorBit;
                                if (command == '.')
                                    color |= Patterns::kColorEmpty;
                                else if (command == 'A' || command == 'C')
                                    color |= Patterns::kColorGlobal;
                                else if (command == 'E' || command == 'F' || command == 'Z')
                                    color |= Patterns::kColorPitch;
                                else if (command == 'V')
                                    color |= Patterns::kColorVolume;
                                else
                                    color |= Patterns::kColorText;
                                patterns.lines.Add(color);
                            }
                            char buf[4];
                            sprintf(buf, "%c%02X", command, pattern->rows[currentRow][channel].param[i]);
                            patterns.lines.Add(buf, 3);
                        }
                    }
                    if (++channel == numChannels)
                        break;
                    if (flags & (Patterns::kEnableInstruments | Patterns::kEnableEffects))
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
}
// namespace rePlayer