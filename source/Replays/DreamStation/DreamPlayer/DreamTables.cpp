#include "DreamTables.h"

#include <algorithm>
#include <math.h>

namespace dream
{
    namespace
    {
        constexpr double kPi = 3.14159265359;
        constexpr double kSemitone = 1.059463094359;
        constexpr double kSubSemitone = 1.000225659305; // 256 per semitone

        // from the data of the tracker, one per semitone
        constexpr uint32_t kSawOffsets[] = {
            200749056, 201265152, 201408512, 202616832, 202866688, 203939840, 204378112, 205389824, 205848576, 206921728,
            207372288, 208302080, 209551360, 210128896, 210849792, 212377600, 212910080, 214372352, 215154688, 216530944,
            217350144, 218869760, 219643904, 221159424, 222568448, 223539200, 225275904, 226248704, 227930112, 229593088,
            230752256, 232398848, 234135552, 235884544, 237637632, 239382528, 240975872, 242974720, 244809728, 246603776,
            248598528, 250707968, 252780544, 254873600, 256972800, 259106816, 261464064, 263598080, 266002432, 268333056,
            270684160, 273053696, 275517440, 278044672, 280563712, 283080704, 285544448, 288034816, 290758656, 293142528,
            295813120, 298381312, 300924928, 303403008, 306049024, 308391936, 310837248, 313201664, 315674624, 317825024,
            320017408, 322072576, 324100096, 325935104, 327733760, 329247744, 330637312, 331809792, 332827648, 333533184,
            334063616, 334247424, 334073856, 333508608, 332525568, 331008000, 329227264, 326688768, 323295232, 319454208,
            314769408, 309141504, 302084096, 294027264, 284934144, 273907712, 260718592, 245252096, 227512320, 206839808,
            182366208, 153432064, 119287808, 80227328, 37134336, 0,
        };
        constexpr uint32_t kSquareSteps[] = {
            576549277, 576549277, 576549273, 576549272, 576549269, 576549264, 576549264, 576549267, 576549267, 576549264,
            576549259, 576549249, 576549242, 576549248, 576549247, 576549247, 576549188, 576549193, 576549193, 576549192,
            576549150, 576549147, 576549095, 576549036, 576548954, 576549024, 576549009, 576549004, 576548795, 576548687,
            576548606, 576548606, 576548343, 576548424, 576548048, 576547696, 576547544, 576547055, 576546934, 576546606,
            576546049, 576545344, 576544728, 576544064, 576542840, 576541424, 576540041, 576538003, 576536601, 576534546,
            576531233, 576527936, 576524814, 576519429, 576514185, 576507136, 576500608, 576491648, 576481600, 576470016,
            576455296, 576440000, 576420736, 576398848, 576371712, 576343648, 576311232, 576264576, 576220928, 576158976,
            576105984, 576034048, 575945472, 575869072, 575762432, 575642624, 575510912, 575368960, 575216864, 574998272,
            574822656, 574619440, 574406656, 574147072, 573915136, 573702144, 573422592, 573203456, 572981248, 572814848,
            572669696, 572560128, 572596224, 572681728, 572876800, 573166080, 573565472, 574074880, 574656512, 575279104,
            575875456, 576348416, 576549277,
        };

        // the original conversion keeps the low part of a 64 bits integer
        int32_t ToInt(double value)
        {
            return int32_t(uint32_t(int64_t(value)));
        }

        // the first 24 notes are the same one
        void ShiftPitches(std::vector<int32_t>& table)
        {
            static constexpr uint32_t kShift = 6144;
            static constexpr uint32_t kSize = 32768;
            std::copy_backward(table.begin(), table.begin() + kSize, table.begin() + kSize + kShift);
            std::fill(table.begin(), table.begin() + kShift, table[kShift]);
            std::fill(table.begin() + kSize + kShift, table.end(), table[kSize + kShift - 1]);
        }

        void Interpolate(std::vector<int32_t>& table, const uint32_t* values, uint32_t numSemitones)
        {
            for (uint32_t i = 0; i < numSemitones; i++)
            {
                const auto step = (double(values[i + 1]) - double(values[i])) / 256.0;
                double offset = 0.0;
                for (uint32_t j = 0; j < 256; j++)
                {
                    table[i * 256 + j] = ToInt(double(values[i]) + offset);
                    offset += step;
                }
            }
        }
    }
    // namespace

    const Tables& Tables::Get()
    {
        static const Tables tables;
        return tables;
    }

    Tables::Tables()
    {
        BuildOscillators();
        BuildFilters();
        BuildEnvelopes();
        BuildMixer();
    }

    void Tables::BuildOscillators()
    {
        for (uint32_t i = 0; i < kWaveSize; i++)
        {
            const auto value = sin(kPi * (i / 4096.0));
            sine[i] = ToInt(value * 1073741824.0);
            loudSine[i] = ToInt(value * 671088640.0);
        }
        for (uint32_t i = 0; i < kWaveSize; i++)
        {
            const auto position = int32_t(i < 2048 ? i : i < 6144 ? 4096 - i : i - 8192);
            triangle[i] = position * 1048575;
        }

        // both tables are contiguous and the first one is written too far, so the lowest pitches of the second one are wrong
        static constexpr uint32_t kNumMixedPitches = 57344;
        static constexpr uint32_t kFirstMixedPitch = 24576;
        std::vector<int32_t> gains(kNumPitches + kNumMixedPitches);
        for (uint32_t i = 0; i < kNumMixedPitches; i++)
        {
            gains[i] = 0x7fffffff;
            gains[kNumPitches + i] = 0;
        }
        double triangleGain = 2147483647.0;
        double sineGain = 0.0;
        double gainStep = 65536.0;
        for (uint32_t i = kFirstMixedPitch; i < kNumMixedPitches; i++)
        {
            gains[i] = ToInt(triangleGain);
            gains[kNumPitches + i] = ToInt(sineGain);
            if (triangleGain > 524288.0)
            {
                triangleGain -= gainStep;
                sineGain += gainStep;
                gainStep += 128.0;
            }
        }
        triangleGains.assign(gains.begin(), gains.begin() + kNumPitches);
        triangleSineGains.assign(gains.begin() + kNumPitches, gains.begin() + kNumPitches * 2);

        static constexpr uint32_t kNumSemitones = 124;
        steps.resize(kNumPitches);
        double value = 1592507.452321;
        for (uint32_t i = 0; i < kNumSemitones; i++)
        {
            steps[i * 256] = ToInt(value);
            for (uint32_t j = 1; j < 256; j++)
                steps[i * 256 + j] = ToInt(double(uint32_t(steps[i * 256 + j - 1])) * kSubSemitone);
            value *= kSemitone;
        }
        for (uint32_t i = kNumSemitones * 256; i < 32768; i++)
            steps[i] = steps[kNumSemitones * 256 - 1];

        const auto buildFeedbacks = [](std::vector<int32_t>& table, double maxValue, double slope)
        {
            table.resize(kNumPitches);
            double value = 100000.0;
            double scale = 1.0005;
            for (uint32_t i = 0; i < kNumSemitones * 256; i++)
            {
                const auto feedback = maxValue - value;
                table[i] = feedback > 0.0 ? ToInt(feedback) : 0;
                value *= scale;
                scale *= slope;
            }
        };
        buildFeedbacks(sawFeedbacks, 1275068416.0, 0.999999989);
        buildFeedbacks(pulseFeedbacks, 1962934272.0, 0.99999999);

        sawOffsets.resize(kNumPitches);
        Interpolate(sawOffsets, kSawOffsets, 105);

        static constexpr uint32_t kNumSquareSemitones = 102;
        static constexpr double kWarpOffset = 3141868742.0;
        squareSteps = steps;
        Interpolate(squareSteps, kSquareSteps, kNumSquareSemitones);
        squareWarps.resize(kNumPitches);
        value = 1153098554.0;
        for (int32_t i = kNumSquareSemitones; i >= 0; i--)
        {
            std::fill_n(squareWarps.begin() + i * 256, 256, ToInt(value + kWarpOffset));
            value /= kSemitone;
            value /= kSemitone;
        }
        for (uint32_t i = 0; i < kNumSquareSemitones; i++)
        {
            for (uint32_t j = 1; j < 256; j++)
            {
                value = double(uint32_t(squareWarps[i * 256 + j - 1])) - kWarpOffset;
                value *= kSubSemitone;
                value *= kSubSemitone;
                squareWarps[i * 256 + j] = ToInt(value + kWarpOffset);
            }
        }

        for (auto* table : { &steps, &sawFeedbacks, &sawOffsets, &pulseFeedbacks, &squareSteps, &squareWarps })
            ShiftPitches(*table);

        for (uint32_t i = 0; i < kLfoSize; i++)
            lfo[i] = ToInt(sin(kPi * (i / 512.0)) * 2147483647.0);
        auto* saw = lfo + kLfoSize;
        value = -1.0;
        for (uint32_t i = 0; i < kLfoSize; i++)
        {
            saw[i] = ToInt(value * 2147483647.0);
            value += i < 960 ? 0.002083333333333 : -0.03125;
        }
        auto* square = saw + kLfoSize;
        value = 0.0;
        for (uint32_t i = 0; i < kLfoSize / 2; i++)
        {
            square[i] = ToInt(value * 2147483647.0);
            square[i + kLfoSize / 2] = -square[i];
            if (i < 32)
                value += 0.03125;
            else if (i >= 480)
                value -= 0.03125;
        }

        sampleSteps.resize(kNumPitches);
        sampleStepFractions.resize(kNumPitches);
        double semitoneStep = 67108864.0;
        for (uint32_t i = 0; i < kNumPitches / 256; i++)
        {
            value = semitoneStep;
            for (uint32_t j = 0; j < 256; j++)
            {
                sampleStepFractions[i * 256 + j] = uint32_t(ToInt(value));
                sampleSteps[i * 256 + j] = uint32_t(ToInt(value / 65536.0 / 65536.0));
                value *= kSubSemitone;
            }
            semitoneStep *= kSemitone;
        }

        fmDepths.resize(kNumPitches, 0x20000000);
        value = 536870912.0;
        for (uint32_t i = 9216; i < 30720; i++)
        {
            fmDepths[i] = value < 2147483647.0 ? ToInt(value) : 0x7fffffff;
            value *= 1.00009;
        }
        value = 2147483647.0;
        for (uint32_t i = 30720; i < kNumPitches; i++)
        {
            fmDepths[i] = ToInt(value);
            value *= 0.999;
        }
    }

    void Tables::BuildFilters()
    {
        filter12.resize(kNumResonances * kNumCutoffs);
        filter24.resize(kNumResonances * kNumCutoffs);
        for (uint32_t i = 0; i < kNumResonances; i++)
        {
            const auto attenuation = 1.0 - double(i * i) * 0.0005;
            highPassGains[i] = ToInt(attenuation * 67108863.0);

            const auto buildCoefficients = [&](double frequency, double damping, double gain)
            {
                const auto frequency2 = frequency * frequency;
                const auto divider = damping * frequency + 1.0 + frequency2;
                Coefficients coefficients;
                coefficients.a = ToInt(268435456.0 * (frequency2 / divider) * attenuation * gain);
                const auto b = 1.0 - frequency2;
                coefficients.b = ToInt(1073741824.0 * ((b + b) / divider));
                coefficients.c = ToInt(1073741824.0 * -((1.0 - damping * frequency + frequency2) / divider));
                return coefficients;
            };

            const auto resonance = double(kNumResonances - 1 - i);
            for (uint32_t pass = 0; pass < 2; pass++)
            {
                const bool is24 = pass != 0;
                double frequency = 0.004;
                double minDamping = is24 ? 0.64 : 0.4;
                double gain = is24 ? 1e-06 : 0.5;
                for (uint32_t j = 0; j < kNumCutoffs; j++)
                {
                    const auto group = int32_t(j / 64);
                    auto damping = resonance * 0.002081165452653 * resonance / 100.0 * double((is24 ? 100 : 65) - group / 2) + minDamping;
                    if (i < 6)
                        damping = double(6 - i) * 0.3333 + damping;
                    (is24 ? filter24 : filter12)[i * kNumCutoffs + j] = buildCoefficients(frequency, damping, gain);

                    frequency *= 1.000902942799;
                    if (!is24)
                        minDamping *= 0.9993;
                    else if (group < 95)
                        minDamping *= 0.99955;
                    else
                        minDamping = (1.0 - minDamping) * 0.0005 + minDamping;
                    if (gain < 1.0)
                        gain *= is24 ? 1.05 : 1.001;
                }
            }
        }
    }

    void Tables::BuildEnvelopes()
    {
        for (auto* table : { &expAttacks, &expDecays, &linearAttacks, &linearDecays })
            table->resize(kNumGains * kEnvelopeSize);
        for (uint32_t i = 0; i < kNumGains; i++)
        {
            const auto gain = double(i);
            for (uint32_t j = 0; j < kEnvelopeSize; j++)
            {
                const auto index = i * kEnvelopeSize + j;
                const auto position = int32_t(kEnvelopeSize - 1 - j);
                const auto level = double(position * position) * 1025.00073266;
                expAttacks[index] = std::max(4u, uint32_t(ToInt((4294967295.0 - level) / 32.0 * gain + 1.0)));
                linearAttacks[index] = uint32_t(ToInt(double(j) * 2097664.124542 / 32.0 * gain + 1.0));
                if (linearAttacks[index] < 4)
                    expAttacks[index] = 4;
                expDecays[index] = uint32_t(ToInt(level / 31.0 * gain + 1.0));
                linearDecays[index] = uint32_t(ToInt(double(std::max(0, position - 1)) * 2097664.124542 / 32.0 * gain + 1.0));
            }
        }

        const auto buildRates = [](uint32_t* rates, double value, double scale)
        {
            for (int32_t i = kNumRates - 1; i >= 0; i--)
            {
                value *= scale;
                rates[i] = uint32_t(ToInt(value));
                if (i < 10)
                    scale *= 1.03;
            }
        };
        buildRates(attackRates, 10.0, 1.085);
        buildRates(decayRates, 8.0, 1.06);
        for (uint32_t i = 0; i < kNumRates; i++)
            sustains[i] = i * 0x186666;
    }

    void Tables::BuildMixer()
    {
        for (uint32_t i = 0; i < kNumVolumes; i++)
        {
            const auto volume = int32_t(i * i * 0xa72f0);
            masterVolumes[0][i] = ToInt(double(volume) * 0.6);
            masterVolumes[1][i] = volume;
            channelVolumes[i] = volume / 96;
        }
        for (uint32_t i = 0; i < kNumPans; i++)
        {
            sends[i] = int32_t(i * i * 0x147ae1);
            pans[i] = int32_t(i * 0x2666666 + 0x10000000);
        }

        struct Segment
        {
            uint32_t end;
            uint32_t level;
            uint32_t step;
        };
        static constexpr Segment segments[] = {
            { 32, 0, 0 }, { 64, 0, 0x2000000 }, { 128, 0x40000000, 0x800000 }, { 256, 0x60000000, 0x200000 }, { 512, 0x70000000, 0x80000 },
            { 1024, 0x78000000, 0x20000 }, { 2048, 0x7c000000, 0x8000 }, { 4096, 0x7e000000, 0x2000 },
            { 8192, 0x7d000000, 0x800 }, { 16384, 0x7d800000, 0x200 }
        };
        uint32_t i = 0;
        for (auto& segment : segments)
        {
            for (uint32_t start = i; i < segment.end; i++)
                limiter[i] = segment.level + (i - start) * segment.step;
        }
    }
}
// namespace dream
