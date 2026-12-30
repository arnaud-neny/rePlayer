#include "SkalePlayer.h"

#include <algorithm>
#include <math.h>
#include <stdio.h>

namespace skale
{
    namespace
    {
        void MixFrames(Frame* output, const Frame* input, uint32_t numFrames, float left, float right)
        {
            for (uint32_t i = 0; i < numFrames; i++)
            {
                output[i].left = float(double(input[i].left) * left + output[i].left);
                output[i].right = float(double(input[i].right) * right + output[i].right);
            }
        }
    }
    // namespace

    Player* Player::Create(const uint8_t* data, size_t size)
    {
        auto song = Song::Load(data, size);
        return song ? new Player(std::move(song)) : nullptr;
    }

    Player::Player(std::unique_ptr<Song>&& song)
        : m_song(std::move(song))
    {
        FindSubsongs();
        SetSubsong(0);
    }

    Player::Player(const Player& other)
        : m_song(other.m_song)
        , m_isUsingEffectG(other.m_isUsingEffectG)
        , m_subsongs(other.m_subsongs)
    {
        SetSubsong(0);
    }

    std::vector<std::string> Player::GetWarnings() const
    {
        std::vector<std::string> warnings;

        const auto getFilename = [](const std::string& path) { return path.substr(path.find_last_of("/\\") + 1); };
        // same numbers as in the tracker
        const auto getLabel = [](const char* type, uint32_t number, const char* format, const std::string& name)
        {
            char buf[16];
            snprintf(buf, sizeof(buf), format, number);
            auto label = std::string(type) + " " + buf;
            const auto length = name.find_last_not_of(' ') + 1;
            return length ? label + " \"" + name.substr(0, length) + "\"" : label;
        };
        const auto checkOutput = [&](const std::string& label, uint8_t bus)
        {
            if (bus)
                warnings.push_back(label + " is sent to another output (" + std::to_string(bus + 1) + ") and isn't mixed");
        };

        // file
        if (m_song->isTruncated)
            warnings.push_back("The file is truncated or damaged");
        if (m_song->hasUnknownData)
            warnings.push_back("Some unknown data are ignored");
        for (uint32_t i = 0; i < GetNumSubsongs(); i++)
        {
            if (GetNumFrames(i) == 0)
                warnings.push_back((GetNumSubsongs() > 1 ? "Subsong " + std::to_string(i + 1) + ": t" : std::string("T")) + "he end isn't found, the duration is unknown");
        }

        // patterns
        bool isUsed[256] = {};
        bool isUsingEffectG = false;
        bool areEffectsEnabled[kMaxEffects];
        for (uint32_t i = 0; i < kMaxEffects; i++)
            areEffectsEnabled[i] = m_song->effects[i].isEnabled;
        for (uint32_t order = 0; order < m_song->numOrders; order++)
        {
            auto* pattern = m_song->patterns[m_song->orders[order]].get();
            for (uint32_t channel = 0; pattern && channel < m_song->numChannels; channel++)
            {
                for (uint32_t row = 0; row < pattern->numRows; row++)
                {
                    const auto cell = pattern->GetCell(channel, row);
                    isUsed[cell.instrument] = true;
                    auto* instrument = m_song->GetInstrument(cell.instrument - 1u);
                    const auto effect = instrument && cell.effect < Instrument::kNumEffects ? instrument->effects[cell.effect] : cell.effect;
                    const auto effectIndex = (cell.param >> 4) - 1u;
                    if (effect == 0x10 && effectIndex < kMaxEffects && (cell.param & 0xf) <= 1)
                    {
                        isUsingEffectG = true;
                        areEffectsEnabled[effectIndex] |= m_isUsingEffectG && (cell.param & 0xf) == 1;
                    }
                }
            }
        }
        if (isUsingEffectG && !m_isUsingEffectG)
            warnings.push_back("The command G (effect on/off) is disabled in the settings");

        // instruments
        for (uint32_t i = 0; i < kMaxInstruments; i++)
        {
            if (!isUsed[i + 1])
                continue;

            auto* instrument = m_song->GetInstrument(i);
            const auto label = getLabel("Instrument", i + 1, "%02X", instrument ? instrument->name : std::string());
            if (instrument == nullptr)
            {
                warnings.push_back(label + " is missing");
                continue;
            }
            if (instrument->isMuted)
                continue;
            if (instrument->isMidi)
                warnings.push_back(label + " is a midi instrument and isn't played");
            if (!instrument->synth.empty())
                warnings.push_back(label + " uses an unsupported synth: " + getFilename(instrument->synth));
            if (instrument->isRouted)
                checkOutput(label, instrument->bus);
            for (uint32_t j = 0; j < Instrument::kMaxSamples; j++)
            {
                auto* sample = instrument->samples[j].get();
                if (sample && sample->isIncomplete)
                    warnings.push_back(label + ": " + getLabel("sample", j, "%u", sample->name) + (sample->numValues ? " is incomplete" : " can't be decoded"));
            }
        }

        // mixer
        for (auto& synth : m_song->synths)
            warnings.push_back(getLabel("Synth", synth.index + 1, "%u", synth.name) + " isn't supported: " + getFilename(synth.path));
        for (uint32_t i = 0; i < kMaxGroups; i++)
        {
            if (m_song->groups[i].isEnabled)
                checkOutput("Group " + std::to_string(i + 1), m_song->groups[i].bus);
        }
        for (uint32_t i = 0; i < kMaxEffects; i++)
        {
            auto& effect = m_song->effects[i];
            if (effect.path.empty() || !areEffectsEnabled[i] || effect.isMuted)
                continue;
            const auto label = getLabel("Effect", i + 1, "%u", effect.name);
            if (Effect::Create(effect) == nullptr)
                warnings.push_back(label + " is missing: " + getFilename(effect.path));
            else
                checkOutput(label, effect.bus);
        }
        if (m_song->hasMasterEffects)
            warnings.push_back("The master effects aren't supported");

        return warnings;
    }

    void Player::SetSubsong(uint32_t subsongIndex)
    {
        m_firstOrder = subsongIndex < m_subsongs.size() ? m_subsongs[subsongIndex].order : 0;
        Reset();
    }

    uint32_t Player::GetNumFrames(uint32_t subsongIndex) const
    {
        return subsongIndex < m_subsongs.size() ? m_subsongs[subsongIndex].numFrames : 0;
    }

    uint32_t Player::Render(Frame* frames, uint32_t numFrames)
    {
        uint32_t numRenderedFrames = 0;
        while (numRenderedFrames < numFrames)
        {
            if (m_blockPosition == m_blockLoopPosition)
            {
                if (numRenderedFrames == 0)
                {
                    m_blockLoopPosition = kNotLooping;
                    if (m_speed == 0) // the song is stopped, so restart it
                        Reset();
                }
                break;
            }
            if (m_blockPosition == kNumBlockFrames)
                RenderBlock();

            auto numFramesToCopy = std::min(std::min(kNumBlockFrames, m_blockLoopPosition) - m_blockPosition, numFrames - numRenderedFrames);
            std::copy_n(m_block + m_blockPosition, numFramesToCopy, frames + numRenderedFrames);
            m_blockPosition += numFramesToCopy;
            numRenderedFrames += numFramesToCopy;
        }
        return numRenderedFrames;
    }

    void Player::Skip(uint32_t numFrames)
    {
        m_numSkippedFrames += numFrames;
        for (;;)
        {
            const auto numFramesToSkip = GetNumFramesToSkip();
            if (m_numSkippedFrames < numFramesToSkip)
                break;
            const auto numRemainingFrames = m_numSkippedFrames - numFramesToSkip;
            if (SkipFrames(numFramesToSkip) && m_speed == 0) // the song is stopped, so restart it
                Reset();
            m_numSkippedFrames = numRemainingFrames;
        }
    }

    void Player::Reset()
    {
        for (uint32_t i = 0; i < kMaxInstruments; i++)
        {
            if (auto* instrument = m_song->GetInstrument(i))
            {
                m_instruments[i].isFilterEnabled = instrument->filter.isEnabled;
                m_instruments[i].lfoPhase = instrument->filter.lfoPhase;
                std::fill(std::begin(m_instruments[i].envelopes), std::end(m_instruments[i].envelopes), 0);
            }
        }
        for (uint32_t i = 0; i < kMaxChannels; i++)
        {
            m_channels[i] = {};
            m_channels[i].voice = m_voices + i;
            m_backgroundVoices[i] = m_voices + kMaxChannels + i;
        }
        for (auto& voice : m_voices)
            voice = {};
        for (uint32_t i = 0; i < kMaxEffects; i++)
        {
            m_effects[i] = nullptr;
            m_areEffectsEnabled[i] = m_song->effects[i].isEnabled;
        }
        m_areEffectsCreated = false;
        m_backgroundVoiceIndex = 0;
        m_random = 1;

        m_speed = m_song->speed;
        SetTempo(m_song->bpm);

        m_tickPosition = 0;
        m_tick = ~0u;
        m_row = m_rowStep = 0;
        m_order = m_firstOrder;
        m_patternDelay = 0;
        m_isLoopingPattern = m_isJumping = m_isBreaking = false;
        m_loopRow = m_jumpOrder = m_breakRow = 0;

        m_numSkippedFrames = 0;
        m_numBlockTickFrames = 0;
        m_blockPosition = kNumBlockFrames;
        m_blockLoopPosition = kNotLooping;

        m_visitedRows.clear();
        Tick();
    }

    void Player::SetTempo(uint32_t bpm)
    {
        m_bpm = std::clamp(bpm, 32u, 255u);
        m_numTickFrames = float(kSampleRate / (m_bpm * 2 * 0.2));
        m_envelopeStep = float(50.0 / (m_bpm * 2 * 0.2));
    }

    ////////////////////////////////////////////////////////////////////////////
    // Sequencer
    ////////////////////////////////////////////////////////////////////////////

    void Player::FindSubsongs()
    {
        // run the sequencer, without the mixer, from every order that can't be reached by the previous subsongs
        bool isPlayed[kMaxOrders] = {};
        uint32_t numScannedFrames = 0;
        for (uint32_t order = 0; order < m_song->numOrders && numScannedFrames < kMaxScannedFrames; order++)
        {
            if (isPlayed[order])
                continue;

            m_firstOrder = order;
            Reset();

            Subsong subsong = { order, 0 };
            bool hasNotes = order == 0;
            uint32_t numFrames = 0;
            for (bool isLooping = false; numScannedFrames < kMaxScannedFrames;)
            {
                const bool isNewOrder = !isPlayed[m_order];
                if (isNewOrder)
                {
                    isPlayed[m_order] = true;
                    auto* pattern = m_song->patterns[m_song->orders[m_order]].get();
                    hasNotes |= pattern && pattern->HasNotes();
                }
                if (isLooping && (!isNewOrder || m_speed == 0))
                    break;

                const auto numFramesToSkip = GetNumFramesToSkip();
                numFrames += numFramesToSkip;
                numScannedFrames += numFramesToSkip;
                isLooping = SkipFrames(numFramesToSkip);
                if (isLooping && subsong.numFrames == 0)
                    subsong.numFrames = numFrames;
            }
            if (hasNotes)
                m_subsongs.push_back(subsong);
        }
    }

    uint32_t Player::GetNumFramesToSkip()
    {
        if (m_blockPosition == kNumBlockFrames)
        {
            m_blockPosition = 0;
            m_numBlockTickFrames = uint32_t(m_numTickFrames);
        }
        return GetNumFramesToTick(m_numBlockTickFrames, kNumBlockFrames - m_blockPosition);
    }

    bool Player::SkipFrames(uint32_t numFrames)
    {
        m_blockPosition += numFrames;
        return Advance(m_numBlockTickFrames, numFrames);
    }

    uint32_t Player::GetNumFramesToTick(uint32_t numTickFrames, uint32_t maxFrames) const
    {
        return std::min(numTickFrames > m_tickPosition ? numTickFrames - m_tickPosition : numTickFrames, maxFrames);
    }

    bool Player::Advance(uint32_t numTickFrames, uint32_t numFrames)
    {
        m_tickPosition += numFrames;
        if (m_tickPosition < numTickFrames)
            return false;
        m_tickPosition -= numTickFrames;
        return Tick();
    }

    bool Player::Tick()
    {
        bool isLooping = false;
        m_tick++;
        if (m_speed != 0)
        {
            if (m_tick >= m_speed)
            {
                m_tick = 0;
                if (m_patternDelay == 0)
                {
                    isLooping = NextRow();
                    ProcessRow();
                }
                else
                    m_patternDelay--;
            }
            else
                ProcessTick();
        }

        for (auto& channel : m_channels)
            channel.voice->UpdateEnvelopes(m_envelopeStep);
        for (auto* voice : m_backgroundVoices)
            voice->UpdateEnvelopes(m_envelopeStep);
        for (auto& voice : m_voices)
            voice.Update();
        return isLooping || m_speed == 0;
    }

    bool Player::NextRow()
    {
        const auto getNumRows = [this]()
        {
            auto* pattern = m_song->patterns[m_song->orders[m_order]].get();
            return pattern ? pattern->numRows : Pattern().numRows;
        };

        bool isEnding = false;
        bool isNewOrder = m_isBreaking || m_isJumping;
        if (m_isLoopingPattern)
            m_row = m_loopRow;
        if (m_isBreaking)
        {
            isEnding = SetOrder(m_order + 1);
            m_row = m_breakRow < getNumRows() ? m_breakRow : 0;
        }
        else if (!m_isLoopingPattern)
        {
            m_row += m_rowStep;
            if (m_row >= getNumRows())
            {
                isNewOrder = true;
                isEnding = SetOrder(m_order + 1);
                m_row = 0;
            }
        }
        if (m_isJumping)
        {
            if (!m_isBreaking)
                m_row = 0;
            m_order = m_jumpOrder < m_song->numOrders ? m_jumpOrder : m_firstOrder;
            isEnding = false;
        }
        m_rowStep = 1;
        return VisitRow(isNewOrder, isEnding);
    }

    bool Player::VisitRow(bool isNewOrder, bool isEnding)
    {
        // the original only notifies the end of the orders, so it misses the songs looping with a jump;
        // here, the song is looping when it's back to a row already played, except when the row is repeated by a pattern loop (its counters are different)
        uint64_t id = m_order * uint64_t(kMaxRows) + m_row;
        for (auto& channel : m_channels)
            id = id * 0x100000001b3ull + (isNewOrder ? 0 : uint64_t(channel.loopCount + 1));

        const bool isLooping = !m_visitedRows.insert(id).second || isEnding;
        if (isLooping)
            m_visitedRows = { id }; // to detect the next loop
        return isLooping;
    }

    bool Player::SetOrder(uint32_t order)
    {
        const bool isLooping = order >= m_song->numOrders;
        m_order = isLooping ? std::max(m_song->restart, m_firstOrder) : order; // don't leave the subsong
        return isLooping;
    }

    void Player::ProcessRow()
    {
        m_isLoopingPattern = m_isJumping = m_isBreaking = false;
        m_loopRow = m_jumpOrder = 0;

        auto* pattern = m_song->patterns[m_song->orders[m_order]].get();
        uint8_t delays[kMaxChannels] = {};
        for (uint32_t i = 0; i < m_song->numChannels; i++)
        {
            auto& channel = m_channels[i];
            const auto cell = pattern ? pattern->GetCell(i, m_row) : Cell();

            if (channel.command == Command::kArpeggio && channel.param)
                channel.voice->SetNote(channel.arpeggioNote);
            const bool wasVibrato = channel.command == Command::kVibrato || channel.command == Command::kVibratoVolumeSlide;
            const bool wasTremolo = channel.command == Command::kTremolo;

            // the effects can be remapped per instrument
            auto effect = cell.effect;
            const auto instrumentIndex = cell.instrument ? cell.instrument - 1u : channel.voice->playingInstrument;
            if (auto* instrument = m_song->GetInstrument(instrumentIndex))
            {
                if (effect < Instrument::kNumEffects)
                    effect = instrument->effects[effect];
                if (effect == 0x11 && (cell.param & 0xf) <= 1)
                    m_instruments[instrumentIndex].isFilterEnabled = (cell.param & 0xf) == 1;
            }

            if (wasVibrato && effect != 4 && effect != 6)
                channel.voice->SetPeriod(channel.vibratoPeriod);

            auto note = cell;
            if (effect == 0xc)
                note.volume = cell.param;
            channel.delayedCell = effect == 0xe && ((cell.param >> 4) == 0x9 || (cell.param >> 4) == 0xd) ? note : channel.delayedCell;
            if (effect == 3)
                note.note = Cell::kNoNote;
            bool isTriggered = false;
            if (effect != 0xe || (cell.param >> 4) != 0xd)
                isTriggered = Trigger(channel, note, effect != 3);

            ProcessVolumeColumn(channel, cell.volume);

            channel.command = Command::kNone;
            channel.param = 0;
            ProcessEffect(channel, cell, effect, wasVibrato, wasTremolo);

            if (effect == 0x14 && isTriggered)
                delays[i] = cell.param;
        }

        for (uint32_t i = 0; i < m_song->numChannels; i++)
        {
            if (delays[i])
                m_channels[i].voice->SetDelay(uint32_t(double(m_speed) * delays[i] * m_numTickFrames * 0.00392156886f));
        }
    }

    void Player::ProcessVolumeColumn(Channel& channel, uint16_t volume)
    {
        channel.volumeSlide = 0;
        if (volume < Cell::kNoVolume)
            channel.voice->SetChannelVolume(volume);
        else if (volume & 0x8000)
        {
            const uint8_t param = volume & 0xf;
            switch ((volume >> 4) & 0xf)
            {
            case 0x6:
                channel.volumeSlide = -param * 2;
                break;
            case 0x7:
                channel.volumeSlide = param * 2;
                break;
            case 0x8:
                SlideVolume(channel, -param * 2);
                break;
            case 0x9:
                SlideVolume(channel, param * 2);
                break;
            case 0xc:
                channel.voice->SetPan(param << 4);
                break;
            }
        }
    }

    void Player::ProcessEffect(Channel& channel, const Cell& cell, uint8_t effect, bool wasVibrato, bool wasTremolo)
    {
        auto& voice = *channel.voice;
        const auto param = cell.param;
        const uint8_t high = param >> 4;
        const uint8_t low = param & 0xf;

        const auto setCommand = [&](Command command, uint8_t commandParam)
        {
            channel.command = command;
            channel.param = commandParam;
        };
        const auto updateMemory = [param](uint8_t& memory)
        {
            if (param)
                memory = param;
            return memory;
        };
        const auto updateVolumeSlide = [&]()
        {
            if ((high == 0) != (low == 0))
                channel.volumeSlideParam = param;
            return channel.volumeSlideParam;
        };

        switch (effect)
        {
        case 0x0:
            if (voice.isActive && param)
            {
                setCommand(Command::kArpeggio, param);
                channel.arpeggioNote = uint8_t(voice.subVoices[0].note);
            }
            break;
        case 0x1:
            setCommand(Command::kPortamentoUp, updateMemory(channel.portamentoUp));
            break;
        case 0x2:
            setCommand(Command::kPortamentoDown, updateMemory(channel.portamentoDown));
            break;
        case 0x3:
            if (cell.note < Cell::kNoNote)
                channel.tonePortamentoNote = cell.note;
            if (channel.tonePortamentoNote != Cell::kNoNote)
                setCommand(Command::kTonePortamento, updateMemory(channel.tonePortamento));
            break;
        case 0x4:
            if (high)
                channel.vibrato.param = (channel.vibrato.param & 0xf) | (param & 0xf0);
            if (low)
                channel.vibrato.param = (channel.vibrato.param & 0xf0) | low;
            if (!wasVibrato)
                channel.vibratoPeriod = float(voice.subVoices[0].period);
            setCommand(Command::kVibrato, channel.vibrato.param);
            break;
        case 0x5:
            setCommand(Command::kTonePortamentoVolumeSlide, updateVolumeSlide());
            break;
        case 0x6:
            if (!wasVibrato)
                channel.vibratoPeriod = float(voice.subVoices[0].period);
            setCommand(Command::kVibratoVolumeSlide, updateVolumeSlide());
            break;
        case 0x7:
            setCommand(Command::kTremolo, updateMemory(channel.tremolo.param));
            if (!wasTremolo)
                channel.tremoloVolume = voice.currentVolume;
            break;
        case 0x8:
            voice.SetPan(param);
            break;
        case 0x9:
            voice.SetOffset(updateMemory(channel.sampleOffset) << 8);
            break;
        case 0xa:
            setCommand(Command::kVolumeSlide, updateVolumeSlide());
            break;
        case 0xb:
            if (!m_isJumping)
            {
                m_isJumping = true;
                m_jumpOrder = param;
            }
            break;
        case 0xc:
            voice.SetChannelVolume(std::min(param, uint8_t(0x80)));
            break;
        case 0xd:
            if (!m_isBreaking)
            {
                m_isBreaking = true;
                m_breakRow = high < 10 && low < 10 ? high * 10 + low : param;
            }
            break;
        case 0xe:
            ProcessExtendedEffect(channel, cell);
            break;
        case 0xf:
            if (param >= 0x20)
                SetTempo(param);
            else
                m_speed = param; // 0 is the end of the song
            break;
        case 0x10:
            // A and B are for the master effects
            if (high >= 1 && high <= kMaxEffects && low <= 1)
                m_areEffectsEnabled[high - 1] = low == 1;
            break;
        case 0x12:
            voice.cutoff = float(double(param) * 0.00392156886f * 10000.0);
            break;
        case 0x13:
            voice.resonance = float(double(param) * 0.00392156886f * 0.999899983f);
            break;
        }
    }

    void Player::ProcessExtendedEffect(Channel& channel, const Cell& cell)
    {
        auto& voice = *channel.voice;
        const uint8_t param = cell.param & 0xf;
        switch (cell.param >> 4)
        {
        case 0x1:
            voice.SetPeriod(voice.subVoices[0].period - param * 4);
            break;
        case 0x2:
            voice.SetPeriod(voice.subVoices[0].period + param * 4);
            break;
        case 0x6:
            if (param == 0)
                channel.loopRow = uint8_t(m_row);
            else
            {
                if (channel.loopCount < 0)
                    channel.loopCount = param;
                else if (--channel.loopCount == 0)
                {
                    channel.loopCount = -1;
                    break;
                }
                m_isLoopingPattern = true;
                m_loopRow = channel.loopRow;
            }
            break;
        case 0x9:
            channel.command = Command::kRetrigger;
            channel.param = param;
            break;
        case 0xa:
            SlideVolume(channel, param * 2);
            break;
        case 0xb:
            SlideVolume(channel, -param * 2);
            break;
        case 0xc:
            channel.command = Command::kNoteCut;
            channel.param = param;
            break;
        case 0xd:
            channel.command = Command::kNoteDelay;
            channel.param = param;
            break;
        case 0xe:
            m_patternDelay = param;
            break;
        }
    }

    void Player::ProcessTick()
    {
        for (uint32_t i = 0; i < m_song->numChannels; i++)
        {
            auto& channel = m_channels[i];
            auto& voice = *channel.voice;
            const auto param = channel.param;
            switch (channel.command)
            {
            case Command::kNone:
                break;
            case Command::kPortamentoUp:
                voice.SetPeriod(voice.subVoices[0].period - param * 4);
                break;
            case Command::kPortamentoDown:
                voice.SetPeriod(voice.subVoices[0].period + param * 4);
                break;
            case Command::kTonePortamento:
                TonePortamento(channel);
                break;
            case Command::kVibrato:
                Vibrato(channel);
                break;
            case Command::kTonePortamentoVolumeSlide:
                TonePortamento(channel);
                SlideVolume(channel, channel.volumeSlideParam);
                break;
            case Command::kVibratoVolumeSlide:
                Vibrato(channel);
                SlideVolume(channel, channel.volumeSlideParam);
                break;
            case Command::kTremolo:
                Tremolo(channel);
                break;
            case Command::kVolumeSlide:
                SlideVolume(channel, channel.volumeSlideParam);
                break;
            case Command::kArpeggio:
            {
                const uint8_t offsets[] = { 0, uint8_t(param & 0xf), uint8_t(param >> 4) };
                voice.SetNote(channel.arpeggioNote + offsets[m_tick % 3]);
                break;
            }
            case Command::kRetrigger:
                if (param && (m_tick % param) == 0)
                    Trigger(channel, channel.delayedCell, true);
                break;
            case Command::kNoteCut:
                if (m_tick >= param)
                    voice.SetChannelVolume(0);
                break;
            case Command::kNoteDelay:
                if (m_tick >= param)
                {
                    Trigger(channel, channel.delayedCell, true);
                    channel.command = Command::kNone;
                    channel.param = 0;
                }
                break;
            }
        }

        for (uint32_t i = 0; i < m_song->numChannels; i++)
            SlideVolume(m_channels[i], int32_t(m_channels[i].volumeSlide));
    }

    void Player::TonePortamento(Channel& channel)
    {
        const auto& subVoice = channel.voice->subVoices[0];
        const auto note = std::max(0, int8_t(channel.voice->noteOffset) + channel.tonePortamentoNote);
        const auto target = 7680.0 - note * 64 - subVoice.originalFineTune / 2;
        const auto step = channel.tonePortamento * 4;
        if (subVoice.period > target)
            channel.voice->SetPeriod(float(std::max(subVoice.period - step, target)));
        else if (subVoice.period < target)
            channel.voice->SetPeriod(float(std::min(subVoice.period + step, target)));
    }

    void Player::Vibrato(Channel& channel)
    {
        const auto delta = (channel.vibrato.GetValue() / 128) * 4;
        channel.voice->SetPeriod(float(double(channel.vibratoPeriod) + (channel.vibrato.isNegative ? -delta : delta)));
        channel.vibrato.Update();
    }

    void Player::Tremolo(Channel& channel)
    {
        const auto delta = (channel.tremolo.GetValue() / 64) * 2;
        channel.voice->SetChannelVolume(std::clamp(channel.tremoloVolume + (channel.tremolo.isNegative ? -delta : delta), 0, 0x80));
        channel.tremolo.Update();
    }

    void Player::Oscillator::Update()
    {
        position += param >> 4;
        if (position > 0x1f)
        {
            position -= 0x20;
            isNegative = !isNegative;
        }
    }

    int32_t Player::Oscillator::GetValue() const
    {
        static constexpr uint8_t kSine[] = {
            0, 24, 49, 74, 97, 120, 141, 161, 180, 197, 212, 224, 235, 244, 250, 253,
            255, 253, 250, 244, 235, 224, 212, 197, 180, 161, 141, 120, 97, 74, 49, 24
        };
        return kSine[position] * (param & 0xf);
    }

    void Player::SlideVolume(Channel& channel, int32_t delta)
    {
        auto volume = channel.voice->channelVolume;
        if (delta > 0)
            channel.voice->SetChannelVolume(std::min(volume + delta, 0x80));
        else if (delta < 0)
            channel.voice->SetChannelVolume(std::max(volume + delta, 0));
    }

    void Player::SlideVolume(Channel& channel, uint8_t param)
    {
        if ((param & 0xf) == 0)
            SlideVolume(channel, (param >> 4) * 2);
        else if ((param >> 4) == 0)
            SlideVolume(channel, -param * 2);
    }

    ////////////////////////////////////////////////////////////////////////////
    // Notes
    ////////////////////////////////////////////////////////////////////////////

    bool Player::Trigger(Channel& channel, const Cell& cell, bool isRestartingEnvelopes)
    {
        auto& voice = *channel.voice;
        const auto volume = uint8_t(cell.volume);
        if (cell.note == Cell::kNoteOff)
        {
            if (voice.HasEnvelope())
                voice.isReleased = true;
            else
                channel.isStopping = true;
            return false;
        }

        if (cell.note != Cell::kNoNote)
        {
            if (cell.instrument)
                NoteOn(channel, cell.instrument - 1, cell.note, volume);
            else if (m_song->GetInstrument(voice.instrument))
                NoteOn(channel, voice.instrument, cell.note, uint8_t(voice.channelVolume));
            else
                return false;
            return true;
        }

        if (cell.instrument)
        {
            // the original only takes the new instrument on an unused voice, otherwise it always restarts the current one
            const auto note = voice.GetNote();
            if (voice.instrument == Voice::kNoInstrument)
                NoteOn(channel, cell.instrument - 1, note, volume);
            else if (auto* instrument = m_song->GetInstrument(voice.instrument); instrument && note < Cell::kNumNotes)
            {
                if (auto* sample = instrument->FindSample(note, 0, 0x7f))
                {
                    if (isRestartingEnvelopes)
                        StartEnvelopes(voice, voice.instrument, sample->pan, 1000.0f, 0.8f);
                    voice.fadeSpeed = instrument->fadeOut;
                    voice.fade = Voice::kMaxFade;
                    voice.isReleased = false;
                    voice.SetChannelVolume(sample->volume);
                    voice.subVoices[0].Restart(voice.isActive);
                }
            }
        }
        return false;
    }

    void Player::NoteOn(Channel& channel, uint32_t instrumentIndex, uint8_t note, uint8_t volume)
    {
        auto* instrument = m_song->GetInstrument(instrumentIndex);
        if (note >= Cell::kNumNotes || instrument == nullptr || instrument->isMidi)
            return;

        const auto key = note + instrument->transpose;
        const auto velocity = std::min(volume, uint8_t(0x7f));
        auto* sample = instrument->FindSample(key, 0, velocity);
        if (sample == nullptr)
            return;

        const auto getNote = [&](const Sample& s) { return std::clamp(s.relativeNote + instrument->transpose + (instrument->keys[note].isFixed ? 0x3c : note), 0, 0x7e); };
        const auto getFineTune = [&](const Sample& s) { return int8_t(s.fineTune + instrument->fineTune); };

        const auto cutoff = UpdateLfo(instrumentIndex);
        ReleaseVoice(channel);

        auto& voice = *channel.voice;
        voice.isActive = true;
        voice.numSubVoices = 1;
        StartEnvelopes(voice, instrumentIndex, sample->pan, cutoff, instrument->filter.resonance);
        voice.fadeSpeed = instrument->fadeOut;
        voice.fade = Voice::kMaxFade;
        voice.isReleased = false;
        voice.SetChannelVolume(volume < Cell::kNoVolume ? volume : sample->volume);
        voice.currentVolume = 0;

        voice.isMuted = instrument->isMuted;
        voice.isRouted = instrument->isRouted && instrument->bus == 0;
        voice.instrument = voice.playingInstrument = uint8_t(instrumentIndex);
        voice.newNoteAction = instrument->newNoteAction;
        voice.groups = instrument->groups;
        voice.volumes[0] = float(2.0 * (1.0 - instrument->pan) * instrument->volume);
        voice.volumes[1] = float(2.0 * instrument->pan * instrument->volume);
        for (uint32_t i = 0; i < kMaxEffects; i++)
            voice.sends[i] = instrument->sends[i].isEnabled ? instrument->sends[i].gain : 0.0f;
        voice.isFilterEnabled = m_instruments[instrumentIndex].isFilterEnabled;
        voice.filter.Reset(instrument->filter.type);
        for (uint32_t i = 0; i < kNumEqualizerBands; i++)
        {
            const auto& band = instrument->equalizer[i];
            voice.equalizer[i].Setup(band.isEnabled, band.gain, band.frequency);
        }

        const auto playedNote = getNote(*sample);
        voice.noteOffset = uint8_t(playedNote - note);
        voice.subVoices[0].pan = voice.subVoices[0].targetPan;
        voice.subVoices[0].Start(*sample, playedNote, getFineTune(*sample));

        const auto numSamples = instrument->FindLayer(key, velocity)->numSamples;
        for (uint32_t i = 1; i < numSamples; i++)
        {
            if (auto* subSample = instrument->FindSample(key, i, velocity))
            {
                auto& subVoice = voice.subVoices[voice.numSubVoices++];
                subVoice.Start(*subSample, getNote(*subSample), getFineTune(*subSample));
                subVoice.panEnvelope.isEnabled = false;
                voice.SetPan(subVoice, subSample->pan);
            }
        }

        channel.vibrato.Reset();
        channel.vibratoPeriod = float(voice.subVoices[0].period);
        channel.tremolo.Reset();
    }

    void Player::ReleaseVoice(Channel& channel)
    {
        auto* voice = channel.voice;
        if (voice->HasEnvelope())
            voice->isReleased = true;

        if (voice->isActive || voice->subVoices[0].numKillFrames)
        {
            // keep playing the current note in background
            const bool isContinuing = voice->newNoteAction == 1;
            auto& backgroundVoice = m_backgroundVoices[isContinuing ? m_backgroundVoiceIndex : &channel - m_channels];
            std::swap(channel.voice, backgroundVoice);
            if (isContinuing && voice->HasEnvelope())
                voice->fadeSpeed = std::max(voice->fadeSpeed, 200u);
            else
                voice->Kill();
            if (isContinuing)
                m_backgroundVoiceIndex = (m_backgroundVoiceIndex + 1) % kMaxChannels;
            channel.voice->Reset();
        }
    }

    void Player::StartEnvelopes(Voice& voice, uint32_t instrumentIndex, uint8_t pan, float cutoff, float resonance)
    {
        // each time, the next enabled envelope is used
        const auto getEnvelope = [&](Instrument::EnvelopeType type) -> const Envelope&
        {
            auto& envelopes = m_song->instruments[instrumentIndex]->envelopes[type];
            auto& nextIndex = m_instruments[instrumentIndex].envelopes[type];
            auto index = nextIndex;
            for (uint32_t i = 0; i < Instrument::kNumEnvelopes; i++)
            {
                const auto envelopeIndex = (nextIndex + i) % Instrument::kNumEnvelopes;
                if (envelopes[envelopeIndex].isEnabled)
                {
                    index = envelopeIndex;
                    break;
                }
            }
            nextIndex = (index + 1) % Instrument::kNumEnvelopes;
            return envelopes[index];
        };

        voice.volumeEnvelope.Start(getEnvelope(Instrument::kVolumeEnvelope));
        voice.subVoices[0].panEnvelope.Start(getEnvelope(Instrument::kPanEnvelope));
        voice.cutoffEnvelope.Start(getEnvelope(Instrument::kCutoffEnvelope));
        voice.resonanceEnvelope.Start(getEnvelope(Instrument::kResonanceEnvelope));

        if (voice.volumeEnvelope.isEnabled)
        {
            if (voice.isActive)
            {
                voice.volumeEnvelope.Update(0.0f, voice.isReleased);
                voice.envelopeVolume = voice.volumeEnvelope.value;
            }
        }
        else
            voice.envelopeVolume = 0x40;
        voice.UpdateVolume();

        voice.subVoices[0].basePan = pan;
        if (voice.subVoices[0].panEnvelope.isEnabled)
            voice.UpdatePan(0.0f);
        else
            voice.SetPan(voice.subVoices[0], pan);

        if (voice.cutoffEnvelope.isEnabled)
            voice.UpdateCutoff(0.0f);
        else
            voice.cutoff = cutoff;
        if (voice.resonanceEnvelope.isEnabled)
            voice.UpdateResonance(0.0f);
        else
            voice.resonance = resonance;
    }

    float Player::UpdateLfo(uint32_t instrumentIndex)
    {
        const auto& filter = m_song->instruments[instrumentIndex]->filter;
        auto& phase = m_instruments[instrumentIndex].lfoPhase;
        double cutoff = filter.cutoff;
        switch (filter.lfoType)
        {
        case Instrument::kLfoSine:
            cutoff -= cos(phase * 0.0174527783f) * filter.lfoDepth;
            break;
        case Instrument::kLfoSquare:
            cutoff += cos(phase * 0.0174527783f) * filter.lfoDepth < 0.0 ? filter.lfoDepth : -filter.lfoDepth;
            break;
        case Instrument::kLfoRampUp:
        case Instrument::kLfoRampDown:
            cutoff -= (2.0 * phase * 0.00277777785f - 1.0) * filter.lfoDepth;
            break;
        case Instrument::kLfoRandom:
            m_random = m_random * 0x343fd + 0x269ec3;
            cutoff -= (((m_random >> 16) & 0x7fff) * 3.05185094e-05f * 2.0 - 1.0) * filter.lfoDepth;
            return float(cutoff);
        default:
            return float(cutoff);
        }

        // the period is in number of notes
        const auto step = 360.0 / filter.lfoPeriod;
        if (filter.lfoType == Instrument::kLfoRampDown)
        {
            phase = float(phase - step);
            if (phase <= 0.0f)
                phase = float(fmod(phase, 360.0) + 360.0);
        }
        else
        {
            phase = float(phase + step);
            if (phase >= 360.0f)
                phase = float(fmod(phase, 360.0));
        }
        return float(cutoff);
    }

    ////////////////////////////////////////////////////////////////////////////
    // Mixer
    ////////////////////////////////////////////////////////////////////////////

    void Player::RenderBlock()
    {
        std::fill(std::begin(m_block), std::end(m_block), Frame{});
        m_blockPosition = 0;
        m_blockLoopPosition = kNotLooping;

        if (!m_areEffectsCreated)
        {
            m_areEffectsCreated = true;
            for (uint32_t i = 0; i < kMaxEffects; i++)
                m_effects[i] = Effect::Create(m_song->effects[i]);
        }

        // the original stops the notes at the beginning of the next block, even if there is a new one playing
        for (auto& channel : m_channels)
        {
            if (channel.isStopping)
            {
                channel.isStopping = false;
                channel.voice->Kill();
            }
        }
        std::fill(std::begin(m_isAudible), std::end(m_isAudible), false);

        const auto numTickFrames = uint32_t(m_numTickFrames);
        for (uint32_t position = 0; position < kNumBlockFrames;)
        {
            const auto numFrames = GetNumFramesToTick(numTickFrames, kNumBlockFrames - position);
            Mix(m_block + position, numFrames);
            position += numFrames;
            if (Advance(numTickFrames, numFrames) && m_blockLoopPosition == kNotLooping)
                m_blockLoopPosition = position;
        }

        for (auto& frame : m_block)
        {
            frame.left *= m_song->volume;
            frame.right *= m_song->volume;
        }
    }

    void Player::Mix(Frame* frames, uint32_t numFrames)
    {
        for (auto& instrument : m_instruments)
            instrument.isMixed = false;
        uint32_t mixedGroups = 0;
        const bool isUsingEffectG = m_isUsingEffectG;
        for (uint32_t i = 0; i < kMaxEffects; i++)
        {
            // a disabled effect is frozen: it resumes with its previous state
            const bool isEnabled = isUsingEffectG ? m_areEffectsEnabled[i] : m_song->effects[i].isEnabled;
            m_activeEffects[i] = isEnabled ? m_effects[i].get() : nullptr;
            std::fill_n(m_effectFrames[i], numFrames, Frame{});
        }

        // voices to instruments, groups and effects
        for (uint32_t i = 0; i < kMaxChannels * 2; i++)
        {
            const bool isBackground = i >= kMaxChannels;
            auto& voice = isBackground ? *m_backgroundVoices[i - kMaxChannels] : *m_channels[i].voice;
            if (!voice.Render(m_voiceFrames, numFrames))
                continue;

            // the effects are skipped on silence (less than one step in 16 bits), but the original only checks the left channel;
            // it also forgets to check it for the notes without filter (unless they are playing in background), so their equalizer is never applied
            if (voice.isFilterEnabled || (isBackground && voice.isActive))
                m_isAudible[i] = std::any_of(m_voiceFrames, m_voiceFrames + numFrames, [](auto& frame) { return fabsf(frame.left) > 1.0f / 32768.0f; });
            if (m_isAudible[i])
                voice.ApplyEffects(m_voiceFrames, numFrames);
            if (voice.isMuted)
                continue;

            for (uint32_t group = 0; group < kMaxGroups && !isBackground; group++)
            {
                if (voice.groups & (1 << group))
                {
                    if ((mixedGroups & (1 << group)) == 0)
                    {
                        mixedGroups |= 1 << group;
                        std::fill_n(m_groupFrames[group], numFrames, Frame{});
                    }
                    MixFrames(m_groupFrames[group], m_voiceFrames, numFrames, voice.volumes[0], voice.volumes[1]);
                }
            }

            for (uint32_t effect = 0; effect < kMaxEffects; effect++)
            {
                if (m_activeEffects[effect] && voice.sends[effect] != 0.0f)
                    MixFrames(m_effectFrames[effect], m_voiceFrames, numFrames, voice.sends[effect], voice.sends[effect]);
            }

            if (voice.isRouted)
            {
                auto& instrument = m_instruments[voice.instrument];
                if (!instrument.isMixed)
                {
                    instrument.isMixed = true;
                    if (instrument.frames == nullptr)
                        instrument.frames = std::make_unique<Frame[]>(kNumBlockFrames);
                    std::fill_n(instrument.frames.get(), numFrames, Frame{});
                }
                MixFrames(instrument.frames.get(), m_voiceFrames, numFrames, voice.volumes[0], voice.volumes[1]);
            }
        }

        MixEffects(frames, numFrames, mixedGroups);

        // instruments and groups to output
        for (auto& instrument : m_instruments)
        {
            if (instrument.isMixed)
                MixFrames(frames, instrument.frames.get(), numFrames, 1.0f, 1.0f);
        }
        for (uint32_t i = 0; i < kMaxGroups; i++)
        {
            const auto& group = m_song->groups[i];
            if ((mixedGroups & (1 << i)) && group.isEnabled && group.bus == 0)
                MixFrames(frames, m_groupFrames[i], numFrames, group.volume, group.volume);
        }
    }

    void Player::MixEffects(Frame* frames, uint32_t numFrames, uint32_t mixedGroups)
    {
        const auto getGains = [](const Song::Effect& effect, float gain, float (&gains)[2])
        {
            gains[0] = float((1.0 - effect.pan) * effect.volume * gain);
            gains[1] = float(double(effect.pan) * effect.volume * gain);
        };

        for (uint32_t i = 0; i < kMaxEffects; i++)
        {
            if (m_activeEffects[i] == nullptr)
                continue;

            auto* effectFrames = m_effectFrames[i];
            for (uint32_t group = 0; group < kMaxGroups; group++)
            {
                if ((mixedGroups & (1 << group)) == 0 || !m_song->groups[group].isEnabled)
                    continue;
                for (auto& send : m_song->groups[group].sends)
                {
                    if (send.isEnabled && send.effect == i)
                        MixFrames(effectFrames, m_groupFrames[group], numFrames, send.gain, send.gain);
                }
            }

            // the original overwrites the input of the next effect, so only the last one routed to it is audible, and only its left channel
            const Frame* previousFrames = nullptr;
            float gains[2];
            for (uint32_t j = 0; j < i; j++)
            {
                const auto& previousEffect = m_song->effects[j];
                if (m_activeEffects[j] == nullptr || previousEffect.isMuted)
                    continue;
                for (auto& send : previousEffect.sends)
                {
                    if (send.isEnabled && send.effect == i)
                    {
                        previousFrames = m_effectFrames[j];
                        getGains(previousEffect, send.gain, gains);
                    }
                }
            }
            for (uint32_t j = 0; j < numFrames && previousFrames; j++)
            {
                effectFrames[j].left = float(double(previousFrames[j].left) * gains[0] + effectFrames[j].left);
                effectFrames[j].right = float(double(previousFrames[j].left) * gains[1] + effectFrames[j].right);
            }

            m_activeEffects[i]->Process(effectFrames, numFrames);

            const auto& effect = m_song->effects[i];
            if (!effect.isMuted && effect.bus == 0)
            {
                getGains(effect, 1.0f, gains);
                MixFrames(frames, effectFrames, numFrames, gains[0], gains[1]);
            }
        }
    }
}
// namespace skale