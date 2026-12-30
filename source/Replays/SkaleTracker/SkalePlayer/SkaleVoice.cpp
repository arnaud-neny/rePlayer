#include "SkaleVoice.h"

#include <algorithm>
#include <math.h>

namespace skale
{
    void Equalizer::Setup(bool isEnabled, float gain, float frequency)
    {
        m_isEnabled = isEnabled;
        if (isEnabled)
        {
            float amplitude = float(pow(10.0, double(gain * 25.0f) * 0.025f));
            double omega = double(frequency) * 6.28318548f / kSampleRate;
            float alpha = float(sin(omega) * 0.5);
            float cosine = float(cos(omega));

            m_b[0] = float(1.0 + double(alpha) * amplitude);
            m_b[1] = -2.0f * cosine;
            m_b[2] = float(1.0 - double(alpha) * amplitude);
            m_a[0] = float(1.0 + double(alpha) / amplitude);
            m_a[1] = -2.0f * cosine;
            m_a[2] = float(1.0 - double(alpha) / amplitude);
        }
    }

    void Equalizer::Process(Frame* frames, uint32_t numFrames)
    {
        if (m_isEnabled)
        {
            for (uint32_t i = 0; i < numFrames; i++)
            {
                frames[i].left = m_states[0].Process(*this, frames[i].left);
                frames[i].right = m_states[1].Process(*this, frames[i].right);
            }
        }
    }

    inline float Equalizer::State::Process(const Equalizer& equalizer, float x0)
    {
        double a0 = equalizer.m_a[0];
        float y0 = float(equalizer.m_b[1] / a0 * x[0] + equalizer.m_b[2] / a0 * x[1] + equalizer.m_b[0] / a0 * x0
            - equalizer.m_a[1] / a0 * y[0] - equalizer.m_a[2] / a0 * y[1]);
        x[1] = x[0];
        x[0] = x0;
        y[1] = y[0];
        y[0] = y0;
        return y0;
    }

    void Filter::Reset(uint32_t type)
    {
        m_type = type;
        for (auto& state : m_states)
            state = {};
    }

    void Filter::Setup(float cutoff, float resonance)
    {
        static constexpr double kOmega = 0.000142471661f;
        double frequency = std::clamp(cutoff, 1.0f, 10000.0f);
        double r = std::max(resonance, 0.01f);
        switch (m_type)
        {
        case kLowPass2Poles:
            m_coefs[0] = float(2.0 - 2.0 * cos(frequency * 0.00014247619047619048));
            m_coefs[1] = float(1.0 - m_coefs[0]);
            m_coefs[2] = float((1.0 / m_coefs[1] + 1.0) * r);
            break;
        case kLowPass1:
            m_coefs[0] = float(2.0 - 2.0 * cos(frequency * 0.000142476187f));
            m_coefs[1] = float(r);
            break;
        case kLowPass2:
        {
            double cosine = float(cos(frequency * kOmega));
            m_coefs[0] = float(2.0 - 2.0 * cosine);
            float t = float((cosine - 1.0) * r);
            // the order of the max matters here to catch the nan when the cutoff is too low
            m_coefs[1] = std::max(0.01f, float((sqrt(-(cosine - 1.0) * (cosine - 1.0) * (cosine - 1.0)) * sqrt(2.0) + t) / t));
            break;
        }
        case kBandPass:
        {
            double cosine = float(cos(frequency * kOmega));
            m_coefs[0] = float(sqrt(((r - 4.0 * cosine * cosine) + 2.0) * r + 1.0) * (1.0 - r));
            m_coefs[1] = float(2.0 * cosine * r);
            m_coefs[2] = float(-r * r);
            break;
        }
        case kNotch:
        {
            double cosine = float(cos(frequency * kOmega));
            double gain = float((1.0 - r) * (1.0 - r) / (2.0 * (fabs(cosine) + 1.0)) + r);
            m_coefs[0] = float(gain);
            m_coefs[1] = float(gain * cosine * -2.0);
            m_coefs[2] = float(2.0 * r * cosine);
            m_coefs[3] = float(-r * r);
            break;
        }
        case kLowPass3:
            m_coefs[0] = float(r);
            break;
        case kAllPass:
        {
            double cosine = cos(frequency * kOmega);
            double sine = sin(frequency * kOmega);
            double p = cosine / r;
            double q = sine / r;
            double u = cosine * r;
            double v = sine * r;
            m_coefs[0] = float(r * r);
            m_coefs[1] = float(-2.0 * m_coefs[0] * p);
            m_coefs[2] = float((q * q + p * p) * m_coefs[0]);
            m_coefs[3] = float(2.0 * u);
            m_coefs[4] = float(-v * v - u * u);
            break;
        }
        }
    }

    template <typename Function>
    inline void Filter::Process(Frame* frames, uint32_t numFrames, Function&& function)
    {
        for (uint32_t i = 0; i < numFrames; i++)
        {
            frames[i].left = function(m_states[0].v, frames[i].left);
            frames[i].right = function(m_states[1].v, frames[i].right);
        }
    }

    void Filter::Process(Frame* frames, uint32_t numFrames)
    {
        const double c0 = m_coefs[0], c1 = m_coefs[1], c2 = m_coefs[2], c3 = m_coefs[3], c4 = m_coefs[4];
        switch (m_type)
        {
        case kLowPass2Poles:
            Process(frames, numFrames, [=](float* v, float x)
            {
                v[0] = float(((double(v[0]) - v[1]) * c2 + x) * c0 + v[0] * c1);
                v[1] = float(v[1] * c1 + v[0] * c0);
                return v[1];
            });
            break;
        case kLowPass1:
        case kLowPass2:
            Process(frames, numFrames, [=](float* v, float x)
            {
                v[0] = float((double(x) - v[1]) * c0 + v[0]);
                v[1] = float(double(v[1]) + v[0]);
                v[0] = float(v[0] * c1);
                return v[1];
            });
            break;
        case kBandPass:
            Process(frames, numFrames, [=](float* v, float x)
            {
                auto y = float(c2 * v[1] + c1 * v[0] + c0 * x);
                v[1] = v[0];
                v[0] = y;
                return y;
            });
            break;
        case kNotch:
            Process(frames, numFrames, [=](float* v, float x)
            {
                auto y = float((double(v[1]) + x) * c0 + c1 * v[0] + c3 * v[3] + c2 * v[2]);
                v[1] = v[0];
                v[0] = x;
                v[3] = v[2];
                v[2] = y;
                return y;
            });
            break;
        case kLowPass3:
            Process(frames, numFrames, [=](float* v, float x)
            {
                v[0] = float((double(x) - v[0]) * c0 + v[0]);
                return v[0];
            });
            break;
        case kAllPass:
            Process(frames, numFrames, [=](float* v, float x)
            {
                auto y = float(c0 * x + c1 * v[0] + c2 * v[1] + c3 * v[2] + c4 * v[3]);
                v[1] = v[0];
                v[0] = x;
                v[3] = v[2];
                v[2] = y;
                return y;
            });
            break;
        case kDcRemoval:
            Process(frames, numFrames, [](float* v, float x)
            {
                v[0] = float((double(x) - v[1]) * 4.56699991e-06f + v[0]);
                v[1] = float(double(v[1]) + v[0]);
                v[0] = float(double(v[0]) * 0.959999979f);
                return float(double(x) - v[1]);
            });
            break;
        }
    }

    void EnvelopeState::Start(const Envelope& newEnvelope)
    {
        envelope = &newEnvelope;
        isEnabled = newEnvelope.isEnabled;
        position = 0.0f;
    }

    void EnvelopeState::Update(float step, bool isReleased)
    {
        auto* points = envelope->points;
        uint32_t index = 0;
        for (uint32_t i = 0; i < envelope->numPoints; i++)
        {
            if (points[i].x <= position)
                index = i;
        }

        auto newValue = float(points[index].y);
        if (index + 1u < envelope->numPoints)
        {
            auto length = float(points[index + 1].x - points[index].x);
            if (length != 0.0f)
            {
                auto ratio = (double(position) - points[index].x) / length;
                newValue = float((1.0 - ratio) * points[index].y + ratio * points[index + 1].y);
            }

            position += envelope->isTempoScaled ? step : 1.0f;
            if (envelope->isSustainEnabled && !isReleased && points[envelope->sustain].x <= position)
                position = points[envelope->sustain].x;
            if (envelope->isLoopEnabled && points[envelope->loopEnd].x <= position)
                position = points[envelope->loopStart].x;
        }
        value = int32_t(newValue);
    }

    void SubVoice::Reset()
    {
        loopType = Sample::kNoLoop;
        isBackward = false;
        position = end = 0;
        fraction = 0;
        pan = targetPan = 0x80;
        numDelayFrames = numRampFrames = numKillFrames = 0;
    }

    void SubVoice::Start(const Sample& newSample, int32_t newNote, int8_t newFineTune)
    {
        sample = &newSample;
        loopType = newSample.loopType;
        isBackward = false;
        position = 0;
        end = newSample.numValues;
        if (loopType != Sample::kNoLoop && newSample.loopStart == newSample.loopEnd)
        {
            end = newSample.loopEnd;
            loopType = Sample::kNoLoop;
        }
        fraction = 0;

        note = newNote;
        fineTune = originalFineTune = newFineTune;
        period = 7680.0 - note * 64 - fineTune / 2;
        UpdateStep();

        numDelayFrames = 0;
        numRampFrames = kNumRampFrames;
        numKillFrames = 0;
    }

    void SubVoice::Restart(bool& isActive)
    {
        // it doesn't restart the sample, but it reactivates it if possible
        if (isBackward)
        {
            if (position > sample->loopStart)
                return;
            isBackward = false;
            position = sample->loopStart;
            isActive = true;
        }
        else if (loopType == Sample::kNoLoop)
            isActive = position < end;
        else
        {
            if (position >= sample->loopEnd)
            {
                isBackward = loopType == Sample::kPingPongLoop;
                position = isBackward ? sample->loopEnd - 1 : sample->loopStart;
            }
            isActive = true;
        }
    }

    void SubVoice::Kill()
    {
        numKillFrames = kNumKillFrames;
        numRampFrames = 0;
        for (uint32_t i = 0; i < 2; i++)
            killDeltas[i] = gains[i] * (-1.0f / kNumKillFrames);
    }

    void SubVoice::SetPeriod(double newPeriod)
    {
        period = std::clamp(newPeriod, 0.0, 7680.0);
        note = int32_t((7680.0 - period) * 0.015625);
        fineTune = int8_t(int32_t((7680.0 - period - note * 64) * 2.0));
        UpdateStep();
    }

    void SubVoice::SetNote(uint8_t newNote)
    {
        period = std::clamp(7680.0 - newNote * 64 - fineTune / 2, 0.0, 7680.0);
        note = int32_t((7680.0 - period - fineTune / 2) * 0.015625);
        UpdateStep();
    }

    void SubVoice::SetOffset(uint32_t offset)
    {
        auto newPosition = int64_t(offset);
        if (loopType == Sample::kNoLoop)
        {
            if (newPosition < end)
                position = int32_t(newPosition);
        }
        else if (newPosition <= sample->loopEnd)
            position = int32_t(newPosition);
        else if (loopType == Sample::kForwardLoop)
            position = sample->loopStart;
        else
        {
            position = sample->loopEnd;
            isBackward = true;
        }
    }

    void SubVoice::UpdateStep()
    {
        auto frequency = uint32_t(pow(2.0, (4608.0 - period) * 0.00130208337f) * 8363.0);
        step = ((frequency / kSampleRate) << kFractionBits) + uint32_t(double(frequency % kSampleRate) / kSampleRate * (1 << kFractionBits));
    }

    void SubVoice::Loop()
    {
        const int32_t frameSize = sample->isStereo ? 2 : 1;
        if (loopType == Sample::kForwardLoop)
            position = sample->loopStart + ((position - sample->loopEnd) & -frameSize);
        else
        {
            position = isBackward ? sample->loopStart : sample->loopEnd - frameSize;
            isBackward = !isBackward;
        }
    }

    template <bool isMixing>
    inline void SubVoice::RenderFrame(Frame* frame, int32_t nextFrame) const
    {
        const auto* values = sample->GetValues() + position;
        const double ratio = (fraction >> 8) * (1.0 / 1024);
        const auto left = (1.0 - ratio) * values[0] + ratio * values[nextFrame];
        const auto right = sample->isStereo ? (1.0 - ratio) * values[1] + ratio * values[nextFrame + 1] : left;
        if constexpr (isMixing)
        {
            frame->left = float(left * gains[0] + frame->left);
            frame->right = float(right * gains[1] + frame->right);
        }
        else
        {
            frame->left = float(left * gains[0]);
            frame->right = float(right * gains[1]);
        }
    }

    bool SubVoice::Render(Frame* frames, uint32_t numFrames, bool& isActive, bool isMixing)
    {
        return isMixing ? Render<true>(frames, numFrames, isActive) : Render<false>(frames, numFrames, isActive);
    }

    template <bool isMixing>
    bool SubVoice::Render(Frame* frames, uint32_t numFrames, bool& isActive)
    {
        auto* const framesEnd = frames + numFrames;
        if (!isMixing)
            std::fill(frames, framesEnd, Frame{});
        if (sample == nullptr || (!isActive && numKillFrames == 0))
            return false;

        const auto numFramesToSkip = std::min(numDelayFrames, numFrames);
        numDelayFrames -= numFramesToSkip;
        frames += numFramesToSkip;

        const int32_t frameSize = sample->isStereo ? 2 : 1;
        const auto advance = [&]()
        {
            fraction += step;
            const auto numValues = int32_t(fraction >> kFractionBits) * frameSize;
            position += isBackward ? -numValues : numValues;
            fraction &= (1 << kFractionBits) - 1;
        };
        const auto ramp = [&](const float* deltas)
        {
            gains[0] += deltas[0];
            gains[1] += deltas[1];
        };

        // playing
        while (isActive && numKillFrames == 0 && frames != framesEnd)
        {
            const auto limit = loopType == Sample::kNoLoop ? end : sample->loopEnd;
            if (isBackward ? position > sample->loopStart : position < limit)
            {
                if (numRampFrames)
                {
                    numRampFrames--;
                    ramp(rampDeltas);
                }
                // the original doesn't mix the sub voices when playing backward
                if (isBackward)
                    RenderFrame<false>(frames++, -frameSize);
                else
                    RenderFrame<isMixing>(frames++, frameSize);
                advance();
            }
            else if (loopType == Sample::kNoLoop)
            {
                isActive = false;
                Kill();
            }
            else
                Loop();
        }

        // fading out; the original doesn't loop when playing forward
        if (numKillFrames == 0)
            return false;
        while (frames != framesEnd && numKillFrames)
        {
            if (isBackward && position <= sample->loopStart)
                Loop();
            else
            {
                numKillFrames--;
                ramp(killDeltas);
                if (isBackward)
                    RenderFrame<false>(frames++, -frameSize);
                else
                {
                    position = std::min(position, loopType == Sample::kNoLoop ? end : sample->loopEnd);
                    RenderFrame<isMixing>(frames++, frameSize);
                }
                advance();
            }
        }
        return true;
    }

    void Voice::Reset()
    {
        for (auto& subVoice : subVoices)
            subVoice.Reset();
        numSubVoices = 1;
        isActive = false;
        isRouted = false;
        instrument = playingInstrument = kNoInstrument;
        noteOffset = 0;
        newNoteAction = 0;
        volumes[0] = volumes[1] = 1.0f;
        for (auto& band : equalizer)
            band.Disable();
    }

    void Voice::Kill()
    {
        volumeEnvelope.isEnabled = cutoffEnvelope.isEnabled = resonanceEnvelope.isEnabled = false;
        for (auto& subVoice : subVoices)
            subVoice.panEnvelope.isEnabled = false;
        if (isActive)
        {
            for (uint32_t i = 0; i < numSubVoices; i++)
                subVoices[i].Kill();
        }
        isActive = false;
        playingInstrument = kNoInstrument;
    }

    void Voice::SetNote(uint8_t note)
    {
        for (uint32_t i = 0; i < numSubVoices; i++)
            subVoices[i].SetNote(note);
    }

    void Voice::SetPeriod(double period)
    {
        for (uint32_t i = 0; i < numSubVoices; i++)
            subVoices[i].SetPeriod(period);
    }

    void Voice::SetOffset(uint32_t offset)
    {
        for (uint32_t i = 0; i < numSubVoices; i++)
        {
            if (subVoices[i].sample == nullptr)
                break;
            if (subVoices[i].sample->isStereo)
                offset *= 2; // the original keeps it for the next sub voices
            subVoices[i].SetOffset(offset);
        }
    }

    void Voice::SetDelay(uint32_t numFrames)
    {
        if (isActive)
        {
            for (uint32_t i = 0; i < numSubVoices; i++)
                subVoices[i].numDelayFrames = numFrames;
        }
    }

    void Voice::SetPan(uint8_t pan)
    {
        for (auto& subVoice : subVoices)
        {
            subVoice.panEnvelope.position = 0.0f;
            subVoice.basePan = pan;
            SetPan(subVoice, pan);
        }
        UpdatePan(0.0f);
    }

    void Voice::SetPan(SubVoice& subVoice, uint8_t pan)
    {
        subVoice.targetPan = pan;
        for (uint32_t i = 0; i < numSubVoices; i++)
            subVoices[i].numRampFrames = SubVoice::kNumRampFrames;
    }

    void Voice::SetChannelVolume(int32_t volume)
    {
        channelVolume = volume;
        UpdateVolume();
    }

    void Voice::UpdateVolume()
    {
        targetVolume = uint8_t(envelopeVolume * channelVolume * fade / (64 * int32_t(kMaxFade)));
        for (uint32_t i = 0; i < numSubVoices; i++)
            subVoices[i].numRampFrames = SubVoice::kNumRampFrames;
    }

    void Voice::UpdatePan(float step)
    {
        if (isActive)
        {
            for (uint32_t i = 0; i < numSubVoices; i++)
            {
                auto& subVoice = subVoices[i];
                if (subVoice.panEnvelope.isEnabled)
                {
                    subVoice.panEnvelope.Update(step, isReleased);
                    auto range = 0x80 - abs(subVoice.basePan - 0x80);
                    SetPan(subVoice, uint8_t(((range * (subVoice.panEnvelope.value - 32)) >> 5) + subVoice.basePan));
                }
            }
        }
    }

    void Voice::UpdateCutoff(float step)
    {
        if (isActive && cutoffEnvelope.isEnabled)
        {
            cutoffEnvelope.Update(step, isReleased);
            cutoff = float(cutoffEnvelope.value * 100);
        }
    }

    void Voice::UpdateResonance(float step)
    {
        if (isActive && resonanceEnvelope.isEnabled)
        {
            resonanceEnvelope.Update(step, isReleased);
            resonance = resonanceEnvelope.value * 0.015625f;
        }
    }

    void Voice::UpdateEnvelopes(float step)
    {
        if (isActive)
        {
            if (volumeEnvelope.isEnabled)
            {
                volumeEnvelope.Update(step, isReleased);
                envelopeVolume = volumeEnvelope.value;
                UpdateVolume();
            }
            UpdatePan(step);
            UpdateCutoff(step);
            UpdateResonance(step);
            if (isReleased)
            {
                UpdateVolume();
                fade -= fadeSpeed * 2;
                if (fade <= 0)
                    Kill();
            }
        }
    }

    void Voice::Update()
    {
        const auto getGain = [](uint32_t pan, uint32_t volume) { return double(std::min(pan, 0x80u) * volume) * 0.00300000003f * 0.0078125; };

        for (uint32_t i = 0; i < numSubVoices; i++)
        {
            auto& subVoice = subVoices[i];
            if (subVoice.numKillFrames == 0)
            {
                subVoice.gains[0] = float(getGain(0xff - subVoice.pan, currentVolume));
                subVoice.gains[1] = float(getGain(subVoice.pan, currentVolume));
            }
            if (subVoice.numRampFrames)
            {
                subVoice.rampDeltas[0] = float((getGain(0xff - subVoice.targetPan, targetVolume) - subVoice.gains[0]) * (1.0 / SubVoice::kNumRampFrames));
                subVoice.rampDeltas[1] = float((getGain(subVoice.targetPan, targetVolume) - subVoice.gains[1]) * (1.0 / SubVoice::kNumRampFrames));
            }
            subVoice.pan = subVoice.targetPan;
        }
        currentVolume = targetVolume;

        if (isFilterEnabled)
            filter.Setup(cutoff, resonance);
    }

    bool Voice::Render(Frame* frames, uint32_t numFrames)
    {
        if (!isActive && std::none_of(subVoices, subVoices + numSubVoices, [](auto& subVoice) { return subVoice.numKillFrames != 0; }))
        {
            isFading = false;
            return false;
        }

        // the original only keeps the state of the last sub voice
        for (uint32_t i = 0; i < numSubVoices; i++)
            isFading = subVoices[i].Render(frames, numFrames, isActive, i != 0);
        return isActive || isFading;
    }

    void Voice::ApplyEffects(Frame* frames, uint32_t numFrames)
    {
        for (auto& band : equalizer)
            band.Process(frames, numFrames);
        if (isFilterEnabled)
            filter.Process(frames, numFrames);
    }
}
// namespace skale