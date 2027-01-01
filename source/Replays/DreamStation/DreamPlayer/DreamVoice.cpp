#include "DreamVoice.h"
#include "DreamMath.h"
#include "DreamTables.h"

#include <algorithm>
#include <iterator>

namespace dream
{
    namespace
    {
        constexpr uint32_t kMaxParam = 80;
        constexpr uint32_t kTriggerDelay = 256;
        constexpr int32_t kFadeStart = 0x7e000000;
        constexpr int32_t kFadeStep = 0x2000000;
        constexpr uint32_t kFastRelease = 8704;
        constexpr uint32_t kStopRelease = 4096;
        constexpr int32_t kSmoothSpeed = 0x10000000;
        constexpr int32_t kCutoffSmoothSpeed = 0x8000000;

        int32_t ClampPitch(int32_t pitch) { return uint32_t(pitch) >= uint32_t(Tables::kMaxPitch) ? Tables::kMaxPitch : pitch; }

        uint32_t WaveIndex(uint32_t phase) { return phase >> 19; }
    }
    // namespace

    //////////////////////////////////////////////////////////////////////////
    // Envelope
    //////////////////////////////////////////////////////////////////////////

    void Voice::Envelope::Init(const Tables& tables, int32_t newGain, uint32_t attack, uint32_t decay, uint32_t sustainLevel, uint32_t release)
    {
        gain = int32_t(uint32_t(newGain) * 16 / 41) % int32_t(Tables::kNumGains);
        attackRate = tables.attackRates[attack];
        decayRate = tables.decayRates[decay];
        sustain = tables.sustains[sustainLevel] * uint32_t(gain);
        releaseRate = tables.decayRates[release];
    }

    void Voice::Envelope::Restart()
    {
        state = kAttack;
        attackPhase = 0;
        decayPhase = 0;
        releasePhase = 0;
        isGated = true;
    }

    bool Voice::Envelope::Update(const std::vector<uint32_t>& attacks, const std::vector<uint32_t>& decays, uint32_t& value)
    {
        static constexpr uint32_t kPhaseEnd = 0x80000;
        static constexpr uint32_t kReleaseEnd = 0x7c000;
        static constexpr uint32_t kDecayOffset = (Tables::kNumGains - 1) * Tables::kEnvelopeSize;

        value = 0;
        if (gain == 0)
            return false;

        if (state == kAttack)
        {
            const auto phase = attackPhase;
            attackPhase += attackRate;
            if ((phase & kPhaseEnd) == 0)
            {
                value = peak = level = attacks[((phase + (uint32_t(gain) << 19)) >> 8) & 0xffff];
                return true;
            }
            state = kDecay;
        }
        if (state < 0)
        {
            const auto phase = decayPhase;
            decayPhase += decayRate;
            if ((phase & kPhaseEnd) == 0)
            {
                value = level = sustain + MulHighUnsigned(peak - sustain, decays[kDecayOffset + ((phase >> 8) & 2047)]);
                return true;
            }
            state = kSustain;
            level = sustain;
        }
        if (!isGated)
        {
            if (releasePhase >= kReleaseEnd)
                return false;
            releasePhase += releaseRate;
        }
        value = MulHighUnsigned(level, decays[kDecayOffset + ((releasePhase >> 8) & 2047)]);
        return true;
    }

    //////////////////////////////////////////////////////////////////////////
    // Sequencer
    //////////////////////////////////////////////////////////////////////////

    void Voice::Reset(const Song& song, const Offsets& offsets)
    {
        *this = {};
        m_tables = &Tables::Get();
        m_song = &song;
        m_offsets = &offsets;
    }

    void Voice::SetInstrument(uint32_t instrument)
    {
        if (instrument >= kNumInstruments)
            instrument = 0;
        if (m_instrument == 0)
            m_instrument = instrument;
        m_nextInstrument = instrument;
        m_sampleOffset = 0;
    }

    void Voice::ClearSlide()
    {
        m_slideStart = 0;
        m_slideSpeed = 0;
        m_vibratoDepth = 0;
        m_vibratoRate = 0;
    }

    void Voice::NoteOn(uint8_t note, uint8_t nextNote, int32_t transpose)
    {
        nextNote &= 127;
        auto value = note + transpose;
        if (m_slideSpeed != 0 && nextNote < Cell::kNumNotes)
        {
            m_nextNote = nextNote + transpose;
            m_slideStart = value *= 256;
        }
        else
            m_nextNote = value;

        if (m_nextInstrument == m_instrument && GetRaw(kLegato) != 0 && m_ampEnvelope.isGated)
        {
            m_note = value;
            return;
        }

        m_ampEnvelope.decayRate = kFastRelease;
        m_ampEnvelope.releaseRate = kFastRelease;
        m_ampEnvelope.isGated = false;
        if (m_ampEnvelope.state == Envelope::kAttack)
            m_ampEnvelope.sustain = 0;
        if (m_ampEnvelope.state != Envelope::kSustain)
            m_ampEnvelope.state = Envelope::kDecay;
        m_trigger = kTriggerDelay;
        m_isResonanceHalved = true;
        m_isFading = true;
    }

    void Voice::NoteOff()
    {
        m_ampEnvelope.Release();
        m_userEnvelope.Release();
        m_filterEnvelope.Release();
    }

    void Voice::Kill()
    {
        m_instrument = 0;
        for (auto& oscillator : m_oscillators)
            oscillator.type = kOscNone;
    }

    void Voice::ReleaseGates()
    {
        m_ampEnvelope.isGated = false;
        m_userEnvelope.isGated = false;
        m_filterEnvelope.isGated = false;
    }

    void Voice::Stop()
    {
        m_ampEnvelope.Release();
        m_trigger = 0;
        m_ampEnvelope.decayRate = kStopRelease;
        m_ampEnvelope.releaseRate = kStopRelease;
    }

    //////////////////////////////////////////////////////////////////////////
    // Parameters
    //////////////////////////////////////////////////////////////////////////

    uint32_t Voice::Get(Param param) const
    {
        return std::min(GetUnclamped(param), kMaxParam);
    }

    int32_t Voice::GetTune(Param param) const
    {
        return int32_t(GetUnclamped(param) * 0x999999u) >> 16;
    }

    int32_t Voice::GetCutoff() const
    {
        auto cutoff = (int32_t(GetUnclamped(kFilterCutoff)) + m_cutoffOffset) * 93;
        if (GetRaw(kFilterKeyTrack) != 0)
            cutoff += std::max(0, m_note - 24) * 64;
        return uint32_t(cutoff) >= uint32_t(Tables::kMaxCutoff) ? Tables::kMaxCutoff : cutoff;
    }

    void Voice::Init(int32_t transpose)
    {
        for (auto& oscillator : m_oscillators)
        {
            oscillator.phase = 0;
            oscillator.phase2 = 0;
            std::fill_n(oscillator.history, kQuad, 0);
            std::fill_n(oscillator.history2, kQuad, 0);
            std::fill_n(oscillator.output, kQuad, 0);
            oscillator.samplePosition = 0;
            oscillator.sampleFraction = 0;
            oscillator.splitTranspose = 0;
        }
        m_ampEnvelope.Restart();
        m_userEnvelope.Restart();
        m_filterEnvelope.Restart();
        for (auto& stage : m_filterStages)
            stage = {};
        m_isResonanceHalved = false;
        m_vibratoPhase = 0;
        m_smoothCounter = 0;
        m_isFading = false;
        m_amp = 2;
        m_fade = kFadeStart;

        const auto clampGain = [](int32_t gain) { return std::min(gain, int32_t(kMaxParam)); };
        m_ampEnvelope.Init(*m_tables, clampGain(int32_t(Get(kAmpGain)) + m_ampGainOffset), Get(kAmpAttack), Get(kAmpDecay), Get(kAmpSustain), Get(kAmpRelease));
        if (GetRaw(kFilterOn) != 0)
        {
            m_cutoff = GetCutoff();
            m_filterEnvelope.Init(*m_tables, clampGain(int32_t(GetUnclamped(kFilterGain)) + m_filterGainOffset)
                , Get(kFilterAttack), Get(kFilterDecay), Get(kFilterSustain), Get(kFilterRelease));
        }
        m_userDestination = 0;
        if (GetRaw(kUserOn) != 0)
        {
            m_userEnvelope.Init(*m_tables, int32_t(Get(kUserGain)), Get(kUserAttack), Get(kUserDecay), Get(kUserSustain), Get(kUserRelease));
            m_userDestination = GetRaw(kUserDestination);
        }

        m_pulseWidth = m_smoothedPulseWidth = int32_t(GetUnclamped(kOsc1PulseWidth) * 0x1966666u + 0x1000020u);
        m_oscillators[1].volume = m_oscillators[1].smoothedVolume = int32_t(Get(kOsc2Volume) * 0x1999999u);
        m_oscillators[2].volume = m_oscillators[2].smoothedVolume = int32_t(Get(kOsc3Volume) * 0x1999999u);
        m_channel = GetRaw(kMixerChannel) - 1;
        m_vibratoDelay = GetRaw(kVibratoDelay) * 16;
        m_gateTime = GetRaw(kGateTime) * 2;
        m_oscillators[0].tune = GetTune(kOsc1Tune);
        m_oscillators[1].tune = GetTune(kOsc2Tune) + (int32_t(GetRaw(kOsc2FineTune)) - 40) * 4;
        m_oscillators[2].tune = GetTune(kOsc3Tune) + (int32_t(GetRaw(kOsc3FineTune)) - 40) * 4;

        if (GetRaw(kOsc1Type) == kOscSample)
            InitSample(0, kOsc1Sample, kOsc1Split, GetRaw(kOsc1KeyTrack) ? 0 : transpose);
        if (GetRaw(kOsc2Type) == kOscSample)
            InitSample(1, kOsc2Sample, kOsc2Split, GetRaw(kOsc2KeyTrack) ? 0 : transpose);
        if (GetRaw(kOsc3Type) == kOscSample)
            InitSample(2, kOsc3Sample, kOsc3Split, 0);

        m_distortion = int32_t(Get(kDistortion) * 0x40000);
    }

    void Voice::InitSample(uint32_t index, Param sampleParam, Param splitParam, int32_t transpose)
    {
        auto& oscillator = m_oscillators[index];
        oscillator.sample = GetRaw(sampleParam);
        if (auto split = GetRaw(splitParam))
        {
            const auto key = int32_t((split - 1) * Song::kNumSplitKeys) + m_nextNote - transpose;
            if (key >= 0 && key < int32_t(Song::kNumSplits * Song::kNumSplitKeys))
            {
                oscillator.splitTranspose = m_song->splitTransposes[key] * 256;
                oscillator.sample = m_song->splitSamples[key];
            }
        }
        if (m_sampleOffset != 0 && oscillator.sample < m_song->samples.size())
            oscillator.samplePosition = m_song->samples[oscillator.sample].length / 100 * int32_t(m_sampleOffset);
    }

    void Voice::Update(int32_t transpose)
    {
        static constexpr uint32_t kSmoothPeriod = 64;

        m_smoothCounter = (m_smoothCounter + 1) % kSmoothPeriod;
        m_isActive = m_instrument != 0; // checked before the next note, so one quad is still rendered when it switches to the null instrument
        if (!m_isActive)
            return;

        if (m_trigger != 0)
        {
            bool isWaiting = false;
            if (m_trigger == 1)
            {
                m_instrument = m_nextInstrument;
                m_note = m_nextNote;
                if (m_slideStart != 0)
                    m_pitch = m_slideStart;
                isWaiting = int32_t(GetUnclamped(kAmpGain)) + m_ampGainOffset == 0;
                if (!isWaiting)
                    Init(transpose);
            }
            if (!isWaiting)
                m_trigger--;
        }

        if (m_fade != 0 && m_smoothCounter == 0)
            UpdateParameters();
    }

    int32_t Voice::UpdateVibrato()
    {
        int32_t rate, depth;
        if (m_vibratoRate != 0)
        {
            rate = m_vibratoRate;
            depth = m_vibratoDepth * 8;
        }
        else
        {
            depth = int32_t(std::min(GetRaw(kVibratoDepth) + (*m_offsets)[kVibratoDepth][m_instrument], kMaxParam)) * 8;
            if (depth == 0)
                return 0;
            if (m_vibratoDelay != 0)
            {
                m_vibratoDelay--;
                return 0;
            }
            rate = int32_t(Get(kVibratoRate));
        }
        const auto phase = m_vibratoPhase;
        m_vibratoPhase += uint32_t(rate) << 20;
        return MulHigh(m_tables->triangle[WaveIndex(phase)], depth);
    }

    int32_t Voice::UpdatePitch()
    {
        const auto target = m_note * 256;
        const auto speed = m_slideSpeed != 0 ? m_slideSpeed : int32_t(Get(kPortamento));
        if (speed == 0)
            m_pitch = target;
        else
        {
            const auto step = MulHigh(target - m_pitch, (81 - speed) * 0x800000);
            m_pitch += step == 0 ? 1 : step;
        }
        return m_pitch;
    }

    void Voice::UpdateParameters()
    {
        Smooth(m_distortion, int32_t(Get(kDistortion) * 0x40000), kSmoothSpeed);

        if (m_gateTime != 0)
        {
            if (m_gateTime == 1)
            {
                for (auto* envelope : { &m_ampEnvelope, &m_userEnvelope, &m_filterEnvelope })
                {
                    envelope->decayRate = envelope->releaseRate;
                    envelope->isGated = false;
                }
            }
            m_gateTime--;
        }

        const auto vibrato = UpdateVibrato();
        const auto pitch = UpdatePitch();

        // oscillator 1
        auto& osc1 = m_oscillators[0];
        Smooth(osc1.tune, GetTune(kOsc1Tune) + vibrato, kSmoothSpeed);
        osc1.pitch = ClampPitch((GetRaw(kOsc1KeyTrack) != 0 ? pitch + osc1.tune : osc1.tune * 3) + osc1.splitTranspose);
        osc1.type = uint8_t(GetRaw(kOsc1Type));
        if (osc1.type == kOscPulse)
        {
            m_pulseWidthRate = int32_t(GetUnclamped(kOsc1PulseWidthModulation)) * 16384;
            if (m_pulseWidthRate == 0)
            {
                Smooth(m_smoothedPulseWidth, int32_t(GetUnclamped(kOsc1PulseWidth) * 0x1966666u + 0x1000020u), kSmoothSpeed);
                m_pulseWidth = m_smoothedPulseWidth;
            }
        }

        // oscillators 2 and 3
        auto& osc2 = m_oscillators[1];
        auto& osc3 = m_oscillators[2];
        osc3.type = kOscNone;
        if (GetRaw(kOsc2On) != 0)
        {
            osc2.type = uint8_t(GetRaw(kOsc2Type));
            m_isSynced = GetRaw(kOsc2Sync) != 0;
            m_isRingModulated = GetRaw(kOsc2RingModulation) != 0;
            m_fm = int32_t(Get(kOsc2FmAmount) << 24);
            Smooth(osc2.tune, GetTune(kOsc2Tune) + vibrato + (int32_t(GetRaw(kOsc2FineTune)) - 40) * 4, kSmoothSpeed);
            osc2.pitch = ClampPitch((GetRaw(kOsc2KeyTrack) != 0 ? pitch + m_transposes[0] + osc2.tune : osc2.tune * 3) + osc2.splitTranspose);
            Smooth(osc2.smoothedVolume, int32_t(Get(kOsc2Volume) * 0x1999999u), kSmoothSpeed);
            osc2.volume = osc2.smoothedVolume;
            if (GetRaw(kOsc3On) != 0)
            {
                osc3.type = uint8_t(GetRaw(kOsc3Type));
                Smooth(osc3.tune, GetTune(kOsc3Tune) + vibrato + (int32_t(GetRaw(kOsc3FineTune)) - 40) * 4, kSmoothSpeed);
                osc3.pitch = ClampPitch(pitch + m_transposes[1] + osc3.tune + osc3.splitTranspose);
                Smooth(osc3.smoothedVolume, int32_t(Get(kOsc3Volume) * 0x1999999u), kSmoothSpeed);
                osc3.volume = osc3.smoothedVolume;
            }
        }
        else
        {
            osc2.type = kOscNone;
            m_isSynced = false;
            m_isRingModulated = false;
        }

        // filter
        m_filterType = 0;
        if (GetRaw(kFilterOn) != 0)
        {
            static constexpr uint8_t types[] = { 0, 1, 4, 3, 2, 5 };

            Smooth(m_cutoff, GetCutoff(), kCutoffSmoothSpeed);
            m_resonance = MulHighUnsigned(Get(kFilterResonance) >> (m_isResonanceHalved ? 1 : 0), 0x63333332);
            const auto type = GetRaw(kFilterType);
            m_filterType = type < std::size(types) ? types[type] : 0;
        }
        if (m_filterType != m_previousFilterType)
        {
            m_previousFilterType = m_filterType;
            for (auto& stage : m_filterStages)
                stage = {};
        }

        // lfo
        m_lfoDestination = 0;
        if (GetRaw(kLfoOn) != 0)
        {
            static constexpr uint8_t destinations[] = { 0, 2, 3, 1, 4 };

            m_lfoWave = uint8_t(GetRaw(kLfoWave));
            m_lfoDepth = int32_t(Get(kLfoDepth) * 0x1800000u);
            const auto rate = Get(kLfoRate) + 5;
            m_lfoRate = rate * rate * 2048;
            const auto destination = GetRaw(kLfoDestination);
            m_lfoDestination = destination < std::size(destinations) ? destinations[destination] : 0;
        }
    }

    //////////////////////////////////////////////////////////////////////////
    // Modulations
    //////////////////////////////////////////////////////////////////////////

    void Voice::ModulateByUserEnvelope(Modulation& modulation)
    {
        enum { kNone = 0, kFm, kPulseWidth, kPitch1, kPitch2, kVolume2, kCutoff };
        if (m_userDestination == kNone)
            return;

        uint32_t value;
        m_userEnvelope.Update(m_tables->linearAttacks, m_tables->linearDecays, value);
        switch (m_userDestination)
        {
        case kFm:
            modulation.fm = Add(modulation.fm, int32_t(value >> 1));
            break;
        case kPulseWidth:
            modulation.pulseWidth = Add(modulation.pulseWidth, int32_t(value >> 1));
            break;
        case kPitch1:
            modulation.pitch1 = std::min(modulation.pitch1 + int32_t(value >> 17), Tables::kMaxPitch);
            break;
        case kPitch2:
            modulation.pitch2 = std::min(modulation.pitch2 + int32_t(value >> 17), Tables::kMaxPitch);
            break;
        case kVolume2:
            modulation.volume2 = int32_t(m_tables->expAttacks[(Tables::kNumGains - 1) * Tables::kEnvelopeSize + (value >> 21)] >> 1);
            break;
        case kCutoff:
            modulation.cutoff = std::min(modulation.cutoff + int32_t(value >> 19), Tables::kMaxCutoff);
            break;
        }
    }

    void Voice::ModulateByLfo(Modulation& modulation)
    {
        static constexpr uint32_t kRandom = 4;
        enum { kNone = 0, kPulseWidth, kPitch1, kPitch2, kCutoff };
        static constexpr uint32_t kLfoPeriod = 4;

        if (m_lfoWave == 0)
            return;

        if (m_lfoCounter % kLfoPeriod == 0)
        {
            if (m_lfoWave != kRandom)
            {
                if (m_lfoWave < kRandom)
                    m_lfo = MulHigh(m_tables->lfo[(m_lfoWave - 1) * Tables::kLfoSize + (m_lfoPhase >> 22)], m_lfoDepth);
                m_lfoPhase += m_lfoRate;
            }
            else
            {
                const auto step = m_lfoRate * 4;
                m_lfoPhase += step;
                if (m_lfoPhase < step)
                {
                    m_lfoNoiseCounter++;
                    m_lfoNoiseSeed += m_lfoNoiseCounter;
                    m_lfoNoiseSeed *= m_lfoNoiseSeed;
                }
                m_lfoNoise = Sub(m_lfoNoise, MulHigh(Sub(m_lfoNoise, int32_t(m_lfoNoiseSeed) >> 1), 0x8000000));
                m_lfo = MulHigh(Shl(m_lfoNoise, 1), m_lfoDepth);
            }
        }

        switch (m_lfoDestination)
        {
        case kPulseWidth:
            modulation.pulseWidth = Add(modulation.pulseWidth, m_lfo);
            break;
        case kPitch1:
            modulation.pitch1 = std::clamp(modulation.pitch1 + (m_lfo >> 16), 0, Tables::kMaxPitch);
            break;
        case kPitch2:
            modulation.pitch2 = std::clamp(modulation.pitch2 + (m_lfo >> 16), 0, Tables::kMaxPitch);
            break;
        case kCutoff:
            modulation.cutoff = std::clamp(modulation.cutoff + (m_lfo >> 18), 0, Tables::kMaxCutoff);
            break;
        }
    }

    int32_t Voice::GetFilterCutoff(int32_t cutoff)
    {
        static constexpr int32_t kMaxAttackCutoff = 8179;

        uint32_t value;
        if (!m_filterEnvelope.Update(m_tables->linearAttacks, m_tables->linearDecays, value))
            return cutoff;
        if (m_filterEnvelope.state < 0)
        {
            const auto offset = uint32_t(std::min(cutoff, Tables::kMaxCutoff)) << 19;
            value += offset;
            if (value < offset)
                value = 0xf4000000;
            return int32_t(value >> 19);
        }
        cutoff += int32_t(value >> 19);
        if (cutoff >= Tables::kMaxCutoff)
            cutoff = m_filterEnvelope.state == Envelope::kAttack ? kMaxAttackCutoff : Tables::kMaxCutoff;
        return cutoff;
    }

    //////////////////////////////////////////////////////////////////////////
    // Oscillators
    //////////////////////////////////////////////////////////////////////////

    void Voice::RenderSample(Oscillator& oscillator, int32_t pitch)
    {
        if (oscillator.sample >= m_song->samples.size() || m_song->samples[oscillator.sample].length == 0)
        {
            std::fill_n(oscillator.output, kQuad, 0);
            return;
        }

        auto& sample = m_song->samples[oscillator.sample];
        const auto step = int32_t(m_tables->sampleSteps[pitch]);
        const auto stepFraction = m_tables->sampleStepFractions[pitch];
        auto position = oscillator.samplePosition;
        auto fraction = oscillator.sampleFraction;
        for (auto& output : oscillator.output)
        {
            fraction += stepFraction;
            position += step + (fraction < stepFraction ? 1 : 0);
            if (position >= sample.length)
            {
                position = sample.loopStart;
                fraction = 0;
            }
            const auto* values = sample.data.data() + position;
            fraction >>= 1;
            output = Add(Shl(MulHigh(Shl(int16_t(values[1] - values[0]), 16), int32_t(fraction)), 1), Shl(values[0], 16));
            fraction <<= 1;
        }
        oscillator.samplePosition = position;
        oscillator.sampleFraction = fraction;
    }

    // returns true when there is a new random value
    static bool UpdateNoise(int32_t& phase, uint32_t& seed, uint32_t& counter, int32_t& value, int32_t step)
    {
        const bool isNew = AddOverflows(phase, step);
        phase = Add(phase, step);
        if (isNew)
        {
            phase &= 0x7fffffff;
            counter++;
            seed += counter;
            seed *= seed;
            value = int32_t((seed & 0x7fffffff) + 0xc0000000);
        }
        return isNew;
    }

    // returns the last value of a register, used by mistake by the synchronization of the noise
    int32_t Voice::RenderOscillator1(const Modulation& modulation)
    {
        static constexpr int32_t kSawStart = 0x40000000;

        auto& oscillator = m_oscillators[0];
        const auto pitch = modulation.pitch1;
        const auto fm = modulation.fm;
        const auto syncMask = m_syncMask;
        const auto step = m_tables->steps[pitch];
        const auto fmDepth = m_tables->fmDepths[pitch];
        const auto* fmInput = m_oscillators[1].output;
        auto* output = oscillator.output;
        auto* history = oscillator.history;

        const auto getFm = [&](uint32_t i) { return fm != 0 ? MulHigh(Shl(MulHigh(fmInput[i], fm), 2), fmDepth) : 0; };
        const auto getFmLeftover = [&]() { return MulLow(Shl(MulHigh(fmInput[3], fm), 2), fmDepth); };

        switch (oscillator.type)
        {
        case kOscTriangle:
            {
                const auto triangleGain = m_tables->triangleGains[pitch];
                const auto sineGain = m_tables->triangleSineGains[pitch];
                int32_t sine = 0;
                for (uint32_t i = 0; i < kQuad; i++)
                {
                    if (syncMask & (1 << i))
                        oscillator.phase = 0;
                    const auto index = WaveIndex(oscillator.phase);
                    sine = m_tables->sine[index];
                    output[i] = Add(MulHigh(m_tables->triangle[index], triangleGain), Shl(MulHigh(sine, sineGain), 1));
                    oscillator.phase += uint32_t(Add(step, getFm(i)));
                }
                m_syncMask = 0;
                return fm != 0 && syncMask != 0 ? 0 : MulLow(sine, sineGain);
            }
        case kOscSaw:
            {
                const auto feedback = m_tables->sawFeedbacks[pitch];
                const auto offset = fm != 0 && syncMask != 0 ? 0 : m_tables->sawOffsets[pitch];
                int32_t leftover = 0;
                for (uint32_t i = 0; i < kQuad; i++)
                {
                    if (syncMask & (1 << i))
                    {
                        history[(i + 2) % kQuad] = kSawStart;
                        history[(i + 3) % kQuad] = kSawStart;
                        oscillator.phase = kSawStart;
                    }
                    const auto value = m_tables->sine[WaveIndex(oscillator.phase)];
                    const auto delta = Sub(value, history[(i + 2) % kQuad]);
                    history[i] = value;
                    output[i] = Add(value, offset);
                    oscillator.phase += uint32_t(Add(step, Shl(MulHigh(delta, feedback), 1), getFm(i)));
                    leftover = MulLow(delta, feedback);
                }
                m_syncMask = 0;
                return fm != 0 ? getFmLeftover() : syncMask != 0 ? 0 : leftover;
            }
        case kOscPulse:
            {
                // difference between 2 saws
                const auto feedback = m_tables->pulseFeedbacks[pitch];
                const auto pulseWidth = uint32_t(modulation.pulseWidth);
                auto* history2 = oscillator.history2;
                int32_t leftover = 0;
                m_pulseWidth = Add(m_pulseWidth, m_pulseWidthRate);
                for (uint32_t i = 0; i < kQuad; i++)
                {
                    if (syncMask & (1 << i))
                    {
                        history[(i + 2) % kQuad] = 0;
                        history[(i + 3) % kQuad] = 0;
                        history2[(i + 2) % kQuad] = 0;
                        history2[(i + 3) % kQuad] = 0;
                        oscillator.phase = 0;
                        oscillator.phase2 = 0;
                    }
                    const auto value = m_tables->loudSine[WaveIndex(oscillator.phase)];
                    const auto delta = Sub(value, history[(i + 2) % kQuad]);
                    const auto value2 = m_tables->loudSine[WaveIndex(oscillator.phase2 + pulseWidth)];
                    const auto delta2 = Sub(value2, history2[(i + 2) % kQuad]);
                    history[i] = value;
                    history2[i] = value2;
                    output[i] = Sub(value, value2);
                    const auto fmStep = Add(step, getFm(i));
                    oscillator.phase += uint32_t(Add(Shl(MulHigh(delta, feedback), 1), fmStep));
                    oscillator.phase2 += uint32_t(Add(Shl(MulHigh(delta2, feedback), 1), fmStep));
                    leftover = MulLow(delta2, feedback);
                }
                m_syncMask = 0;
                return fm != 0 ? getFmLeftover() : leftover;
            }
        case kOscNoise:
            {
                int32_t leftover = fm != 0 ? MulLow(fmInput[0], fm) : int32_t(kOscNoise);
                const auto noiseStep = Add(fm != 0 ? Shl(MulHigh(fmInput[0], fm), 2) : 0, step);
                for (uint32_t i = 0; i < kQuad; i++)
                {
                    if (UpdateNoise(oscillator.noisePhase, oscillator.noiseSeed, oscillator.noiseCounter, history[0], noiseStep))
                        leftover = history[0];
                    output[i] = history[0];
                }
                return leftover;
            }
        case kOscSample:
            RenderSample(oscillator, pitch);
            return output[3];
        default:
            for (uint32_t i = 0; i < kQuad; i++)
            {
                if (syncMask & (1 << i))
                    oscillator.phase = 0;
                output[i] = m_tables->sine[WaveIndex(oscillator.phase)];
                oscillator.phase += uint32_t(Add(step, getFm(i)));
            }
            m_syncMask = 0;
            return output[3];
        }
    }

    // returns false when the oscillator is off
    template <bool isSynced>
    bool Voice::RenderOscillator(Oscillator& oscillator, int32_t pitch, int32_t leftover)
    {
        const auto step = m_tables->steps[pitch];
        auto* output = oscillator.output;
        auto* history = oscillator.history;

        const auto updatePhase = [&]([[maybe_unused]] uint32_t i, int32_t value)
        {
            if constexpr (isSynced)
                m_syncMask |= AddOverflows(int32_t(oscillator.phase), value) ? 1 << i : 0;
            oscillator.phase += uint32_t(value);
        };

        switch (oscillator.type)
        {
        case kOscSine:
            for (uint32_t i = 0; i < kQuad; i++)
            {
                output[i] = m_tables->sine[WaveIndex(oscillator.phase)];
                oscillator.phase += uint32_t(step);
                if constexpr (isSynced)
                    m_syncMask |= oscillator.phase < uint32_t(step) ? 1 << i : 0;
            }
            return true;
        case kOscTriangle:
            {
                const auto triangleGain = m_tables->triangleGains[pitch];
                const auto sineGain = m_tables->triangleSineGains[pitch];
                for (uint32_t i = 0; i < kQuad; i++)
                {
                    const auto index = WaveIndex(oscillator.phase);
                    output[i] = Add(MulHigh(m_tables->triangle[index], triangleGain), Shl(MulHigh(m_tables->sine[index], sineGain), 1));
                    updatePhase(i, step);
                }
                return true;
            }
        case kOscSaw:
            {
                const auto feedback = m_tables->sawFeedbacks[pitch];
                const auto offset = m_tables->sawOffsets[pitch];
                for (uint32_t i = 0; i < kQuad; i++)
                {
                    const auto value = m_tables->sine[WaveIndex(oscillator.phase)];
                    const auto delta = Sub(value, history[(i + 2) % kQuad]);
                    history[i] = value;
                    output[i] = Add(value, offset);
                    updatePhase(i, Add(Shl(MulHigh(delta, feedback), 1), step));
                }
                return true;
            }
        case kOscPulse: // without width
            {
                const auto squareStep = m_tables->squareSteps[pitch];
                const auto warp = m_tables->squareWarps[pitch];
                for (uint32_t i = 0; i < kQuad; i++)
                {
                    const auto value = m_tables->sine[WaveIndex(oscillator.phase)];
                    output[i] = value;
                    updatePhase(i, Add(Shl(MulHigh(MulHigh(value, value), warp), 3), squareStep));
                }
                return true;
            }
        case kOscNoise:
            for (uint32_t i = 0; i < kQuad; i++)
            {
                if (UpdateNoise(oscillator.noisePhase, oscillator.noiseSeed, oscillator.noiseCounter, history[0], step))
                    leftover = history[0];
                if constexpr (isSynced)
                    m_syncMask |= output[i] >= leftover ? 1 << i : 0;
                output[i] = history[0];
            }
            return true;
        case kOscSample:
            RenderSample(oscillator, pitch);
            return true;
        default:
            std::fill_n(output, kQuad, 0);
            return false;
        }
    }

    //////////////////////////////////////////////////////////////////////////
    // Filter
    //////////////////////////////////////////////////////////////////////////

    void Voice::Filter(int32_t* output, int32_t cutoff)
    {
        static constexpr uint32_t kCascadeOffset = 0x38300;

        const auto processStage = [](FilterStage& stage, const Tables::Coefficients& coefficients, int32_t input)
        {
            const auto value = Add(MulHigh(input, coefficients.a), Shl(MulHigh(stage.y1, coefficients.b), 2), Shl(MulHigh(stage.y2, coefficients.c), 2));
            const auto result = Add(value, stage.y1);
            stage.y2 = stage.y1;
            stage.y1 = value;
            return result;
        };

        const auto index = m_resonance * Tables::kNumCutoffs + uint32_t(cutoff);
        switch (m_filterType)
        {
        case 2: // band pass
            {
                auto& coefficients = m_tables->filter24[(m_resonance >> 1) * Tables::kNumCutoffs + uint32_t(cutoff)];
                for (uint32_t i = 0; i < kQuad; i++)
                {
                    const auto value = processStage(m_filterStages[0], coefficients, output[i]);
                    output[i] = Shl(processStage(m_filterStages[1], coefficients, Sub(Shl(value, 5), output[i])), 1);
                }
                break;
            }
        case 3: // high pass
            {
                auto& coefficients = m_tables->filter12[index];
                const auto gain = m_tables->highPassGains[m_resonance];
                for (uint32_t i = 0; i < kQuad; i++)
                    output[i] = Sub(Shl(MulHigh(output[i], gain), 1), processStage(m_filterStages[0], coefficients, output[i]));
                break;
            }
        case 4: // low pass 24dB
            {
                auto& coefficients = m_tables->filter24[index];
                for (uint32_t i = 0; i < kQuad; i++)
                    output[i] = processStage(m_filterStages[2], coefficients, Shl(processStage(m_filterStages[1], coefficients, output[i]), 5));
                break;
            }
        case 5: // low pass 24dB with another resonance
            {
                auto& coefficients = m_tables->filter12[kCascadeOffset + (uint32_t(cutoff) >> 1)];
                auto& coefficients2 = m_tables->filter12[kCascadeOffset + (uint32_t(cutoff) >> 1) + (m_resonance + 4) * 64];
                for (uint32_t i = 0; i < kQuad; i++)
                    output[i] = Shl(processStage(m_filterStages[1], coefficients2, processStage(m_filterStages[0], coefficients, output[i])), 5);
                break;
            }
        default: // low pass 12dB
            {
                auto& coefficients = m_tables->filter12[index];
                for (uint32_t i = 0; i < kQuad; i++)
                    output[i] = processStage(m_filterStages[0], coefficients, output[i]);
                break;
            }
        }
    }

    //////////////////////////////////////////////////////////////////////////
    // Render
    //////////////////////////////////////////////////////////////////////////

    bool Voice::Render(int32_t* output)
    {
        m_lfoCounter++;
        if (IsSilent())
            return false;

        auto& osc1 = m_oscillators[0];
        auto& osc2 = m_oscillators[1];
        auto& osc3 = m_oscillators[2];

        if (m_isFading)
            m_fade -= kFadeStep;

        Modulation modulation = { m_fm, m_pulseWidth, osc1.pitch, osc2.pitch, osc2.volume, m_cutoff };
        ModulateByUserEnvelope(modulation);
        ModulateByLfo(modulation);

        const auto leftover = RenderOscillator1(modulation);
        const bool hasOsc2 = m_isSynced ? RenderOscillator<true>(osc2, modulation.pitch2, leftover) : RenderOscillator<false>(osc2, modulation.pitch2, 0);
        const bool hasOsc3 = hasOsc2 && RenderOscillator<false>(osc3, osc3.pitch, 0);

        const auto previousAmp = m_amp;
        uint32_t level;
        m_ampEnvelope.Update(m_tables->expAttacks, m_tables->expDecays, level);
        m_amp = int32_t(level >> 1);
        if (m_amp == 0)
            m_isFading = true;

        if (m_isRingModulated)
        {
            for (uint32_t i = 0; i < kQuad; i++)
                osc1.output[i] = MulShift30(osc1.output[i], osc2.output[i]);
        }

        auto amp = m_amp;
        const auto ampStep = Sub(m_amp, previousAmp) >> 2;
        for (uint32_t i = 0; i < kQuad; i++)
        {
            if (hasOsc3)
            {
                const auto value = Add(osc1.output[i] >> 2
                    , MulHigh(osc2.output[i], int32_t(uint32_t(modulation.volume2) >> 1))
                    , MulHigh(osc3.output[i], int32_t(uint32_t(osc3.volume) >> 1)));
                output[i] = Add(MulShift31(value, amp), MulHigh(value, amp) >> 1);
            }
            else if (hasOsc2)
                output[i] = MulShift31(Add(osc1.output[i] >> 1, MulHigh(osc2.output[i], modulation.volume2)), amp);
            else
                output[i] = MulHigh(osc1.output[i], amp);
            amp = Add(amp, ampStep);
        }

        if (m_filterType != 0)
            Filter(output, GetFilterCutoff(modulation.cutoff));

        // distortion
        if (m_distortion != 0)
        {
            static constexpr int32_t kDriveThreshold = 0x900000;
            const auto drive = Add(0x20000000, m_distortion >= kDriveThreshold ? Shl(m_distortion - kDriveThreshold, 7) : 0);
            const auto limit = 0xd00000 - (m_distortion >> 1);
            for (uint32_t i = 0; i < kQuad; i++)
            {
                const auto value = m_filterType != 0 ? Shl(MulHigh(MulHigh(output[i], m_fade), drive), 3) : MulHigh(output[i] >> 2, drive);
                output[i] = std::clamp(value, -limit, limit);
            }
        }
        else if (m_filterType != 0)
        {
            auto fade = m_fade;
            const auto fadeStep = Sub(m_previousFade, m_fade) >> 2;
            m_previousFade = m_fade;
            for (uint32_t i = 0; i < kQuad; i++)
            {
                output[i] = MulHigh(output[i], fade);
                fade = Sub(fade, fadeStep);
            }
        }
        else
        {
            for (uint32_t i = 0; i < kQuad; i++)
                output[i] >>= 6;
        }
        return true;
    }
}
// namespace dream
