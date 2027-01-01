#include "DreamPlayer.h"
#include "DreamMath.h"
#include "DreamTables.h"

#include <algorithm>
#include <math.h>
#include <string.h>

namespace dream
{
    //////////////////////////////////////////////////////////////////////////
    // Player
    //////////////////////////////////////////////////////////////////////////

    Player* Player::Create(const uint8_t* data, size_t size)
    {
        auto song = std::make_shared<Song>();
        if (!song->Load(data, size))
            return nullptr;
        return new Player(std::move(song));
    }

    Player* Player::Clone() const
    {
        return new Player(m_song);
    }

    Player::Player(std::shared_ptr<const Song> song)
        : m_song(std::move(song))
    {
        const auto tickScale = (m_song->isTriplet ? 0x6b9d6000u : 0xa16c1000u) >> (m_song->isDoubleSpeed ? 1 : 0);
        m_tickLength = int32_t((tickScale / m_song->tempo) >> 13) + 1;
        Reset();
    }

    void Player::Reset()
    {
        memset(m_offsets, 0, sizeof(m_offsets));
        for (uint32_t i = 0; i < kNumTracks; i++)
        {
            m_tracks[i] = {};
            m_voices[i].Reset(*m_song, m_offsets);
        }
        std::copy_n(m_song->channels, kNumChannels, m_channels);
        m_isStopped = false;

        for (uint32_t i = 0; i < kNumChannels; i++)
            m_mixerChannels[i] = GetTarget(m_channels[i]);
        m_masterGain = GetMasterTarget();
        for (auto& channel : m_master)
            channel = {};
        memset(m_inputs, 0, sizeof(m_inputs));

        m_blockPosition = kNumBlockFrames;
        m_blockEnd = kNotEnding;
        m_numSilentFrames = 0;
        m_numTailFrames = 0;
        m_hasEnded = false;
    }

    uint32_t Player::Render(Frame* frames, uint32_t numFrames)
    {
        if (!m_effects[0].IsInitialized()) // not needed when only the sequencer is used
        {
            for (uint32_t i = 0; i < kNumEffects; i++)
                m_effects[i].Init(*m_song, i);
        }

        uint32_t numRenderedFrames = 0;
        while (numRenderedFrames < numFrames)
        {
            if (m_blockPosition == m_blockEnd)
            {
                if (numRenderedFrames == 0)
                {
                    m_blockEnd = kNotEnding;
                    if (m_hasEnded) // the song is stopped, so restart it
                    {
                        Reset();
                        for (auto& effect : m_effects)
                            effect.Reset();
                    }
                }
                break;
            }
            if (m_blockPosition == kNumBlockFrames)
            {
                RenderBlock();
                m_blockPosition = 0;
                continue;
            }

            const auto numFramesToCopy = std::min(std::min(kNumBlockFrames, m_blockEnd) - m_blockPosition, numFrames - numRenderedFrames);
            std::copy_n(m_block + m_blockPosition, numFramesToCopy, frames + numRenderedFrames);
            m_blockPosition += numFramesToCopy;
            numRenderedFrames += numFramesToCopy;
        }
        return numRenderedFrames;
    }

    void Player::Skip(uint32_t numFrames)
    {
        for (uint32_t i = 0; i < kNumTracks; i++)
        {
            auto& track = m_tracks[i];
            auto numRemainingFrames = int64_t(numFrames);
            while (track.isPlaying && numRemainingFrames > track.countdown)
            {
                numRemainingFrames -= track.countdown + 1;
                Tick(i);
            }
            track.countdown -= int32_t(numRemainingFrames);
        }
    }

    uint64_t Player::GetNumFrames() const
    {
        std::unique_ptr<Player> player(Clone());
        uint64_t numFrames = 0;
        for (uint32_t i = 0; i < kNumTracks; i++)
        {
            if (!m_song->IsTrackUsed(i))
                continue;

            // the patterns can be broken on some tracks only, so each one has its own duration
            auto& track = player->m_tracks[i];
            uint64_t numTicks = 0;
            for (; track.isPlaying && !track.isLooping; numTicks++)
                player->Tick(i);
            numFrames = std::max(numFrames, (numTicks - 1) * uint64_t(m_tickLength));
        }
        return numFrames;
    }

    void Player::EnableBassBoost(bool isEnabled)
    {
        if (m_isBassBoosted != isEnabled)
        {
            m_isBassBoosted = isEnabled;
            m_masterGain = GetMasterTarget();
            for (auto& channel : m_master)
                std::ranges::fill(channel.boost, 0);
        }
    }

    //////////////////////////////////////////////////////////////////////////
    // Sequencer
    //////////////////////////////////////////////////////////////////////////

    void Player::Tick(uint32_t trackIndex)
    {
        auto& track = m_tracks[trackIndex];
        track.countdown = m_tickLength - 1;
        track.tick ^= 1;
        if (track.tick != 0 && !UpdateStep(trackIndex))
        {
            m_voices[trackIndex].ReleaseGates();
            track.isPlaying = false;
            return;
        }
        if (m_song->isAutomated)
            Automate(track);
        if (track.tick != 0)
            track.step++;
    }

    bool Player::UpdateStep(uint32_t trackIndex)
    {
        static constexpr uint32_t kMaxJumps = 3;

        auto& track = m_tracks[trackIndex];
        auto& voice = m_voices[trackIndex];
        if (track.step == m_song->numSteps)
        {
            track.step = 0;
            track.order++;
        }

        for (uint32_t numJumps = 0; numJumps < kMaxJumps; numJumps++)
        {
            track.order = std::min(track.order, kMaxOrders);
            if (m_song->orders[track.order] == Song::kOrderJump)
            {
                const uint32_t order = m_song->transposes[track.order];
                track.isLooping |= order <= track.order;
                track.order = order;
                track.step = 0;
                continue;
            }

            const auto* pattern = m_song->GetPattern(track.order);
            if (pattern == nullptr)
                return false;
            track.pattern = pattern;
            track.currentStep = track.step;
            if (track.step == 0)
                track.transpose = m_song->GetTranspose(track.order);

            const auto cell = m_song->GetCell(pattern, trackIndex, track.step);
            if (cell.note <= Cell::kSlide)
                voice.ClearSlide();
            for (uint32_t i = 0; i < 2; i++)
                ExecuteCommand(trackIndex, cell.commands[i], cell.params[i]);

            if (cell.note < Cell::kNumNotes)
                voice.NoteOn(cell.note, m_song->GetNextNote(pattern, trackIndex, track.step), track.transpose);
            else if (cell.note <= Cell::kLastSlide)
                voice.Slide(uint8_t(cell.note - Cell::kSlide) + track.transpose);
            else if (cell.note == Cell::kPatternBreak)
            {
                track.step = 0;
                track.order++;
                continue;
            }
            else if (cell.note == Cell::kNoteOff)
                voice.NoteOff();
            else if (cell.note == Cell::kNoteKill)
                voice.Kill();
            return true;
        }
        return false;
    }

    void Player::ExecuteCommand(uint32_t trackIndex, uint8_t command, uint8_t param)
    {
        auto& voice = m_voices[trackIndex];
        const auto getChannel = [&]() -> Song::Channel&
        {
            const auto channel = m_song->instruments[kMixerChannel][voice.GetNextInstrument()] - 1u;
            return m_channels[channel < kNumChannels ? channel : 0];
        };
        const auto getOffset = [&]() { return int32_t(MulHighUnsigned(param, 0xcccccccc)); };

        switch (command)
        {
        case kCommandTranspose:
            voice.SetTranspose(param / 10, param % 10);
            break;
        case kCommandInstrument:
            voice.SetInstrument(param);
            break;
        case kCommandSlide:
            if (param != 0)
                voice.SetSlide(((99u - std::min(param, uint8_t(99))) >> 2) + 55);
            break;
        case kCommandVibrato:
            voice.SetVibrato(param / 10 * 8, param % 10 * 8);
            break;
        case kCommandVolume:
            getChannel().volume = std::min(param * 256 / 452, 56);
            break;
        case kCommandVolumeUp:
            if (auto& channel = getChannel(); channel.volume + (param >> 2) <= 56)
                channel.volume += param >> 2;
            break;
        case kCommandVolumeDown:
            if (auto& channel = getChannel(); channel.volume >= (param >> 2))
                channel.volume -= param >> 2;
            break;
        case kCommandPan:
            getChannel().pan = std::min(param * 256 / 633, 40) - 20;
            break;
        case kCommandFilterCutoff:
            voice.SetFilterCutoff(getOffset());
            break;
        case kCommandFilterGain:
            voice.SetFilterGain(getOffset());
            break;
        case kCommandAmpGain:
            voice.SetAmpGain(getOffset());
            break;
        case kCommandSend1:
        case kCommandSend2:
            getChannel().sends[command - kCommandSend1] = std::min(param * 256 / 633, 40);
            break;
        case kCommandSampleOffset:
            voice.SetSampleOffset(param);
            break;
        case kCommandRetrigger:
            if (param == 1)
                voice.ResetLfo();
            else if (param == 2)
                voice.RestartFilterEnvelope();
            else if (param == 3)
                voice.RestartUserEnvelope();
            break;
        }
    }

    void Player::Automate(const Track& track)
    {
        const auto position = track.order * 256 + track.step * 2 + track.tick;
        for (auto& automation : m_song->automations)
        {
            if (automation.param != kNumParams)
                m_offsets[automation.param][automation.instrument] = automation.isEnabled ? automation.track[std::min(position - (position != 0), Automation::kTrackSize - 1)] : 0;
        }
    }

    bool Player::IsEnding() const
    {
        for (uint32_t i = 0; i < kNumTracks; i++)
        {
            if (m_song->IsTrackUsed(i) && m_tracks[i].isPlaying && !m_tracks[i].isLooping)
                return false;
        }
        return true;
    }

    //////////////////////////////////////////////////////////////////////////
    // Mixer
    //////////////////////////////////////////////////////////////////////////

    void Player::RenderBlock()
    {
        // the voices are released when the last track ends
        if (!m_isStopped && std::ranges::none_of(m_tracks, [](auto& track) { return track.isPlaying; }))
        {
            m_isStopped = true;
            memset(m_offsets, 0, sizeof(m_offsets));
            for (auto& voice : m_voices)
                voice.Stop();
        }

        const bool wasEnding = m_hasEnded;
        for (uint32_t trackIndex = 0; trackIndex < kNumTracks; trackIndex++)
        {
            auto& track = m_tracks[trackIndex];
            auto& voice = m_voices[trackIndex];
            for (uint32_t i = 0; i < kNumQuads; i++)
            {
                for (uint32_t j = 0; j < Voice::kQuad; j++)
                {
                    if (track.isPlaying && --track.countdown < 0)
                    {
                        const bool isLooping = track.isLooping;
                        Tick(trackIndex);
                        if (!wasEnding && m_song->IsTrackUsed(trackIndex) && (!track.isPlaying || track.isLooping != isLooping) && IsEnding())
                            m_blockEnd = i * Voice::kQuad + j;
                    }
                    voice.Update(track.transpose);
                }

                int32_t output[Voice::kQuad];
                if (voice.Render(output) && voice.GetChannel() < kNumChannels)
                {
                    auto* input = m_inputs[i][voice.GetChannel()];
                    for (uint32_t j = 0; j < Voice::kQuad; j++)
                        input[j] = Add(input[j], output[j]);
                }
            }
        }

        for (uint32_t i = 0; i < kNumQuads; i++)
        {
            if (i == kNumQuads - 1)
            {
                static constexpr int32_t kGainSpeed = 0x6000000;
                static constexpr int32_t kPanSpeed = 0x4000000;
                const auto smooth = [](int32_t& value, int32_t target, int32_t speed)
                {
                    if (value != target)
                    {
                        const auto step = MulHigh(target - value, speed);
                        value += step == 0 ? 1 : step;
                    }
                };
                for (uint32_t j = 0; j < kNumChannels; j++)
                {
                    const auto target = GetTarget(m_channels[j]);
                    auto& channel = m_mixerChannels[j];
                    smooth(channel.gain, target.gain, kGainSpeed);
                    smooth(channel.pan, target.pan, kPanSpeed);
                    smooth(channel.sends[0], target.sends[0], kPanSpeed);
                    smooth(channel.sends[1], target.sends[1], kPanSpeed);
                }
                smooth(m_masterGain, GetMasterTarget(), kGainSpeed);
            }
            Mix(m_inputs[i], m_block + i * Voice::kQuad);
        }

        if (m_blockEnd != kNotEnding)
        {
            if (std::ranges::any_of(m_tracks, [](auto& track) { return track.isPlaying && track.isLooping; }))
            {
                for (auto& track : m_tracks)
                    track.isLooping = false;
            }
            else
            {
                m_hasEnded = true;
                m_blockEnd = kNotEnding;
            }
        }
        else if (wasEnding)
        {
            // play the release of the voices and the echoes
            static constexpr uint32_t kMaxSilentFrames = kSampleRate;
            static constexpr uint32_t kMaxTailFrames = kSampleRate * 20;
            static constexpr float kSilence = 8.0f / 32768.0f;
            const bool isSilent = std::ranges::all_of(m_block, [](auto& frame) { return std::abs(frame.left) < kSilence && std::abs(frame.right) < kSilence; });
            m_numSilentFrames = isSilent ? m_numSilentFrames + kNumBlockFrames : 0;
            m_numTailFrames += kNumBlockFrames;
            if (m_numSilentFrames >= kMaxSilentFrames || m_numTailFrames >= kMaxTailFrames)
                m_blockEnd = 0;
        }
    }

    void Player::Mix(int32_t (*inputs)[Voice::kQuad], Frame* frames)
    {
        Effect::Output main[Voice::kQuad];
        Effect::Output sends[2][Voice::kQuad];
        for (uint32_t i = 0; i < kNumChannels; i++)
        {
            // the original checks the silence with the sum of the samples: when they cancel each other out, they are kept for the next block
            auto* input = inputs[i];
            if (i != 0 && !m_isLateBlockFixed && Add(Add(input[0], input[1]), Add(input[2], input[3])) == 0)
                continue;
            auto& channel = m_mixerChannels[i];
            for (uint32_t j = 0; j < Voice::kQuad; j++)
            {
                const auto value = MulHigh(input[j], channel.gain);
                const auto right = Shl(MulHigh(value, channel.pan), 1);
                const auto left = Sub(value, right);
                main[j].left = Add(main[j].left, left);
                main[j].right = Add(main[j].right, right);
                for (uint32_t k = 0; k < 2; k++)
                {
                    sends[k][j].left = Add(sends[k][j].left, Shl(MulHigh(left, channel.sends[k]), 1));
                    sends[k][j].right = Add(sends[k][j].right, Shl(MulHigh(right, channel.sends[k]), 1));
                }
                input[j] = 0;
            }
        }

        const auto chainGain = Tables::Get().sends[m_song->effect1Send];
        for (uint32_t i = 0; i < Voice::kQuad; i++)
        {
            const auto wet1 = m_effects[0].Process(sends[0][i].left, sends[0][i].right);
            auto& send2 = sends[1][i];
            if (m_song->isEffect1Chained)
            {
                send2.left = Add(send2.left, MulShift31(wet1.left, chainGain));
                send2.right = Add(send2.right, MulShift31(wet1.right, chainGain));
            }
            const auto wet2 = m_effects[1].Process(send2.left, send2.right);
            const auto wet3 = m_effects[2].Process(Add(send2.left, wet2.left), Add(send2.right, wet2.right));

            static constexpr float kScale = 1.0f / 32768.0f;
            const auto left = ProcessMaster(m_master[0], Add(main[i].left, wet1.left, wet2.left, wet3.left));
            const auto right = ProcessMaster(m_master[1], Add(main[i].right, wet1.right, wet2.right, wet3.right));
            frames[i].left = float(std::clamp(MulShift31(left, m_masterGain), -32768, 32767)) * kScale;
            frames[i].right = float(std::clamp(MulShift31(right, m_masterGain), -32768, 32767)) * kScale;
        }
    }

    int32_t Player::ProcessMaster(MasterChannel& channel, int32_t value) const
    {
        if (m_isBassBoosted)
        {
            auto* state = channel.boost;
            value = Add(MulHigh(state[2], 0x54000000), Shl(value, 8));
            state[2] = state[1];
            state[1] = state[0];
            state[0] = value;
            value = Sub(value, state[3] >> 1);
            state[3] = value;
            value = Sub(value, state[4] >> 1);
            state[4] = value;
            value >>= 8;
        }
        if (m_isTrebleLimited)
        {
            const auto input = value;
            value = Add(channel.input >> 1, input);
            channel.input = Sub(0, input);

            auto low = value >> 2;
            int32_t firstLow = 0;
            for (uint32_t i = 0; i < 4; i++)
            {
                const auto previous = channel.lowPass[i];
                channel.lowPass[i] = low;
                low = Add(previous >> 1, low);
                if (i == 0)
                    firstLow = low;
            }

            const auto high = Sub(value, firstLow);
            const auto level = high < 0 ? 0u - uint32_t(high) : uint32_t(high);
            const auto peak = Tables::Get().limiter[(level >> 8) % Tables::kLimiterSize] >> 1;
            if (uint32_t(channel.peak) <= peak)
                channel.peak = int32_t(peak);
            value = Add(low, MulShift31(high, Sub(Sub(0x7fffffff, channel.reduction), channel.reduction)));
            Smooth(channel.reduction, channel.peak, 0x2000000);
            Smooth(channel.peak, 1, 0x200000);
        }
        return value;
    }

    Player::Channel Player::GetTarget(const Song::Channel& channel) const
    {
        auto& tables = Tables::Get();
        Channel target;
        target.gain = channel.mute != 0 ? channel.mute : tables.channelVolumes[channel.volume];
        target.pan = tables.pans[channel.pan + 20];
        target.sends[0] = tables.sends[channel.sends[0]];
        target.sends[1] = tables.sends[channel.sends[1]];
        return target;
    }

    int32_t Player::GetMasterTarget() const
    {
        return Tables::Get().masterVolumes[m_isBassBoosted ? 1 : 0][m_song->masterVolume];
    }
}
// namespace dream
