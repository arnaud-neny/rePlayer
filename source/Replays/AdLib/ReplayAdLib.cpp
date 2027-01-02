#include "ReplayAdLib.h"
#include "adplugdb.h"

#include <Audio/AudioTypes.inl.h>
#include <Core/String.h>
#include <Core/Window.inl.h>
#include <IO/StreamMemory.h>
#include <Imgui.h>
#include <ReplayDll.h>

#include "adplug/adplug.h"
#include "adplug/emuopl.h"
#include "adplug/kemuopl.h"
#include "adplug/nemuopl.h"
#include "adplug/surroundopl.h"
#include "adplug/version.h"
#include "adplug/wemuopl.h"

#include <binio.h>

#include <bit>
#include <cmath>
#include <mutex>
#include <vector>

namespace rePlayer
{
    ReplayPlugin g_replayPlugin = {
        .replayId = eReplay::AdLib,
        .name = "AdPlug",
        .about = "AdPlug " ADPLUG_VERSION "\nCopyright (c) 1999-2025 Simon Peter, et al.",
        .settings = "AdPlug " ADPLUG_VERSION,
        .init = ReplayAdLib::Init,
        .release = ReplayAdLib::Release,
        .load = ReplayAdLib::Load,
        .displaySettings = ReplayAdLib::DisplaySettings,
        .getFileFilter = ReplayAdLib::GetFileFilters
    };

    COPLprops ReplayAdLib::CreateCore(bool isStereo)
    {
        COPLprops core = {
            .use16bit = true,
            .stereo = isStereo
        };
        switch (ms_opl)
        {
        case Opl::kDOSBoxOPL3Emulator:
            core.opl = new CWemuopl(kSampleRate, true, isStereo);
            break;
        case Opl::kNukedOPL3Emulator:
            core.opl = new CNemuopl(kSampleRate);
            core.stereo = true;
            break;
        case Opl::kKenSilvermanEmulator:
            core.opl = new CKemuopl(kSampleRate, true, isStereo);
            break;
        case Opl::kMameEmulator:
            core.opl = new CEmuopl(kSampleRate, true, isStereo);
            break;
        }
        return core;
    }

    class RawFileProvider : public CFileProvider, public binistream
    {
    public:
        RawFileProvider(io::Stream* stream)
            : m_stream(stream)
        {
        }

        ~RawFileProvider()
        {
            if (m_otherProvider)
                delete m_otherProvider;
        }

        binistream* open(std::string filename) const override
        {
            if (_stricmp(filename.c_str(), m_stream->GetName().c_str()))
            {
                if (!m_otherProvider)
                {
                    auto stream = m_stream->Open(filename);
                    if (stream)
                        m_otherProvider = new RawFileProvider(stream);
                }
                return static_cast<binistream*>(const_cast<RawFileProvider*>(m_otherProvider));
            }
            return static_cast<binistream*>(const_cast<RawFileProvider*>(this));
        }
        void close(binistream* /*stream*/) const override
        {
            m_stream->Seek(0, io::Stream::kSeekBegin);
        }

        void seek(long offset, Offset type) override
        {
            if (m_stream->Seek(offset, type == Set ? io::Stream::kSeekBegin : type == Add ? io::Stream::kSeekCurrent : io::Stream::kSeekEnd) != Status::kOk)
                err |= Fatal;
        }

        long pos()
        {
            return long(m_stream->GetPosition());
        }

        Byte getByte() override
        {
            Byte b;
            if (m_stream->Read(&b, 1) != 1)
                err |= Eof;
            return b;
        };

    private:
        SmartPtr<io::Stream> m_stream;
        mutable RawFileProvider* m_otherProvider = nullptr;
    };

    // Doesn't output anything, but keeps track of the notes to build rows for the players without patterns
    class ReplayAdLib::SilentOpl : public Copl
    {
    public:
        static constexpr uint32_t kNumMelodics = 18;
        static constexpr uint32_t kNumDrums = 5;
        static constexpr uint32_t kNumChannels = kNumMelodics + kNumDrums;
        static constexpr uint32_t kNumRows = 256; // size of the ring buffer
        static constexpr uint32_t kNumNextRows = 100; // rows to build in advance
        static constexpr uint32_t kRowSamples = kSampleRate / 20; // minimum length of a row when there is no grid
        static constexpr uint32_t kLegatoSamples = kSampleRate / 16; // a new pitch has to be held to be a note (and not an arpeggio, a slide...)

        struct Cell
        {
            int16_t note = CPlayer::PatternCell::None;
            int16_t instrument = CPlayer::PatternCell::None;
            int16_t volume = CPlayer::PatternCell::None;
        };
        struct Row
        {
            uint64_t position = 0; // in samples
            SilentState state;
            Cell cells[kNumChannels];
        };

    public:
        SilentOpl(ChipType type) { currType = type; }

        void write(int reg, int val) override
        {
            const auto bank = (currChip | (reg >> 8)) & 1;
            reg &= 0xff;
            const auto old = m_regs[bank][reg];
            m_regs[bank][reg] = uint8_t(val);
            if (reg >= 0xb0 && reg <= 0xb8)
                SetKey(bank * 9 + reg - 0xb0, old & 0x20, val & 0x20);
            else if (reg == 0xbd)
            {
                for (uint32_t i = 0; i < kNumDrums; i++)
                {
                    const auto mask = 0x10 >> i;
                    SetKey(kNumMelodics + i, (old & 0x20) && (old & mask), (val & 0x20) && (val & mask));
                }
            }
        }

        void init() override
        {
            memset(m_regs, 0, sizeof(m_regs));
            for (auto& channel : m_channels)
                channel = {};
        }

        void ClearRows(uint64_t position)
        {
            m_currentRow = m_lastRow = 0;
            m_rows[0] = {};
            m_rows[0].position = position;
            for (auto& channel : m_channels)
                channel.isTriggered = channel.isReleased = false;
        }

        Row& AddRow(uint64_t position)
        {
            auto& row = m_rows[++m_lastRow % kNumRows];
            row = {};
            row.position = position;
            return row;
        }

        // Fill the last row with what happened during the tick, returns the channels with a new note
        uint32_t EndTick(uint32_t numSamples)
        {
            uint32_t triggeredChannels = 0;
            auto& row = m_rows[m_lastRow % kNumRows];
            for (uint32_t i = 0; i < kNumChannels; i++)
            {
                auto& channel = m_channels[i];
                auto& cell = row.cells[i];
                const auto note = GetNote(i);
                if (channel.isTriggered && note >= 0 && !Is4OpSlave(i))
                {
                    triggeredChannels |= 1 << i;
                    cell.note = int16_t(note);
                    cell.instrument = int16_t(GetInstrument(i));
                    cell.volume = int16_t(GetVolume(i));
                    channel.note = channel.pitch = note;
                    channel.volume = cell.volume;
                    channel.pitchSamples = 0;
                }
                else if (channel.isReleased && !channel.isOn && channel.note >= 0)
                {
                    if (cell.note == CPlayer::PatternCell::None && i < kNumMelodics)
                        cell.note = CPlayer::PatternCell::KeyOff;
                    channel.note = CPlayer::PatternCell::None;
                }
                else if (channel.isOn && channel.note >= 0 && i < kNumMelodics)
                {
                    if (const auto volume = GetVolume(i); volume != channel.volume)
                        channel.volume = cell.volume = int16_t(volume);

                    if (note != channel.pitch)
                    {
                        channel.pitch = note;
                        channel.pitchSamples = 0;
                        channel.pitchRow = m_lastRow;
                    }
                    channel.pitchSamples += numSamples;
                    if (note >= 0 && note != channel.note && channel.pitchSamples >= kLegatoSamples)
                    {
                        channel.note = note;
                        if (m_lastRow - channel.pitchRow < kNumRows - kNumNextRows)
                        {
                            auto& pitchCell = m_rows[channel.pitchRow % kNumRows].cells[i];
                            if (pitchCell.note == CPlayer::PatternCell::None)
                                pitchCell.note = int16_t(note);
                        }
                    }
                }
                channel.isTriggered = channel.isReleased = false;
            }
            return triggeredChannels;
        }

        // returns true when there is enough rows
        bool Seek(uint64_t position)
        {
            while (m_currentRow < m_lastRow && m_rows[(m_currentRow + 1) % kNumRows].position <= position)
                m_currentRow++;
            return m_lastRow - m_currentRow > kNumNextRows;
        }

        const Row* GetRow(int64_t index) const
        {
            if (index < 0 || index > m_lastRow || m_lastRow - index >= kNumRows)
                return nullptr;
            return m_rows + index % kNumRows;
        }
        Row& GetLastRow() { return m_rows[m_lastRow % kNumRows]; }
        uint32_t GetCurrentRow() const { return m_currentRow; }

    private:
        struct Channel
        {
            bool isOn = false;
            bool isTriggered = false;
            bool isReleased = false;
            int32_t note = CPlayer::PatternCell::None; // last displayed note
            int32_t volume = CPlayer::PatternCell::None; // last displayed volume
            int32_t pitch = CPlayer::PatternCell::None;
            uint32_t pitchSamples = 0; // how long the pitch has been held
            uint32_t pitchRow = 0;
        };

    private:
        void SetKey(uint32_t index, bool wasOn, bool isOn)
        {
            auto& channel = m_channels[index];
            if (isOn && !wasOn)
                channel.isTriggered = true;
            else if (!isOn && wasOn)
                channel.isReleased = true;
            channel.isOn = isOn;
        }

        bool Is4OpSlave(uint32_t index) const
        {
            if (index >= kNumMelodics || !(m_regs[1][5] & 1))
                return false;
            const auto channel = index % 9;
            return channel >= 3 && channel < 6 && (m_regs[1][4] & (1 << (channel - 3 + (index / 9) * 3)));
        }

        int32_t GetNote(uint32_t index) const
        {
            if (index >= kNumMelodics)
                return 0;
            const auto* regs = m_regs[index / 9];
            const auto channel = index % 9;
            const auto fnum = regs[0xa0 + channel] + ((regs[0xb0 + channel] & 3) << 8);
            const auto block = (regs[0xb0 + channel] >> 2) & 7;
            if (fnum == 0)
                return CPlayer::PatternCell::None;
            const auto frequency = fnum * 49716.0f / float(1 << (20 - block));
            return Clamp(int32_t(lroundf(12.0f * log2f(frequency / 440.0f))) + 4 * 12 + 9, 0, 119); // A-4 is 440Hz
        }

        // 63 is the loudest
        int32_t GetVolume(uint32_t index) const
        {
            if (index >= kNumMelodics)
            {
                static constexpr uint8_t ops[] = { 0x13, 0x14, 0x12, 0x15, 0x11 };
                return 63 - (m_regs[0][0x40 + ops[index - kNumMelodics]] & 63);
            }
            const auto* regs = m_regs[index / 9];
            const auto channel = index % 9;
            const auto volume = 63 - (regs[0x43 + kOps[channel]] & 63);
            if (regs[0xc0 + channel] & 1) // both operators are audible
                return Max(volume, 63 - (regs[0x40 + kOps[channel]] & 63));
            return volume;
        }

        // There is no instrument number in the registers, so use the order of appearance
        int32_t GetInstrument(uint32_t index)
        {
            if (index >= kNumMelodics)
                return CPlayer::PatternCell::None;
            const auto* regs = m_regs[index / 9];
            const auto channel = index % 9;
            const auto op = kOps[channel];
            const Instrument instrument = {
                regs[0x20 + op], regs[0x23 + op], regs[0x60 + op], regs[0x63 + op], regs[0x80 + op], regs[0x83 + op],
                regs[0xe0 + op], regs[0xe3 + op], uint8_t(regs[0xc0 + channel] & 15)
            };
            for (size_t i = 0; i < m_instruments.size(); i++)
            {
                if (m_instruments[i] == instrument)
                    return int32_t(i + 1);
            }
            if (m_instruments.size() < 255)
                m_instruments.push_back(instrument);
            return int32_t(m_instruments.size());
        }

    private:
        static constexpr uint8_t kOps[9] = { 0x00, 0x01, 0x02, 0x08, 0x09, 0x0a, 0x10, 0x11, 0x12 };

        struct Instrument
        {
            uint8_t regs[9];
            bool operator==(const Instrument& other) const { return memcmp(regs, other.regs, sizeof(regs)) == 0; }
        };

        uint8_t m_regs[2][256] = {};
        Channel m_channels[kNumChannels];
        std::vector<Instrument> m_instruments;

        uint32_t m_currentRow = 0;
        uint32_t m_lastRow = 0;
        Row m_rows[kNumRows];

    public:
        uint64_t m_position = 0; // in samples, of the playback
        uint64_t m_nextPosition = 0; // in samples, of the next tick
        uint32_t m_numRowTicks = 0; // in the last row
    };

    Replay* ReplayAdLib::Load(io::Stream* stream, CommandBuffer /*metadata*/)
    {
        if (stream->GetSize() < 8 || stream->GetSize() > 1024 * 1024)
            return nullptr;

        // adplug isn't thread safe when loading (static buffers in the depackers), and the replay gain scanner loads from another thread
        static std::mutex s_mutex;
        std::lock_guard lock(s_mutex);

        Copl* opl;
        if (ms_surround)
        {
            auto a = CreateCore(false), b = CreateCore(false);
            opl = new CSurroundopl(&a, &b, true);
        }
        else
            opl = CreateCore(true).opl;

        RawFileProvider file(stream);
        auto player = CAdPlug::factory(stream->GetName(), opl, CAdPlug::players, file);
        if (!player)
        {
            delete opl;
            return nullptr;
        }

        stream->Seek(0, io::Stream::kSeekBegin);
        auto* silentOpl = new SilentOpl(opl->gettype());
        RawFileProvider silentFile(stream);
        return new ReplayAdLib(stream->GetName(), opl, player, silentOpl, CAdPlug::factory(stream->GetName(), silentOpl, CAdPlug::players, silentFile));
    }

    bool ReplayAdLib::DisplaySettings()
    {
        bool changed = false;
        {
            const char* const opls[] = { "DOSBox OPL3", "Nuked OPL3", "Ken Silverman", "Tatsuyuki Satoh MAME OPL2" };
            changed |= ImGui::Combo("OPL Emulator", reinterpret_cast<int32_t*>(&ms_opl), opls, NumItemsOf(opls));
            if (ImGui::IsItemHovered())
                ImGui::Tooltip("Applied only on reload :(");
        }
        {
            const char* const surround[] = { "Stereo", "Surround" };
            changed |= ImGui::Combo("Output", &ms_surround, surround, NumItemsOf(surround));
            if (ImGui::IsItemHovered())
                ImGui::Tooltip("Applied only on reload :(");
        }
        {
            changed |= ImGui::SliderInt("Samples Volume", &ms_samplesVolume, 0, 200, "%d%%", ImGuiSliderFlags_NoInput);
            if (ImGui::IsItemHovered())
                ImGui::Tooltip("Digital samples of the EdLib d01/s01 songs");
        }
        {
            const char* const onOff[] = { "Off", "On" };
            changed |= ImGui::Combo("Show Patterns", &ms_patterns, onOff, NumItemsOf(onOff));
        }
        return changed;
    }

    Array<std::pair<std::string, std::string>> ReplayAdLib::GetFileFilters()
    {
        Array<std::pair<std::string, std::string>> fileFilters;
        for (auto& desc : CAdPlug::players)
        {
            auto& fileFilter = fileFilters.Push<std::pair<std::string, std::string>&>();
            fileFilter.first = desc->filetype;
            for (uint32_t i = 0; desc->get_extension(i); i++)
            {
                if (i != 0)
                    fileFilter.second += ";";
                fileFilter.second += desc->get_extension(i) + 1;
            }
        }
        return fileFilters;
    }

    int32_t ReplayAdLib::ms_surround{ 0 };
    int32_t ReplayAdLib::ms_samplesVolume{ 100 };
    int32_t ReplayAdLib::ms_patterns{ 1 };
    ReplayAdLib::Opl ReplayAdLib::ms_opl{ Opl::kNukedOPL3Emulator };

    bool ReplayAdLib::Init(SharedContexts* ctx, Window& window)
    {
        ctx->Init();

        static CAdPlugDatabase db;
        auto dbStream = io::StreamMemory::Create("", adplugdb, sizeof(adplugdb), true);
        RawFileProvider fp(dbStream);
        db.load(fp);
        CAdPlug::set_database(&db);

        window.RegisterSerializedData(ms_opl, "ReplayAdLibOPL");
        window.RegisterSerializedData(ms_surround, "ReplayAdLibSurround");
        window.RegisterSerializedData(ms_samplesVolume, "ReplayAdLibSamplesVolume");
        window.RegisterSerializedData(ms_patterns, "ReplayAdLibPatterns");

        std::string extensions;
        for (auto& desc : CAdPlug::players)
        {
            for (uint32_t i = 0; desc->get_extension(i); i++)
            {
                if (!extensions.empty())
                    extensions += ';';
                extensions += desc->get_extension(i) + 1;
            }
        }
        auto ext = new char[extensions.size() + 1];
        memcpy(ext, extensions.c_str(), extensions.size() + 1);
        g_replayPlugin.extensions = ext;

        auto settingsLabel = std::string("AdPlug ") + CAdPlug::get_version();
        auto settings = new char[settingsLabel.size() + 1];
        memcpy(settings, settingsLabel.c_str(), settingsLabel.size() + 1);
        g_replayPlugin.settings = settings;

        return false;
    }

    void ReplayAdLib::Release()
    {
        delete[] g_replayPlugin.extensions;
        delete[] g_replayPlugin.settings;
    }

    ReplayAdLib::~ReplayAdLib()
    {
        delete m_silent.player;
        delete m_silent.opl;
        delete m_player;
        delete m_opl;
    }

    ReplayAdLib::ReplayAdLib(const std::string& filename, Copl* opl, CPlayer* player, SilentOpl* silentOpl, CPlayer* silentPlayer)
        : Replay(GetExtension(filename, player), eReplay::AdLib)
        , m_filename(filename)
        , m_opl(opl)
        , m_player(player)
        , m_silent{
            .opl = silentOpl,
            .player = silentPlayer
        }
    {
    }

    uint32_t ReplayAdLib::Render(StereoSample* output, uint32_t numSamples)
    {
        auto maxSamples = numSamples;

        if (m_hasEnded)
        {
            m_hasEnded = false;
            return 0;
        }

        auto remainingSamples = m_remainingSamples;
        while (numSamples > 0)
        {
            if (remainingSamples > 0)
            {
                auto samplesToAdd = Min(numSamples, remainingSamples);

                auto buf = reinterpret_cast<int16_t*>(output + samplesToAdd) - samplesToAdd * 2;
                m_opl->update(buf, samplesToAdd);
                m_player->mixsamples(buf, samplesToAdd, kSampleRate, true, ms_samplesVolume * 128 / 100); // digital samples (EdLib d01/s01)

                remainingSamples -= samplesToAdd;
                numSamples -= samplesToAdd;

                output = output->Convert(buf, samplesToAdd);
            }
            else if (m_player->update())
            {
                remainingSamples = static_cast<uint32_t>(kSampleRate / m_player->getrefresh());
                m_isStuck = 0;
            }
            else if (m_isStuck == 1)
            {
                m_player->rewind(m_subsongIndex);
                m_isStuck++;
            }
            else
            {
                // the tick notifying the loop has been played, so its samples have to be rendered on the next call
                if (m_isStuck == 0)
                    remainingSamples = static_cast<uint32_t>(kSampleRate / m_player->getrefresh());
                m_isStuck++;
                m_hasEnded = m_isStuck > 1 || numSamples != maxSamples;
                break;
            }
        }
        m_remainingSamples = remainingSamples;

        return maxSamples - numSamples;
    }

    uint32_t ReplayAdLib::Seek(uint32_t timeInMs)
    {
        ScanSilent();

        m_player->rewind(m_subsongIndex);
        m_silent.player->rewind(m_subsongIndex);

        // in samples, as a tick can be shorter than 1ms
        const uint64_t endPos = uint64_t(timeInMs) * kSampleRate / 1000;
        uint64_t pos = 0;
        uint32_t numTicks = 0;
        while (pos < endPos)
        {
            m_player->update();
            m_silent.player->update();
            pos += Max(static_cast<uint32_t>(kSampleRate / m_player->getrefresh()), 1u);
            numTicks++;
        }
        m_silent.remainingSamples = m_remainingSamples; // stay in sync with Render
        m_silent.isStuck = 0;
        ResetSilentRows(numTicks);
        return uint32_t(pos * 1000 / kSampleRate);
    }

    void ReplayAdLib::ResetPlayback()
    {
        m_player->rewind(m_subsongIndex);
        m_remainingSamples = 0;
        m_isStuck = 0;
        m_hasEnded = false;

        m_silent.player->rewind(m_subsongIndex);
        m_silent.remainingSamples = 0;
        m_silent.isStuck = 0;
        ResetSilentRows(0);
    }

    void ReplayAdLib::ApplySettings(const CommandBuffer /*metadata*/)
    {
    }

    void ReplayAdLib::SetSubsong(uint32_t subsongIndex)
    {
        m_subsongIndex = subsongIndex;
        m_player->rewind(subsongIndex);

        m_silent.player->rewind(subsongIndex);
        m_silent.remainingSamples = 0;
        m_silent.isStuck = 0;
        ResetSilentRows(0);
        // clear properties
        m_silent.properties.Clear();
        // push empty property info
        auto* property = m_silent.properties.Push();
        property->label = "Info";
        property->numColumns = 2;
        // instruments
        property = m_silent.properties.Push();
        property->label = "Instruments";
        if (auto numInstruments = m_player->getinstruments())
        {
            property->numColumns = 1;
            for (uint32_t i = 0; i < numInstruments; i++)
            {
                auto str = m_player->getinstrument(i);
                property->Add(str.c_str(), Property::kIsEditable);
            }
        }
        else
            property->data.Add(0);
    }

    const char* ReplayAdLib::GetExtension(const std::string& filename, CPlayer* player)
    {
        auto extOffset = filename.find_last_of('.');

        const char* ext = nullptr;
        for (int32_t i = 0; player->player_desc->get_extension(i); i++)
        {
            auto playerExt = player->player_desc->get_extension(i);
            if (!ext)
            {
                ext = playerExt;
                if (extOffset == filename.npos)
                    break;
            }
            if (_stricmp(playerExt, filename.c_str() + extOffset) == 0)
            {
                ext = playerExt;
                break;
            }
        }
        return ext + 1;
    }

    uint32_t ReplayAdLib::GetDurationMs() const
    {
        return m_player->songlength(m_subsongIndex);
    }

    uint32_t ReplayAdLib::GetNumSubsongs() const
    {
        return m_player->getsubsongs();
    }

    std::string ReplayAdLib::GetExtraInfo() const
    {
        std::string info;
        if (!m_player->gettitle().empty())
            info += m_player->gettitle();
        if (!m_player->getauthor().empty())
        {
            if (!info.empty())
                info += "\n";
            info += m_player->getauthor();
        }
        if (!m_player->getdesc().empty())
        {
            if (!info.empty())
                info += "\n";
            info += m_player->getdesc();
        }
        for (uint32_t i = 0, e = m_player->getinstruments(); i < e; i++)
        {
            if (!m_player->getinstrument(i).empty())
            {
                if (!info.empty())
                    info += "\n";
                info += m_player->getinstrument(i);
            }
        }
        return info;
    }

    std::string ReplayAdLib::GetInfo() const
    {
        const auto numChannels = const_cast<ReplayAdLib*>(this)->GetNumChannels();

        std::string info = std::to_string(numChannels);
        info += numChannels == 1 ? " channel\n" : " channels\n";
        info += m_player->gettype();
        info += "\nAdPlug ";
        info += CAdPlug::get_version();
        return info;
    }

    // Plays a tick, returns false when there is nothing to play. This has to behave like Render.
    bool ReplayAdLib::UpdateSilent(uint32_t& numSamples)
    {
        for (;;)
        {
            const bool isPlaying = m_silent.player->update();
            if (isPlaying || m_silent.isStuck == 0)
            {
                // the tick notifying the loop has its own duration
                m_silent.isStuck = isPlaying ? 0 : 1;
                numSamples = static_cast<uint32_t>(kSampleRate / m_silent.player->getrefresh());
                return true;
            }
            if (m_silent.isStuck > 1)
            {
                m_silent.isStuck = 0;
                return false;
            }
            m_silent.player->rewind(m_subsongIndex);
            m_silent.isStuck++;
        }
    }

    // Plays the whole song to find the used channels and the length of the rows.
    // This is done on demand, once per subsong, before the silent player starts: rePlayer doesn't call ResetPlayback on the first play.
    void ReplayAdLib::ScanSilent()
    {
        if (m_silent.scannedSubsong == m_subsongIndex)
            return;

        auto* player = m_silent.player;
        auto* opl = m_silent.opl;

        player->rewind(m_subsongIndex);
        opl->ClearRows(0);

        CPlayer::PatternInfo info = {};
        m_silent.scannedSubsong = m_subsongIndex;
        m_silent.hasPatterns = player->getpatterninfo(info);
        m_silent.usedChannels = 0;
        m_silent.hasSamples = false;
        m_silent.ticksPerRow = 0;
        m_silent.firstTick = 0;

        constexpr uint64_t kMaxSamples = uint64_t(kSampleRate) * 600; // same limit as CPlayer::songlength
        constexpr uint32_t kMaxTicks = 2000000;

        std::vector<uint32_t> notes; // ticks with a new note
        uint32_t samplesPerTick = 0;
        bool isConstant = true;
        uint32_t lastRow = ~0u;
        uint64_t position = 0;
        for (uint32_t tick = 0; tick < kMaxTicks && position < kMaxSamples; tick++)
        {
            const bool isPlaying = player->update();
            const auto numSamples = static_cast<uint32_t>(kSampleRate / player->getrefresh());
            position += numSamples;
            if (!m_silent.hasSamples)
            {
                int16_t sample[2] = {};
                m_silent.hasSamples = player->mixsamples(sample, 1, kSampleRate, true, 0);
            }
            if (m_silent.hasPatterns)
            {
                if (player->getpatterninfo(info) && info.row != lastRow)
                {
                    lastRow = info.row;
                    for (uint32_t i = 0, e = Min(info.channels, 32u); i < e; i++)
                    {
                        if (m_silent.usedChannels & (1u << i))
                            continue;
                        CPlayer::PatternCell cell;
                        player->getpatterncell(info.row, i, cell);
                        if (cell.note != cell.None || cell.instrument != cell.None || cell.volume != cell.None || cell.effects[0].text[0] || cell.effects[1].text[0])
                            m_silent.usedChannels |= 1u << i;
                    }
                }
            }
            else
            {
                if (const auto channels = opl->EndTick(numSamples))
                {
                    m_silent.usedChannels |= channels;
                    notes.push_back(tick);
                }
                isConstant &= tick == 0 || numSamples == samplesPerTick;
                samplesPerTick = numSamples;
            }
            if (!isPlaying)
                break;
        }

        // the rows are on the largest grid (up to 160ms) matching the notes
        if (isConstant && samplesPerTick > 0 && !notes.empty())
        {
            const auto minTicks = Max((kSampleRate / 25 + samplesPerTick - 1) / samplesPerTick, 1u);
            const auto maxTicks = (kSampleRate * 4 / 25) / samplesPerTick;
            std::vector<uint32_t> counts;
            for (auto numTicks = maxTicks; numTicks >= minTicks; numTicks--)
            {
                counts.assign(numTicks, 0);
                for (auto tick : notes)
                    counts[tick % numTicks]++;
                uint32_t best = 0;
                for (uint32_t i = 1; i < numTicks; i++)
                {
                    if (counts[i] > counts[best])
                        best = i;
                }
                if (counts[best] >= notes.size() * 0.92f)
                {
                    m_silent.ticksPerRow = numTicks;
                    m_silent.firstTick = best;
                    break;
                }
            }
        }

        player->rewind(m_subsongIndex);
        m_silent.remainingSamples = 0;
        m_silent.isStuck = 0;
        ResetSilentRows(0);
    }

    uint32_t ReplayAdLib::GetNumChannels()
    {
        // the used channels are only known once the song has been scanned
        ScanSilent();
        return std::popcount(m_silent.usedChannels) + (m_silent.hasSamples ? 1 : 0);
    }

    void ReplayAdLib::ResetSilentRows(uint32_t numTicks)
    {
        auto* opl = m_silent.opl;
        opl->ClearRows(0);
        opl->GetLastRow().state = GetSilentState();
        opl->m_position = 0;
        opl->m_nextPosition = m_silent.remainingSamples;
        opl->m_numRowTicks = m_silent.ticksPerRow ? (numTicks + m_silent.ticksPerRow - m_silent.firstTick) % m_silent.ticksPerRow : 0;
    }

    // The silent player runs ahead of the playback to display the next rows
    void ReplayAdLib::UpdateSilentRows(uint32_t numSamples)
    {
        auto* opl = m_silent.opl;
        opl->m_position += numSamples;

        for (uint32_t i = 0; i < 100000 && !opl->Seek(opl->m_position); i++)
        {
            if (m_silent.ticksPerRow == 0)
            {
                // no grid: at least 50ms per row, and split the long ticks
                const auto& lastRow = opl->GetLastRow();
                const auto rowSamples = opl->m_nextPosition - lastRow.position;
                if (rowSamples >= SilentOpl::kRowSamples)
                {
                    const auto state = lastRow.state;
                    opl->AddRow(rowSamples < 2 * SilentOpl::kRowSamples ? opl->m_nextPosition : lastRow.position + SilentOpl::kRowSamples).state = state;
                    opl->m_numRowTicks = 0;
                    continue;
                }
            }
            else if (opl->m_numRowTicks >= m_silent.ticksPerRow)
            {
                opl->AddRow(opl->m_nextPosition);
                opl->m_numRowTicks = 0;
            }

            uint32_t tickSamples;
            if (!UpdateSilent(tickSamples))
                break;
            if (opl->m_numRowTicks++ == 0)
                opl->GetLastRow().state = GetSilentState();
            opl->EndTick(tickSamples);
            opl->m_nextPosition += tickSamples;
        }
    }

    ReplayAdLib::SilentState ReplayAdLib::GetSilentState() const
    {
        auto* player = m_silent.player;
        return { player->getrefresh(), player->getspeed(), player->getorder(), player->getrow(), player->getpattern() };
    }

    Replay::Patterns ReplayAdLib::UpdatePatterns(uint32_t numSamples, uint32_t numLines, uint32_t charWidth, uint32_t spaceWidth, Patterns::Flags flags)
    {
        ScanSilent();

        if (m_silent.hasPatterns)
        {
            auto remainingSamples = m_silent.remainingSamples;
            while (numSamples > 0)
            {
                if (remainingSamples > 0)
                {
                    auto samplesToAdd = Min(numSamples, remainingSamples);
                    remainingSamples -= samplesToAdd;
                    numSamples -= samplesToAdd;
                }
                else if (!UpdateSilent(remainingSamples))
                    break;
            }
            m_silent.remainingSamples = remainingSamples;
        }
        else
            UpdateSilentRows(numSamples);

        if (!ms_patterns && !(flags & Patterns::kEnablePatterns)) // kEnablePatterns has priority over internal flag
            return {};

        CPlayer::PatternInfo info = { .channels = SilentOpl::kNumChannels, .rows = ~0u, .row = m_silent.opl->GetCurrentRow(), .effects = 0, .volume = true };
        if (m_silent.hasPatterns)
            m_silent.player->getpatterninfo(info);
        if (m_silent.usedChannels == 0 || info.row >= info.rows)
            return {};

        const bool hasInstruments = flags & Patterns::kEnableInstruments;
        const bool hasVolumes = (flags & Patterns::kEnableVolume) && info.volume;
        const uint32_t numEffects = (flags & Patterns::kEnableEffects) ? info.effects : 0;
        const char separator = hasInstruments || hasVolumes || numEffects ? '\x7f' : ' ';

        Patterns patterns;
        patterns.lines.Reserve(65536);
        patterns.sizes.Resize(numLines);
        patterns.currentLine = info.row;

        uint16_t size;
        int32_t width;
        const auto addText = [&](const char* text, Patterns::ColorIndex color)
        {
            if (flags & Patterns::kEnableColors)
                patterns.lines.Add(char(0x80 | color));
            for (; *text; text++)
            {
                patterns.lines.Add(*text);
                width += *text == ' ' ? spaceWidth : charWidth;
                size++;
            }
        };
        const auto addNumber = [&](int32_t value, Patterns::ColorIndex color)
        {
            char buf[8] = " ..";
            if (value >= 0)
                sprintf(buf, " %02X", value & 0xff);
            addText(buf, value >= 0 ? color : Patterns::kColorEmpty);
        };

        auto currentRow = int64_t(info.row) - int32_t(numLines) / 2;
        for (uint32_t line = 0; line < numLines; currentRow++, line++)
        {
            size = 0;
            width = 0;

            const SilentOpl::Row* oplRow = m_silent.hasPatterns ? nullptr : m_silent.opl->GetRow(currentRow);
            if (m_silent.hasPatterns ? currentRow >= 0 && currentRow < info.rows : oplRow != nullptr)
            {
                if (flags & Patterns::kEnableRowNumbers)
                {
                    char buf[8];
                    sprintf(buf, "%03d\x7f", int32_t(currentRow % 1000));
                    addText(buf, Patterns::kColorDefault);
                }

                bool isFirst = true;
                for (uint32_t channel = 0, e = Min(info.channels, 32u); channel < e; channel++)
                {
                    if (!(m_silent.usedChannels & (1u << channel)))
                        continue;

                    if (!isFirst)
                    {
                        const char buf[] = { separator, 0 };
                        addText(buf, Patterns::kColorEmpty);
                    }
                    isFirst = false;

                    CPlayer::PatternCell cell;
                    if (oplRow)
                    {
                        cell.note = oplRow->cells[channel].note;
                        cell.instrument = oplRow->cells[channel].instrument;
                        cell.volume = oplRow->cells[channel].volume;
                    }
                    else
                        m_silent.player->getpatterncell(uint32_t(currentRow), channel, cell);

                    if (cell.note == cell.KeyOff)
                        addText("===", Patterns::kColorEmpty);
                    else if (cell.note < 0)
                        addText("...", Patterns::kColorEmpty);
                    else if (oplRow && channel >= SilentOpl::kNumMelodics)
                    {
                        static const char* const drums[] = { "BD\x7f", "SD\x7f", "TT\x7f", "CY\x7f", "HH\x7f" };
                        addText(drums[channel - SilentOpl::kNumMelodics], Patterns::kColorText);
                    }
                    else
                    {
                        static const char* const names[] = { "C-", "C#", "D-", "D#", "E-", "F-", "F#", "G-", "G#", "A-", "A#", "B-" };
                        const char buf[] = { names[cell.note % 12][0], names[cell.note % 12][1], char('0' + Min(cell.note / 12, 9)), 0 };
                        addText(buf, Patterns::kColorText);
                    }

                    if (hasInstruments)
                        addNumber(cell.instrument, Patterns::kColorInstrument);
                    if (hasVolumes)
                        addNumber(cell.volume, Patterns::kColorVolume);
                    for (uint32_t i = 0; i < numEffects; i++)
                    {
                        addText(" ", Patterns::kColorEmpty);
                        const auto& effect = cell.effects[i];
                        if (effect.text[0])
                            addText(effect.text, effect.type == cell.Pitch ? Patterns::kColorPitch
                                : effect.type == cell.Volume ? Patterns::kColorVolume
                                : effect.type == cell.Global ? Patterns::kColorGlobal
                                : Patterns::kColorText);
                        else
                            addText("...", Patterns::kColorEmpty);
                    }
                }
                patterns.width = width;
            }
            patterns.sizes[line] = size;
            patterns.lines.Add('\0');
        }

        return patterns;
    }

    const Replay::Properties& ReplayAdLib::BuildProperties()
    {
        // build realtime basic info
        auto& property = m_silent.properties[0];
        property.numEntries = 0;
        property.data.Clear();

        auto str = m_silent.player->getauthor();
        property.Add("Artist", Property::kIsNotEditable, str.c_str(), Property::kIsEditable);
        str = m_silent.player->gettitle();
        property.Add("Title", Property::kIsNotEditable, str.c_str(), Property::kIsEditable);
        str = m_silent.player->getdesc();
        property.Add("Description", Property::kIsNotEditable, str.c_str(), Property::kIsEditable);
        str = m_silent.player->gettype();
        property.Add("Type", Property::kIsNotEditable, str.c_str(), Property::kIsEditable);

        str = std::to_string(GetNumChannels());
        property.Add("Channels", Property::kIsNotEditable, str.c_str(), Property::kIsEditable);

        // without patterns, the silent player is running ahead
        const auto* oplRow = m_silent.hasPatterns ? nullptr : m_silent.opl->GetRow(m_silent.opl->GetCurrentRow());
        const auto state = oplRow ? oplRow->state : GetSilentState();

        char buf[16];
        sprintf(buf, "%.2fHz", state.refresh);
        property.Add("Refresh", Property::kIsNotEditable, buf, Property::kIsNotEditable);
        if (state.speed)
        {
            sprintf(buf, "%u", state.speed);
            property.Add("Speed", Property::kIsNotEditable, buf, Property::kIsNotEditable);
        }
        if (m_silent.player->getorders())
        {
            sprintf(buf, "%d", state.order);
            property.Add("Order", Property::kIsNotEditable, buf, Property::kIsNotEditable);
            sprintf(buf, "%d", state.row);
            property.Add("Row", Property::kIsNotEditable, buf, Property::kIsNotEditable);
        }
        if (m_silent.player->getpatterns())
        {
            sprintf(buf, "%d", state.pattern);
            property.Add("Pattern", Property::kIsNotEditable, buf, Property::kIsNotEditable);
        }

        return m_silent.properties;
    }
}
// namespace rePlayer