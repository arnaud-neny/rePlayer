#include "ReplayMVX.h"

#include <Core/String.h>
#include <ReplayDll.h>

#include "MVX/src/mvxInstance.h"
#include "MVX/src/mvxMachine.h"
extern mvxMachine** mvxSystem_Machines;

namespace rePlayer
{
    ReplayPlugin g_replayPlugin = {
        .replayId = eReplay::MVX,
        .name = "Conspiracy's MVX Synth",
        .extensions = "mvm",
        .about = "Conspiracy's MVX Synth\nCopyright (c) 2010-2023 Gargaj"
            "\nCopyright (c) 2026 Reverse engineered by Arnaud Neny & Claude from original library",
        .load = ReplayMVX::Load
    };

    Replay* ReplayMVX::Load(io::Stream* stream, CommandBuffer /*metadata*/)
    {
        // check header
        const char magic[] = { 'M', 'V', 'M', 0 };
        uint8_t header[sizeof(magic)];
        stream->Read(header, sizeof(header));
        if (memcmp(header, magic, sizeof(magic)))
            return nullptr;
        stream->Seek(0, io::Stream::kSeekBegin);

        auto data = stream->Read();
        auto* instance = mvxInstance_Create();
        if (mvxSystem_LoadMusic(instance, pCast<char>(data.Items()), data.NumItems()))
        {
            mvxMixer_Init(instance);
            return new ReplayMVX(instance, stream);
        }
        mvxInstance_Destroy(instance);
        return nullptr;
    }

    ReplayMVX::~ReplayMVX()
    {
        mvxInstance_Destroy(m_instance);
    }

    ReplayMVX::ReplayMVX(mvxInstance* instance, io::Stream* stream)
        : Replay(eExtension::_mvm, eReplay::MVX)
        , m_stream(stream)
        , m_instance(instance)
    {}

    uint32_t ReplayMVX::Render(StereoSample* output, uint32_t numSamples)
    {
        if (m_state == State::HasEnded)
        {
            m_state = State::IsEndingAgain;
            return 0;
        }
        else if (m_state == State::IsEndingAgain)
        {
            // loop with only 8 seconds, to manage echo (if any)
            numSamples = Min(numSamples, uint32_t(Max(0, MVX_SAMPLERATE * 8 - m_extraSamples)));
            if (numSamples == 0)
            {
                m_extraSamples = 0;
                return 0;
            }
            m_extraSamples += numSamples;
        }

        auto remainingSamples = numSamples;
        do
        {
            if (m_numSamples == 0)
            {
                for (int i = 0; i < m_instance->NumMachines; ++i)
                {
                    if (m_instance->priv->machines[i])
                        m_instance->priv->machines[i]->Tick();
                }
                if (m_instance->MasterTick < m_instance->NumMasterTicks)
                {
                    if (m_instance->MasterSeq[m_instance->MasterTick] != 0xFF)
                        m_instance->MasterVolume = m_instance->MasterSeq[m_instance->MasterTick];
                    if (m_instance->TPBSeq[m_instance->MasterTick] != 0xFF)
                        m_instance->TPB = m_instance->TPBSeq[m_instance->MasterTick];
                    if (m_instance->BPMSeq[m_instance->MasterTick] != 0xFF)
                        m_instance->BPM = m_instance->BPMSeq[m_instance->MasterTick];
                    m_instance->SamplesPerTick = (60 * MVX_SAMPLERATE) / (m_instance->TPB * m_instance->BPM);
                }
                m_instance->MasterTick++;
                m_numSamples = m_instance->SamplesPerTick;

                if (m_instance->MasterTick == m_instance->SongLength)
                {
                    m_state = remainingSamples == numSamples ? State::IsEndingAgain : State::HasEnded;
                    break;
                }
            }

            int toRender = m_numSamples < remainingSamples ? m_numSamples : remainingSamples;
            mvxMixer_Render(m_instance, pCast<float>(output), toRender);
            output += toRender;

            m_numSamples -= toRender;
            remainingSamples -= toRender;
        } while (remainingSamples);
        return numSamples - remainingSamples;
    }

    void ReplayMVX::ResetPlayback()
    {
        auto data = m_stream->Read();
        mvxSystem_LoadMusic(m_instance, pCast<char>(data.Items()), data.NumItems());
        m_state = State::IsPlaying;
        m_extraSamples = 0;
        m_numSamples = 0;
        mvxMixer_Init(m_instance);
    }

    void ReplayMVX::ApplySettings(const CommandBuffer /*metadata*/)
    {}

    void ReplayMVX::SetSubsong(uint32_t)
    {}

    uint32_t ReplayMVX::GetDurationMs() const
    {
        m_instance->MasterTick = 0;
        int64_t totalSamples = 0;
        for (int i = 0; i < m_instance->SongLength; ++i)
        {
            if (m_instance->MasterTick < m_instance->NumMasterTicks)
            {
                if (m_instance->TPBSeq[m_instance->MasterTick] != 0xFF)
                    m_instance->TPB = m_instance->TPBSeq[m_instance->MasterTick];
                if (m_instance->BPMSeq[m_instance->MasterTick] != 0xFF)
                    m_instance->BPM = m_instance->BPMSeq[m_instance->MasterTick];
            }
            totalSamples += (60 * MVX_SAMPLERATE) / (m_instance->TPB * m_instance->BPM);
            m_instance->MasterTick++;
        }
        m_instance->MasterTick = 0;
        return uint32_t((totalSamples * 1000ll) / MVX_SAMPLERATE);
    }

    uint32_t ReplayMVX::GetNumSubsongs() const
    {
        return 1;
    }

    std::string ReplayMVX::GetExtraInfo() const
    {
        return {};
    }

    std::string ReplayMVX::GetInfo() const
    {
        std::string info;
        info = "2 channels\nMVM: ";
        char buf[32];
        sprintf(buf, "%u machine%c", m_instance->NumMachines, m_instance->NumMachines > 1 ? 's' : ' ');
        info += buf;
        info += "\nConspiracy's MVX Synth";
        return info;
    }
}
// namespace rePlayer