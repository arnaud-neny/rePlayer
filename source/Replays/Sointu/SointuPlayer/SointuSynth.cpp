#include "SointuSynth.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <algorithm>
#include <bit>
#include <math.h>
#include <stdio.h>
#include <xmmintrin.h>

namespace sointu
{
    // the samples of the General Midi sound bank of Windows, read as a block of 16 bits values like sointu does
    struct Synth::Samples
    {
        std::vector<int16_t> values;

        Samples()
        {
            char path[MAX_PATH] = {};
            const auto length = GetWindowsDirectoryA(path, MAX_PATH);
            if (length == 0 || length >= MAX_PATH)
                return;
            for (const char* directory : { "\\System32", "\\SysWOW64" })
            {
                FILE* file = nullptr;
                if (fopen_s(&file, (std::string(path) + directory + "\\drivers\\gm.dls").c_str(), "rb") == 0)
                {
                    fseek(file, 0, SEEK_END);
                    const auto size = ftell(file);
                    fseek(file, 0, SEEK_SET);
                    values.resize(size > 0 ? size / sizeof(int16_t) : 0);
                    values.resize(fread(values.data(), sizeof(int16_t), values.size(), file));
                    fclose(file);
                    break;
                }
            }
        }

        int16_t Get(int64_t index) const { return index >= 0 && index < int64_t(values.size()) ? values[size_t(index)] : 0; }
    };

    const Synth::Samples& Synth::GetSamples()
    {
        static const Samples samples;
        return samples;
    }

    // Compiler

    const Synth::UnitType* Synth::FindUnitType(const std::string& name)
    {
        // the order of the parameters is the order of the ports
        static const UnitType types[] = {
            { "add", Opcode::kAdd, {} },
            { "addp", Opcode::kAddPop, {} },
            { "aux", Opcode::kAux, { "gain" } },
            { "belleq", Opcode::kBellEq, { "frequency", "bandwidth", "gain" } },
            { "clip", Opcode::kClip, {} },
            { "compressor", Opcode::kCompressor, { "attack", "release", "invgain", "threshold", "ratio" } },
            { "crush", Opcode::kCrush, { "resolution" } },
            { "dbgain", Opcode::kDbGain, { "decibels" } },
            { "delay", Opcode::kDelay, { "pregain", "dry", "feedback", "damp" } },
            { "distort", Opcode::kDistort, { "drive" } },
            { "envelope", Opcode::kEnvelope, { "attack", "decay", "sustain", "release", "gain" } },
            { "filter", Opcode::kFilter, { "frequency", "resonance" } },
            { "gain", Opcode::kGain, { "gain" } },
            { "hold", Opcode::kHold, { "holdfreq" } },
            { "in", Opcode::kIn, {} },
            { "invgain", Opcode::kInvGain, { "invgain" } },
            { "loadnote", Opcode::kLoadNote, {} },
            { "loadval", Opcode::kLoadValue, { "value" } },
            { "mul", Opcode::kMul, {} },
            { "mulp", Opcode::kMulPop, {} },
            { "noise", Opcode::kNoise, { "shape", "gain" } },
            { "oscillator", Opcode::kOscillator, { "transpose", "detune", "phase", "color", "shape", "gain" } },
            { "out", Opcode::kOut, { "gain" } },
            { "outaux", Opcode::kOutAux, { "outgain", "auxgain" } },
            { "pan", Opcode::kPan, { "panning" } },
            { "pop", Opcode::kPop, {} },
            { "push", Opcode::kPush, {} },
            { "receive", Opcode::kReceive, {} },
            { "send", Opcode::kSend, { "amount" } },
            { "speed", Opcode::kSpeed, {} },
            { "sync", Opcode::kSync, {} },
            { "xch", Opcode::kExchange, {} }
        };
        for (auto& type : types)
        {
            if (name == type.name)
                return &type;
        }
        return nullptr;
    }

    Synth::StackUse Synth::GetStackUse(const Op& op)
    {
        const uint32_t numChannels = op.numChannels;
        const auto change = int32_t(numChannels);
        switch (op.opcode)
        {
        case Opcode::kAdd:
        case Opcode::kMul:
        case Opcode::kExchange:
            return { numChannels * 2, 0 };
        case Opcode::kAddPop:
        case Opcode::kMulPop:
            return { numChannels * 2, -change };
        case Opcode::kPush:
        case Opcode::kCompressor:
            return { numChannels, change };
        case Opcode::kPop:
        case Opcode::kOut:
        case Opcode::kOutAux:
        case Opcode::kAux:
            return { numChannels, -change };
        case Opcode::kSend:
            return { numChannels, op.isPopping ? -change : 0 };
        case Opcode::kPan:
            return { numChannels, 2 - change };
        case Opcode::kSpeed:
            return { 1, -1 };
        case Opcode::kEnvelope:
        case Opcode::kIn:
        case Opcode::kLoadNote:
        case Opcode::kLoadValue:
        case Opcode::kNoise:
        case Opcode::kOscillator:
        case Opcode::kReceive:
            return { 0, change };
        case Opcode::kSync:
            return { 0, 0 };
        case Opcode::kBellEq:
        case Opcode::kClip:
        case Opcode::kCrush:
        case Opcode::kDbGain:
        case Opcode::kDelay:
        case Opcode::kDistort:
        case Opcode::kFilter:
        case Opcode::kGain:
        case Opcode::kHold:
        case Opcode::kInvGain:
            break;
        }
        return { numChannels, 0 };
    }

    std::unique_ptr<Synth> Synth::Create(const Song& song, bool isTimingOnly)
    {
        if (song.GetNumVoices() > kMaxVoices)
            return nullptr;

        std::unique_ptr<Synth> synth(new Synth());
        const auto numInstruments = uint32_t(song.instruments.size());
        const auto timingInstruments = GetTimingInstruments(song);

        // compile the instruments
        std::vector<std::map<int32_t, uint32_t>> ids(numInstruments);
        synth->m_ops.resize(numInstruments);
        for (uint32_t i = 0; i < numInstruments; i++)
        {
            if ((!isTimingOnly || timingInstruments[i]) && !synth->CompileInstrument(song, i, ids[i]))
                return nullptr;
        }

        // instantiate them for each voice
        size_t numNodes = 0;
        for (uint32_t i = 0; i < numInstruments; i++)
            numNodes += synth->m_ops[i].size() * song.instruments[i].numVoices;
        synth->m_nodes.reserve(numNodes); // never reallocated because of the targets
        std::vector<uint32_t> voiceToInstrument;
        for (uint32_t i = 0; i < numInstruments; i++)
        {
            for (uint32_t j = 0; j < song.instruments[i].numVoices; j++)
            {
                const auto voice = uint32_t(voiceToInstrument.size());
                synth->m_voices[voice].firstNode = uint32_t(synth->m_nodes.size());
                synth->m_voices[voice].numNodes = uint32_t(synth->m_ops[i].size());
                for (auto& op : synth->m_ops[i])
                {
                    auto& node = synth->m_nodes.emplace_back(Node{ .op = &op, .voice = voice });
                    for (uint32_t k = 0; k < kNumPorts; k++)
                    {
                        if (k < op.numParams)
                            node.params[k] = op.values[k] / 128.0f;
                        else
                            node.portMasks[k] = ~0u;
                    }
                    if (op.opcode == Opcode::kNoise)
                        synth->m_voices[voice].numRandoms += op.numChannels;
                    synth->m_isSpeedModulated |= op.opcode == Opcode::kSpeed;
                    if (op.opcode == Opcode::kOscillator && op.oscillator == Oscillator::kSample)
                        synth->m_samples = &GetSamples();
                }
                voiceToInstrument.push_back(i);
            }
        }

        // link the sends, the ones without a valid target are ignored
        for (auto& node : synth->m_nodes)
        {
            if (node.op->opcode != Opcode::kSend || node.op->targetId == 0)
                continue;
            const auto voiceIndex = node.op->targetVoice < 0 ? node.voice : uint32_t(node.op->targetVoice);
            if (voiceIndex >= voiceToInstrument.size())
                continue;
            const auto& voice = synth->m_voices[voiceIndex];
            const auto& instrumentIds = ids[voiceToInstrument[voiceIndex]];
            const auto it = instrumentIds.find(node.op->targetId);
            if (it != instrumentIds.end() && it->second < voice.numNodes)
            {
                node.target = synth->m_nodes.data() + voice.firstNode + it->second;
                node.target->modulatedPorts |= uint8_t(((1 << node.op->numChannels) - 1) << node.op->port);
            }
        }

        if (!synth->CreateStack() || !synth->CreateDelayLines())
            return nullptr;
        for (auto& voice : synth->m_voices)
            voice.canSleep = synth->CanSleep(voice);
        return synth;
    }

    // look for the instruments with a speed unit, and for all the ones they depend on
    std::vector<bool> Synth::GetTimingInstruments(const Song& song)
    {
        const auto numInstruments = song.instruments.size();
        const auto hasUnit = [&](size_t index, auto&& predicate)
        {
            auto& units = song.instruments[index].units;
            return std::any_of(units.begin(), units.end(), [&](auto& unit) { return unit.IsActive() && predicate(unit); });
        };

        std::vector<bool> isNeeded(numInstruments);
        bool isUsingEverything = false;
        for (bool isDirty = true; isDirty;)
        {
            isDirty = false;
            bool isUsingNoise = false; // the generator is shared
            for (size_t i = 0; i < numInstruments; i++)
            {
                if (isNeeded[i])
                {
                    isUsingNoise |= hasUnit(i, [](auto& unit) { return unit.type == "noise"; });
                    isUsingEverything |= hasUnit(i, [](auto& unit) { return unit.type == "in"; });
                }
            }
            for (size_t i = 0; i < numInstruments; i++)
            {
                if (isNeeded[i])
                    continue;
                isNeeded[i] = hasUnit(i, [&](auto& unit)
                {
                    if (unit.type == "speed" || (isUsingNoise && unit.type == "noise"))
                        return true;
                    const auto target = unit.type == "send" ? unit.GetParam("target") : 0;
                    for (size_t j = 0; target && j < numInstruments; j++)
                    {
                        if (isNeeded[j] && hasUnit(j, [&](auto& other) { return other.id == target; }))
                            return true;
                    }
                    return false;
                });
                isDirty |= isNeeded[i];
            }
        }

        // the stack can also be used to exchange values between the instruments
        if (std::find(isNeeded.begin(), isNeeded.end(), true) != isNeeded.end())
        {
            Synth synth;
            synth.m_ops.resize(numInstruments);
            for (uint32_t i = 0; i < numInstruments && !isUsingEverything; i++)
            {
                std::map<int32_t, uint32_t> ids;
                if (!synth.CompileInstrument(song, i, ids))
                    break; // reported by the caller
                int32_t depth = 0;
                for (auto& op : synth.m_ops[i])
                {
                    const auto stackUse = GetStackUse(op);
                    isUsingEverything |= depth < int32_t(stackUse.numInputs);
                    depth += stackUse.change;
                }
                isUsingEverything |= depth != 0;
            }
        }
        if (isUsingEverything)
            isNeeded.assign(numInstruments, true);
        return isNeeded;
    }

    bool Synth::CompileInstrument(const Song& song, uint32_t instrumentIndex, std::map<int32_t, uint32_t>& ids)
    {
        auto& ops = m_ops[instrumentIndex];
        for (auto& unit : song.instruments[instrumentIndex].units)
        {
            if (!unit.IsActive())
                continue;
            if (unit.id)
                ids.emplace(unit.id, uint32_t(ops.size()));
            if (!CompileUnit(song, instrumentIndex, unit) || ops.size() > kMaxUnits)
                return false;
        }
        return true;
    }

    bool Synth::CompileUnit(const Song& song, uint32_t instrumentIndex, const Unit& unit)
    {
        const auto* type = FindUnitType(unit.type);
        if (type == nullptr)
            return false;

        Op op = { .opcode = type->opcode };
        op.numChannels = unit.GetParam("stereo") == 1 ? 2 : 1;
        for (; op.numParams < kMaxParams && type->params[op.numParams]; op.numParams++)
            op.values[op.numParams] = uint8_t(unit.GetParam(type->params[op.numParams]));

        switch (op.opcode)
        {
        case Opcode::kOscillator:
            op.oscillator = Oscillator(std::clamp(unit.GetParam("type"), 0, int32_t(Oscillator::kSample)));
            op.isLfo = unit.GetParam("lfo") == 1;
            op.unison = uint8_t(unit.GetParam("unison") & 3);
            op.sampleStart = uint32_t(unit.GetParam("samplestart"));
            op.loopStart = uint16_t(unit.GetParam("loopstart"));
            op.loopLength = std::max(uint16_t(unit.GetParam("looplength")), uint16_t(1));
            break;
        case Opcode::kFilter:
            op.lowpass = unit.GetParam("lowpass") == 1 ? 1 : 0;
            op.bandpass = int8_t(std::clamp(unit.GetParam("bandpass"), -1, 1));
            op.highpass = int8_t(std::clamp(unit.GetParam("highpass"), -1, 1));
            break;
        case Opcode::kAux:
        case Opcode::kIn:
            op.channel = uint8_t(unit.GetParam("channel") & (kNumOutputs - 1));
            break;
        case Opcode::kSend:
            CompileSend(song, instrumentIndex, unit, op);
            return true;
        case Opcode::kDelay:
        {
            const auto numLines = unit.varArgs.size() / op.numChannels;
            if (numLines == 0)
                return true; // nothing to do
            if (numLines > kMaxDelayLines)
                return false;
            const auto noteTracking = unit.GetParam("notetracking");
            op.isNoteTracking = noteTracking & 1;
            for (size_t i = 0; i < numLines * op.numChannels; i++)
            {
                int64_t time = unit.varArgs[i];
                if (noteTracking == 2) // relative to the tempo
                    time = std::min(int64_t(kSampleRate) * 60 * time / 48 / song.bpm, int64_t(65535));
                op.delayTimes.push_back(uint16_t(time));
            }
            break;
        }
        }
        m_ops[instrumentIndex].push_back(std::move(op));
        return true;
    }

    void Synth::CompileSend(const Song& song, uint32_t instrumentIndex, const Unit& unit, const Op& op)
    {
        auto& ops = m_ops[instrumentIndex];
        const auto targetId = unit.GetParam("target");
        const auto targetVoice = uint32_t(std::max(unit.GetParam("voice"), 0)); // 0 is the default one
        const bool isPopping = unit.GetParam("sendpop") == 1;

        // look for the instrument
        uint32_t targetInstrument = 0;
        uint32_t firstVoice = 0;
        for (; targetInstrument < song.instruments.size(); targetInstrument++)
        {
            auto& instrument = song.instruments[targetInstrument];
            if (targetId && std::any_of(instrument.units.begin(), instrument.units.end(), [&](auto& target) { return target.id == targetId && !target.isDisabled; }))
                break;
            firstVoice += instrument.numVoices;
        }

        auto& send = ops.emplace_back(op);
        send.isPopping = isPopping;
        send.port = uint8_t(unit.GetParam("port") & (kNumPorts - 1));
        if (targetInstrument == song.instruments.size()) // no target, but the stack must be updated
            return;
        send.targetId = targetId;
        if (targetVoice)
            send.targetVoice = int32_t(std::min(firstVoice + targetVoice - 1, kMaxVoices));
        else if (targetInstrument != instrumentIndex)
        {
            // one send for each voice, only the last one pops the value
            const auto lastVoice = firstVoice + song.instruments[targetInstrument].numVoices - 1;
            send.isPopping = false;
            send.targetVoice = int32_t(firstVoice);
            for (auto voice = firstVoice; voice < lastVoice; voice++)
            {
                auto nextSend = ops.back();
                nextSend.targetVoice++;
                ops.push_back(std::move(nextSend));
            }
            ops.back().isPopping = isPopping;
        }
    }

    // the stack must be balanced, but it's shared by all the instruments
    bool Synth::CreateStack()
    {
        uint32_t depth = kNumStackGuards;
        uint32_t maxDepth = depth;
        for (auto& node : m_nodes)
        {
            const auto stackUse = GetStackUse(*node.op);
            if (depth < stackUse.numInputs)
                return false;
            depth += stackUse.change;
            maxDepth = std::max(maxDepth, depth);
        }
        m_stack.resize(maxDepth);
        return depth == kNumStackGuards;
    }

    // A voice restarts from scratch when it's triggered, so there is no need to process it when nothing is heard.
    // This is the case if everything going out is multiplied by a silent envelope
    bool Synth::CanSleep(const Voice& voice) const
    {
        std::vector<bool> stack; // true if the value is null when the envelopes are
        for (uint32_t i = 0; i < voice.numNodes; i++)
        {
            const auto& node = m_nodes[voice.firstNode + i];
            const auto& op = *node.op;
            const auto stackUse = GetStackUse(op);
            const uint32_t numChannels = op.numChannels;
            if (stack.size() < stackUse.numInputs)
                return false;
            auto top = stack.end();
            const bool isNull = std::find(top - std::min(stackUse.numInputs, numChannels), top, false) == top;

            switch (op.opcode)
            {
            case Opcode::kAdd:
                for (uint32_t j = 1; j <= numChannels; j++)
                    top[-int32_t(j)] = top[-int32_t(j)] && top[-int32_t(j + numChannels)];
                break;
            case Opcode::kAddPop:
                for (uint32_t j = 1; j <= numChannels; j++)
                    top[-int32_t(j + numChannels)] = top[-int32_t(j)] && top[-int32_t(j + numChannels)];
                stack.resize(stack.size() - numChannels);
                break;
            case Opcode::kMul:
                for (uint32_t j = 1; j <= numChannels; j++)
                    top[-int32_t(j)] = top[-int32_t(j)] || top[-int32_t(j + numChannels)];
                break;
            case Opcode::kMulPop:
                for (uint32_t j = 1; j <= numChannels; j++)
                    top[-int32_t(j + numChannels)] = top[-int32_t(j)] || top[-int32_t(j + numChannels)];
                stack.resize(stack.size() - numChannels);
                break;
            case Opcode::kExchange:
                for (uint32_t j = 1; j <= numChannels; j++)
                    std::vector<bool>::swap(top[-int32_t(j)], top[-int32_t(j + numChannels)]);
                break;
            case Opcode::kPush:
            case Opcode::kPan:
                for (auto change = stackUse.change; change; change--)
                    stack.push_back(stack[stack.size() - numChannels]);
                break;
            case Opcode::kEnvelope:
                stack.resize(stack.size() + numChannels, true);
                break;
            case Opcode::kOscillator:
            case Opcode::kNoise:
            case Opcode::kLoadNote:
            case Opcode::kLoadValue:
            case Opcode::kReceive:
            case Opcode::kCompressor:
                stack.resize(stack.size() + numChannels, false);
                break;
            case Opcode::kPop:
                stack.resize(stack.size() - numChannels);
                break;
            case Opcode::kOut:
            case Opcode::kOutAux:
            case Opcode::kAux:
                if (!isNull)
                    return false;
                stack.resize(stack.size() - numChannels);
                break;
            case Opcode::kSend:
                if (!isNull && node.target && node.target->voice != node.voice)
                    return false;
                if (op.isPopping)
                    stack.resize(stack.size() - numChannels);
                break;
            case Opcode::kIn: // clear the output
            case Opcode::kSpeed:
            case Opcode::kDelay: // not cleared when the voice is triggered
                return false;
            case Opcode::kInvGain: // can be a division by 0
                std::fill(top - numChannels, top, false);
                break;
            case Opcode::kBellEq:
            case Opcode::kClip:
            case Opcode::kCrush:
            case Opcode::kDbGain:
            case Opcode::kDistort:
            case Opcode::kFilter:
            case Opcode::kGain:
            case Opcode::kHold:
            case Opcode::kSync:
                break;
            }
        }
        return stack.empty();
    }

    bool Synth::CreateDelayLines()
    {
        size_t bufferSize = 0;
        for (auto& node : m_nodes)
        {
            node.delayLine = uint32_t(m_delayLines.size());
            for (auto time : node.op->delayTimes)
            {
                // without delay, the oldest value is read
                const bool isFixed = !(node.modulatedPorts & (1 << kDelayTimePort)) && !node.op->isNoteTracking && time;
                const auto numFrames = isFixed ? std::bit_ceil(time + 1u) : kMaxDelayFrames;
                bufferSize += numFrames;
                if (bufferSize > kMaxDelayBuffer)
                    return false;
                m_delayLines.push_back({ .mask = numFrames - 1, .time = float(time) });
            }
        }
        m_delayBuffer.resize(bufferSize);
        auto* buffer = m_delayBuffer.data();
        for (auto& line : m_delayLines)
        {
            line.buffer = buffer;
            buffer += line.mask + 1;
        }
        return true;
    }

    // Playback

    void Synth::Reset()
    {
        for (uint32_t i = 0; i < kMaxVoices; i++)
        {
            Trigger(i, 0);
            Release(i);
        }
        for (auto& line : m_delayLines)
            line.dampState = line.dcIn = line.dcFilterState = 0.0f;
        std::fill(m_delayBuffer.begin(), m_delayBuffer.end(), 0.0f);
        std::fill(std::begin(m_outputs), std::end(m_outputs), 0.0f);
        m_random = 1;
        m_time = 0;
    }

    void Synth::Trigger(uint32_t voiceIndex, uint8_t note)
    {
        if (voiceIndex >= kMaxVoices)
            return;
        auto& voice = m_voices[voiceIndex];
        voice.note = note;
        voice.isSustained = true;
        voice.isSleeping = false;
        for (uint32_t i = 0; i < voice.numNodes; i++)
        {
            auto& node = m_nodes[voice.firstNode + i];
            std::fill(std::begin(node.state), std::end(node.state), 0.0f);
            std::fill(std::begin(node.ports), std::end(node.ports), 0.0f);
        }
    }

    void Synth::Release(uint32_t voiceIndex)
    {
        if (voiceIndex < kMaxVoices)
            m_voices[voiceIndex].isSustained = false;
    }

    bool Synth::IsMissingSamples() const
    {
        return m_samples && m_samples->values.empty();
    }

    int32_t Synth::Render(Frame& frame)
    {
        int32_t elapsedTime = 1;
        std::fill_n(m_stack.begin(), kNumStackGuards, 0.0f);
        auto* stack = m_stack.data() + kNumStackGuards - 1;

        const bool isCheckingSilence = m_time % kSleepPeriod == 0;
        for (auto& voice : m_voices)
        {
            if (voice.isSleeping)
            {
                // the generator is shared with the other voices
                for (uint32_t i = 0; i < voice.numRandoms; i++)
                    Random();
                continue;
            }
            stack = RenderVoice(voice, stack, elapsedTime);
            if (isCheckingSilence && voice.canSleep)
                voice.isSleeping = IsSilent(voice);
        }

        frame.left = m_outputs[0];
        frame.right = m_outputs[1];
        m_outputs[0] = m_outputs[1] = 0.0f;
        m_time++;
        return elapsedTime;
    }

    void Synth::Skip(uint32_t numFrames)
    {
        for (auto& node : m_nodes)
        {
            if (node.op->opcode == Opcode::kOscillator)
            {
                auto stereoDetune = node.params[1] * 2.0f - 1.0f;
                for (uint32_t channel = 0; channel < node.op->numChannels; channel++, stereoDetune = -stereoDetune)
                {
                    auto detune = stereoDetune;
                    for (uint32_t index = channel; index <= channel + node.op->unison * 2u; index += 2, detune = -detune * 0.5f)
                    {
                        const auto phase = node.state[index] + GetOscillatorFrequency(node, index, node.params[0], detune) * numFrames;
                        node.state[index] = float(node.op->oscillator == Oscillator::kSample ? phase : phase - floor(phase));
                    }
                }
                continue;
            }
            if (node.op->opcode != Opcode::kEnvelope)
                continue;

            auto& state = node.state[0];
            auto& level = node.state[1];
            auto numRemainingFrames = float(numFrames);
            if (!m_voices[node.voice].isSustained)
                state = kEnvelopeRelease;
            if (state == kEnvelopeAttack)
            {
                const auto step = MapNonLinear(node.caches[0], node.params[0]);
                const auto numAttackFrames = ceilf((1.0f - level) / step);
                if (numAttackFrames > numRemainingFrames)
                {
                    level += step * numRemainingFrames;
                    continue;
                }
                numRemainingFrames -= numAttackFrames;
                level = 1.0f;
                state = kEnvelopeDecay;
            }
            if (state == kEnvelopeDecay)
                level = std::max(level - MapNonLinear(node.caches[1], node.params[1]) * numRemainingFrames, node.params[kSustainPort]);
            else
                level = std::max(level - MapNonLinear(node.caches[2], node.params[3]) * numRemainingFrames, 0.0f);
        }
        m_time += numFrames;
    }

    bool Synth::IsSilent(const Voice& voice) const
    {
        for (uint32_t i = 0; i < voice.numNodes; i++)
        {
            auto& node = m_nodes[voice.firstNode + i];
            switch (node.op->opcode)
            {
            case Opcode::kEnvelope:
                if (node.state[1] != 0.0f)
                    return false;
                // it can also be silent without being released
                if (voice.isSustained && (node.state[0] != kEnvelopeDecay || node.params[kSustainPort] != 0.0f || node.modulatedPorts & (1 << kSustainPort)))
                    return false;
                break;
            case Opcode::kBellEq:
            case Opcode::kFilter:
                if (node.state[0] != 0.0f || node.state[1] != 0.0f || node.state[2] != 0.0f || node.state[3] != 0.0f)
                    return false;
                break;
            case Opcode::kHold: // the first ones are the phases
                if (node.state[2] != 0.0f || node.state[3] != 0.0f)
                    return false;
                break;
            }
        }
        return true;
    }

    // stack is the top of the stack, and in stereo the left channel is the last one
    float* Synth::RenderVoice(Voice& voice, float* stack, int32_t& elapsedTime)
    {
        auto* nodes = m_nodes.data() + voice.firstNode;
        for (auto* end = nodes + voice.numNodes; nodes != end; nodes++)
        {
            auto& node = *nodes;
            const auto& op = *node.op;
            const int32_t numChannels = op.numChannels;
            const bool isStereo = numChannels == 2;
            auto* state = node.state;
            auto* ports = node.ports;

            float params[kNumPorts];
            for (uint32_t i = 0; i < kNumPorts; i += 4)
            {
                const auto modulation = _mm_loadu_ps(ports + i);
                _mm_storeu_ps(params + i, _mm_add_ps(_mm_loadu_ps(node.params + i), modulation));
                _mm_storeu_ps(ports + i, _mm_and_ps(modulation, _mm_loadu_ps(reinterpret_cast<const float*>(node.portMasks + i))));
            }

            switch (op.opcode)
            {
            // Arithmetic
            case Opcode::kAdd:
                for (int32_t i = 0; i < numChannels; i++)
                    stack[-i] += stack[-i - numChannels];
                break;
            case Opcode::kAddPop:
                for (int32_t i = 0; i < numChannels; i++)
                    stack[-i - numChannels] += stack[-i];
                stack -= numChannels;
                break;
            case Opcode::kMul:
                for (int32_t i = 0; i < numChannels; i++)
                    stack[-i] *= stack[-i - numChannels];
                break;
            case Opcode::kMulPop:
                for (int32_t i = 0; i < numChannels; i++)
                    stack[-i - numChannels] *= stack[-i];
                stack -= numChannels;
                break;
            case Opcode::kExchange:
                for (int32_t i = 0; i < numChannels; i++)
                    std::swap(stack[-i - numChannels], stack[-i]);
                break;
            case Opcode::kPush:
                for (int32_t i = 0; i < numChannels; i++)
                    stack[i + 1] = stack[i + 1 - numChannels];
                stack += numChannels;
                break;
            case Opcode::kPop:
                stack -= numChannels;
                break;

            // Sources
            case Opcode::kEnvelope:
            {
                if (!voice.isSustained)
                    state[0] = kEnvelopeRelease;
                auto level = state[1];
                if (state[0] == kEnvelopeAttack)
                {
                    level += MapNonLinear(node.caches[0], params[0]);
                    if (level >= 1.0f)
                    {
                        level = 1.0f;
                        state[0] = kEnvelopeDecay;
                    }
                }
                else if (state[0] == kEnvelopeDecay)
                {
                    level -= MapNonLinear(node.caches[1], params[1]);
                    if (level <= params[2])
                        level = params[2];
                }
                else if (state[0] == kEnvelopeRelease)
                {
                    level -= MapNonLinear(node.caches[2], params[3]);
                    if (level <= 0.0f)
                        level = 0.0f;
                }
                state[1] = level;
                for (int32_t i = 0; i < numChannels; i++)
                    *++stack = level * params[4];
                break;
            }
            case Opcode::kOscillator:
                stack = RenderOscillator(node, params, stack);
                break;
            case Opcode::kNoise:
                for (int32_t i = 0; i < numChannels; i++)
                    *++stack = ShapeWave(Random(), params[0]) * params[1];
                break;
            case Opcode::kLoadNote:
                for (int32_t i = 0; i < numChannels; i++)
                    *++stack = voice.note / 64.0f - 1.0f;
                break;
            case Opcode::kLoadValue:
                for (int32_t i = 0; i < numChannels; i++)
                    *++stack = params[0] * 2.0f - 1.0f;
                break;
            case Opcode::kReceive:
                for (int32_t i = numChannels - 1; i >= 0; i--)
                {
                    *++stack = ports[i];
                    ports[i] = 0.0f;
                }
                break;
            case Opcode::kIn:
                for (int32_t i = numChannels - 1; i >= 0; i--)
                {
                    *++stack = m_outputs[op.channel + i];
                    m_outputs[op.channel + i] = 0.0f;
                }
                break;

            // Sinks
            case Opcode::kOut:
                for (int32_t i = 0; i < numChannels; i++)
                    m_outputs[i] += params[0] * stack[-i];
                stack -= numChannels;
                break;
            case Opcode::kOutAux:
                for (int32_t i = 0; i < numChannels; i++)
                {
                    m_outputs[i] += params[0] * stack[-i];
                    m_outputs[i + 2] += params[1] * stack[-i];
                }
                stack -= numChannels;
                break;
            case Opcode::kAux:
                for (int32_t i = 0; i < numChannels; i++)
                    m_outputs[op.channel + i] += params[0] * stack[-i];
                stack -= numChannels;
                break;
            case Opcode::kSend:
                if (node.target)
                {
                    const auto amount = params[0] * 2.0f - 1.0f;
                    for (int32_t i = 0; i < numChannels && op.port + i < int32_t(kNumPorts); i++)
                        node.target->ports[op.port + i] += stack[-i] * amount;
                }
                if (op.isPopping)
                    stack -= numChannels;
                break;
            case Opcode::kSpeed:
            {
                const auto time = state[0] + float(exp2(double(stack[0] * 2.206896551724138f)) - 1.0);
                const auto numFrames = int32_t(time + 1.5f) - 1;
                state[0] = time - float(numFrames);
                elapsedTime += numFrames;
                stack--;
                break;
            }
            case Opcode::kSync:
                break;

            // Effects
            case Opcode::kGain:
                for (int32_t i = 0; i < numChannels; i++)
                    stack[-i] *= params[0];
                break;
            case Opcode::kInvGain:
                for (int32_t i = 0; i < numChannels; i++)
                    stack[-i] /= params[0];
                break;
            case Opcode::kDbGain:
            {
                auto& cache = node.caches[0];
                if (cache.input != params[0])
                {
                    cache.input = params[0];
                    cache.output = pow(2.0, double(params[0] * 2.0f - 1.0f) * 6.643856189774724);
                }
                for (int32_t i = 0; i < numChannels; i++)
                    stack[-i] *= float(cache.output);
                break;
            }
            case Opcode::kDistort:
                for (int32_t i = 0; i < numChannels; i++)
                    stack[-i] = ShapeWave(stack[-i], params[0]);
                break;
            case Opcode::kClip:
                for (int32_t i = 0; i < numChannels; i++)
                    stack[-i] = stack[-i] < -1.0f ? -1.0f : stack[-i] > 1.0f ? 1.0f : stack[-i];
                break;
            case Opcode::kCrush:
            {
                const auto step = MapNonLinear(node.caches[0], params[0]);
                for (int32_t i = 0; i < numChannels; i++)
                    stack[-i] = float(round(double(stack[-i] / step)) * double(step));
                break;
            }
            case Opcode::kHold:
            {
                const auto frequency = params[0] * params[0];
                for (int32_t i = 0; i < numChannels; i++)
                {
                    auto phase = state[i] - frequency;
                    if (phase <= 0.0f)
                    {
                        state[2 + i] = stack[-i];
                        phase += 1.0f;
                    }
                    stack[-i] = state[2 + i];
                    state[i] = phase;
                }
                break;
            }
            case Opcode::kPan:
                if (!isStereo)
                {
                    stack[1] = stack[0];
                    stack++;
                }
                stack[-1] *= params[0];
                stack[0] *= 1.0f - params[0];
                break;
            case Opcode::kFilter:
            {
                const auto frequency = params[0] * params[0];
                for (int32_t i = 0; i < numChannels; i++)
                {
                    auto low = state[i];
                    auto band = state[2 + i];
                    low += frequency * band;
                    const auto high = stack[-i] - low - params[1] * band;
                    band += frequency * high;
                    state[i] = low;
                    state[2 + i] = band;

                    float output = 0.0f;
                    if (op.lowpass)
                        output += low;
                    if (op.bandpass)
                        output += op.bandpass > 0 ? band : -band;
                    if (op.highpass)
                        output += op.highpass > 0 ? high : -high;
                    stack[-i] = output;
                }
                break;
            }
            case Opcode::kBellEq:
            {
                // peaking filter from the audio eq cookbook (https://shepazu.github.io/Audio-EQ-Cookbook/audio-eq-cookbook.html)
                auto& sine = node.caches[0];
                auto& cosine = node.caches[1];
                auto& gain = node.caches[2];
                const auto omega = 2.0f * params[0] * params[0];
                if (sine.input != omega)
                {
                    sine.input = omega;
                    sine.output = sin(double(omega));
                    cosine.output = cos(double(omega));
                }
                if (gain.input != params[2])
                {
                    gain.input = params[2];
                    gain.output = pow(2.0, double(params[2] - 0.5f) * 6.643856189774724);
                }
                const auto alpha = float(sine.output) * 2.0f * params[1];
                const auto u = alpha * float(gain.output);
                const auto v = alpha / float(gain.output);
                const auto b1 = -2.0f * float(cosine.output);
                for (int32_t i = 0; i < numChannels; i++)
                {
                    const auto x = stack[-i];
                    const auto y = ((1.0f + u) * x + state[i]) / (1.0f + v);
                    state[i] = b1 * x - b1 * y + state[2 + i];
                    state[2 + i] = (1.0f - u) * x - (1.0f - v) * y;
                    stack[-i] = y;
                }
                break;
            }
            case Opcode::kCompressor:
            {
                auto signalLevel = stack[0] * stack[0];
                if (isStereo)
                    signalLevel += stack[-1] * stack[-1];
                auto level = state[0];
                const auto param = signalLevel < level ? 1 : 0; // release or attack
                level += (signalLevel - level) * MapNonLinear(node.caches[param], params[param]);
                state[0] = level;

                float gain = 1.0f;
                const auto threshold = params[3] * params[3];
                if (level > threshold)
                    gain = float(pow(double(threshold / level), double(params[4] / 2.0f)));
                gain /= params[2];
                for (int32_t i = 0; i < numChannels; i++)
                    *++stack = gain;
                break;
            }
            case Opcode::kDelay:
                RenderDelay(node, params, stack);
                break;
            }
        }
        return stack;
    }

    float* Synth::RenderOscillator(Node& node, float* params, float* stack)
    {
        const auto& op = *node.op;
        auto stereoDetune = params[1] * 2.0f - 1.0f;
        for (uint32_t channel = 0; channel < op.numChannels; channel++)
        {
            float output = 0.0f;
            auto detune = stereoDetune;
            for (uint32_t i = 0; i <= op.unison; i++)
            {
                auto& state = node.state[channel + i * 2];

                auto phase = double(state) + (GetOscillatorFrequency(node, channel + i * 2, params[0], detune) + double(node.ports[kFrequencyPort]));

                float amplitude = 0.0f;
                if (op.oscillator == Oscillator::kSample)
                {
                    state = float(phase);
                    phase += double(params[2]);
                    auto index = int64_t(phase * 84.28074964676522 + 0.5);
                    if (index >= op.loopStart)
                        index = (index - op.loopStart) % op.loopLength + op.loopStart;
                    amplitude = m_samples->Get(index + op.sampleStart) / 32767.0f;
                }
                else
                {
                    phase += 1.0;
                    phase -= double(int64_t(phase));
                    state = float(phase);
                    phase += double(params[2]);
                    phase += 1.0;
                    phase -= double(int64_t(phase));
                    auto color = double(params[3]);
                    switch (op.oscillator)
                    {
                    case Oscillator::kSine:
                        if (phase < color)
                            amplitude = float(sin(6.283185307179586 * phase / color));
                        break;
                    case Oscillator::kTrisaw:
                        if (phase >= color)
                        {
                            phase = 1.0 - phase;
                            color = 1.0 - color;
                        }
                        amplitude = float(phase / color * 2.0 - 1.0);
                        break;
                    case Oscillator::kPulse:
                        amplitude = phase >= color ? -1.0f : 1.0f;
                        break;
                    case Oscillator::kGate:
                    {
                        // 16 steps from the color and the shape, with a low pass filter
                        const auto gate = uint32_t(op.values[3]) | (uint32_t(op.values[4]) << 8);
                        auto& previousAmplitude = node.state[4 + channel];
                        amplitude = float((gate >> (int32_t(phase * 16.0 + 0.5) & 15)) & 1);
                        amplitude += 0.99609375f * (previousAmplitude - amplitude);
                        previousAmplitude = amplitude;
                        break;
                    }
                    }
                }
                if (op.oscillator != Oscillator::kGate)
                    amplitude = ShapeWave(amplitude, params[4]);
                output += amplitude * params[5];

                if (i < op.unison)
                    params[2] += 0.08333333f; // don't start all the oscillators with the same phase
                detune = -detune * 0.5f;
            }
            *++stack = output;
            stereoDetune = -stereoDetune;
        }
        node.ports[kFrequencyPort] = 0.0f;
        return stack;
    }

    void Synth::RenderDelay(Node& node, const float* params, float* stack)
    {
        const auto& op = *node.op;
        const auto pregain = params[0] * params[0];
        const auto numLines = uint32_t(op.delayTimes.size()) / op.numChannels;
        const auto modulation = node.ports[kDelayTimePort] * 32767.0f;
        auto* line = m_delayLines.data() + node.delayLine;
        for (int32_t channel = op.numChannels - 1; channel >= 0; channel--)
        {
            const auto signal = stack[-channel];
            auto output = params[1] * signal;
            for (uint32_t i = 0; i < numLines; i++, line++)
            {
                auto time = line->time + modulation;
                if (op.isNoteTracking)
                {
                    auto& cache = node.caches[0];
                    const double note = m_voices[node.voice].note;
                    if (cache.input != note)
                    {
                        cache.input = note;
                        cache.output = exp2(note * 0.083333333333);
                    }
                    time /= float(cache.output);
                }
                const auto delayedSignal = line->buffer[(m_time - uint16_t(int64_t(time + 0.5f))) & line->mask];
                output += delayedSignal;
                line->dampState = params[3] * line->dampState + (1.0f - params[3]) * delayedSignal;
                line->buffer[m_time & line->mask] = params[2] * line->dampState + pregain * signal;
            }
            // remove the dc offset
            auto& last = line[-1];
            last.dcFilterState = output + (0.99609375f * last.dcFilterState - last.dcIn);
            last.dcIn = output;
            stack[-channel] = last.dcFilterState;
        }
        node.ports[kDelayTimePort] = 0.0f;
    }

    double Synth::GetOscillatorFrequency(Node& node, uint32_t index, float transpose, float detune) const
    {
        double pitch = 64.0f * (transpose * 2.0f - 1.0f) + detune;
        if (!node.op->isLfo)
            pitch += m_voices[node.voice].note;
        auto& cache = node.caches[index];
        if (cache.input != pitch)
        {
            cache.input = pitch;
            // the first scale is to have the middle C at the right place, the second one comes from 4klang
            cache.output = exp2(pitch * 0.083333333333) * (node.op->isLfo ? 0.000038 : 0.000092696138);
        }
        return cache.output;
    }

    float Synth::Random()
    {
        m_random *= 16007;
        return float(int32_t(m_random)) / -2147483648.0f;
    }

    float Synth::ShapeWave(float value, float amount)
    {
        if (amount == 0.5f) // neutral
            return value;
        return value * amount / (1.0f - amount + (2.0f * amount - 1.0f) * fabsf(value));
    }

    float Synth::MapNonLinear(Cache& cache, float value)
    {
        if (cache.input != value)
        {
            cache.input = value;
            cache.output = exp2(double(-24.0f * value));
        }
        return float(cache.output);
    }
}
// namespace sointu
