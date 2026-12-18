#include "ReplayV2.h"

#include <Core/String.h>
#include <Core/Window.inl.h>
#include <Imgui.h>
#include <ReplayDll.h>

#include <bit>
#include <pmmintrin.h>
#include <xmmintrin.h>

namespace rePlayer
{
    ReplayPlugin g_replayPlugin = {
        .replayId = eReplay::V2,
        .name = "V2 Redux",
        .extensions = "v2m",
        .about = "V2 Redux\nCopyright (c) 2026 Martin Schrodt\n"
            "Farbrausch ViruZ II\nCopyright (c) 2000-2008 Tammo \"kb\" Hinrichs",
        .settings = "V2 Redux",
        .init = ReplayV2::Init,
        .load = ReplayV2::Load,
        .displaySettings = ReplayV2::DisplaySettings,
        .editMetadata = ReplayV2::Settings::Edit
    };

    bool ReplayV2::Init(SharedContexts* ctx, Window& window)
    {
        ctx->Init();

        window.RegisterSerializedData(ms_patterns, "ReplayArtOfNoisePatterns");

        return false;
    }

    Replay* ReplayV2::Load(io::Stream* stream, CommandBuffer metadata)
    {
        if (stream->GetSize() < 4 || stream->GetSize() > 1024 * 1024 * 256)
            return nullptr;
        auto data = stream->Read();
        if (data[2] != 0 || data[3] != 0)
            return nullptr;

        auto era = v2redux::Era::Auto();
        uint64_t seed = 0;
        if (auto settings = metadata.Find<Settings>())
        {
            if (settings->version)
                era.base = settings->version - 1;
            if (settings->overriddenDeltas[0] || settings->overriddenDeltas[1])
            {
                era.overridden = settings->overriddenDeltas[0] | (uint64_t(settings->overriddenDeltas[1]) << 32);
                era.forcedNew = settings->deltas[0] | (uint64_t(settings->deltas[1]) << 32);
            }
            seed = settings->seed[0] | (uint64_t(settings->seed[1]) << 32);
        }

        auto oldFP = _mm_getcsr();
        _mm_setcsr(oldFP & ~(_MM_FLUSH_ZERO_MASK | _MM_DENORMALS_ZERO_MASK));
        auto* replay = new ReplayV2();
        if (replay->m_player.open(data.Items(), data.NumItems(), era) != v2redux::Result::OK)
        {
            delete replay;
            replay = nullptr;
        }
        else
        {
            replay->m_player.setSeed(seed);
            v2mpat::extract(data.Items(), data.NumItems(), kSampleRate, &replay->m_pattern);
        }
        _mm_setcsr(oldFP);
        return replay;
    }

    bool ReplayV2::DisplaySettings()
    {
        bool changed = false;
        const char* const patterns[] = { "Disable", "Enable" };
        changed |= ImGui::Combo("Show Patterns", &ms_patterns, patterns, NumItemsOf(patterns));
        return changed;
    }

    void ReplayV2::Settings::Edit(ReplayMetadataContext& context)
    {
        Settings dummy;
        auto* entry = context.metadata.Find<Settings>(&dummy);
        if (entry->numEntries == 4)
        {
            dummy.version = entry->version & 0x7;
            dummy.overriddenDeltas[0] = entry->version >> 3;
            dummy.deltas[0] = entry->overriddenDeltas[0];
            dummy.seed[0] = entry->overriddenDeltas[1];
            dummy.seed[1] = entry->deltas[0];
            context.metadata.Remove(dummy.commandId);
            entry = &dummy;
        }

        static v2redux::Era eras[] = { v2redux::eras::fr08, v2redux::eras::flybye,
            v2redux::eras::fr014, v2redux::eras::fr019,
            v2redux::eras::candytron, v2redux::eras::fr022,
            v2redux::eras::brullwurfel, v2redux::eras::kkrieger2004,
            v2redux::eras::werkkzeug1, v2redux::eras::v5public,
            v2redux::eras::werkkzeug3, v2redux::eras::release2004
        };

        uint64_t entryDeltas = entry->deltas[0] + (uint64_t(entry->deltas[1]) << 32);
        uint64_t entryOverriddenDeltas = entry->overriddenDeltas[0] + (uint64_t(entry->overriddenDeltas[1]) << 32);

        int index = 0;
        if (entry->version != 0 || entryDeltas != 0 || entryOverriddenDeltas != 0)
        {
            v2redux::Era era = {
                .base = int(entry->version) - 1,
                .overridden = entryOverriddenDeltas,
                .forcedNew = entryDeltas
            };
            index = NumItemsOf(eras) + 1;
            for (int i = 0; i < NumItemsOf<int>(eras); ++i)
            {
                if (era.base == eras[i].base && era.overridden == eras[i].overridden && era.forcedNew == eras[i].forcedNew)
                {
                    index = i + 1;
                    break;
                }
            }
        }
        ImGui::SetNextItemWidth(-FLT_MIN);
        static const char* presets[] = { "Preset: Default", "Preset: fr08", "Preset: flybye", "Preset: fr014",
            "Preset: fr019", "Preset: candytron", "Preset: kkrieger2004", "Preset: release2004", "Preset: custom" };
        if (ImGui::Combo("##Presets", &index, presets, NumItemsOf(presets)))
        {
            if (index == 0)
            {
                entry->version = 0;
                entryOverriddenDeltas = entryDeltas = 0;
            }
            else if (index != NumItemsOf<int>(presets) - 1)
            {
                entry->version = eras[index - 1].base + 1;
                entryOverriddenDeltas = eras[index - 1].overridden;
                entryDeltas = eras[index - 1].forcedNew;
            }
        }

        ImGui::SetNextItemWidth(-FLT_MIN);
        index = entry->version;
        static const char* versions[] = { "Version: Auto", "Version: 0 (fr08)", "Version: 1 (flybye)", "Version: 2 (?)", "Version: 3 (fr014)", "Version: 4 (fr019)", "Version: 5 (candytron)", "Version: 6 (2004 synth.asm)" };
        ImGui::Combo("##Versions", &index, versions, NumItemsOf(versions));
        entry->version = uint32_t(index);

        for (int i = 0; i < v2redux::DELTA_COUNT; ++i)
        {
            static const char* deltaEnums[] = { "DELTA_ENV_CURVES", "DELTA_FRAME256", "DELTA_ENV_CLAMP_SUSREL", "DELTA_OSC_BOXFILTER",
                "DELTA_NOISE_LCG_MSVC", "DELTA_NATIVE_FSIN", "DELTA_NATIVE_FPATAN", "DELTA_OSC_FREQ_CONST",
                "DELTA_NO_DCOFFSET", "DELTA_CRUSHER_SPLIT_GAIN1", "DELTA_PGMCHANGE_V0", "DELTA_TICK_BEFORE_SET",
                "DELTA_SUBFRAME_RENDER", "DELTA_NO_VOICE_DCF", "DELTA_NO_MASTER_DCF", "DELTA_NO_MOOG",
                "DELTA_KEYSYNC_OSC_ONLY", "DELTA_RVB_E_FULLPREC", "DELTA_NO_COMP_BOOST", "DELTA_NO_AUX_BUSSES",
                "DELTA_NO_RVB_LOWCUT", "DELTA_CC6_HICUT", "DELTA_RDTSC_SEED", "DELTA_NO_FM_OSC",
                "DELTA_NO_CHAN_DCF", "DELTA_POLY_16", "DELTA_POLY_32", "DELTA_CHANMOD_NO_VOICE_SRC",
                "DELTA_NO_RONAN_CHANNEL", "DELTA_SVF_NO_DCO_UNDO", "DELTA_NO_MODSRC_NOTE", "DELTA_LFO_SH_LCG_MSVC",
                "DELTA_RONAN_MEMSET_RESET", "DELTA_RONAN_POW_FIST" };
            static const char* deltaTooltips[] = { "env attackmul -11/128 + dec/rel via calcfreq x10\n"
                "(calcfreq2/x11 did not exist in 2000)\n",
                "control frame 256 samples (2004: 128); implies\n"
                "volramp coeff 1/256 and env/LFO tick rate; LFO\n"
                "freq without the modern 0.5x compensation",
                "the val<=2^-13 ->OFF clamp only in SUSTAIN/\n"
                "RELEASE (2004 added the DECAY runout check);\n"
                "-> v0 envs decay into subnormals while gated",
                "tri/saw/pulse = 4x-oversampled numeric box\n"
                "filter (2004: analytic OSM convolution)",
                "noise LCG x214013+2531011 (2004: x196314165+\n"
                "907633515) + the 2000 16-bit float recurrence",
                "osc/LFO sine = native fsin (2004: fastsin poly)",
                "overdrive waveshaper = native atan (2004:\n"
                "fastatan rational poly)",
                "osc base freq = baked 3185015.0 (2004: computed\n"
                "from fcoscbase at runtime; SR-flexible)",
                "fcdcoffset (2^-18 denormal bias) absent\n"
                "everywhere (SVF, voice mix, chorus in, delay/\n"
                "reverb in)",
                "bitcrusher renders (in*gain1)*(32768/x) as two\n"
                "muls; 2004 folds gain1 into crush1 at set",
                "PGM change: no same-program early-out + resets\n"
                "ctl7 (chan volume) to 127",
                "frame control order TICK then SET: sub-objects\n"
                "step with the PREVIOUS frame's params",
                "render in sub-frame chunks with trailing-edge\n"
                "control tick (mid-frame note-on voice/chorus\n"
                "phase + control-edge facets)",
                "per-voice DC filter absent (voice = osc->flt->\n"
                "dist->volramp only)",
                "master DC filter absent(mix->lc / hc EQ direct)",
                "VCF modes 6/7 (MoogL/H) alias to passthrough",
                "noteOn keysync has no full-resync path: ANY\n"
                "keysync != 0 only zeros the osc phase counters\n"
                "(SYNC_FULL collapses to SYNC_OSC; noise/LFO/\n"
                "filter state RESUMES on re-trigger)",
                "reverb set: e = sqr(64/(revtime+1)) with the\n"
                "quotient kept at full precision through the square\n"
                "and no SRfclinfreq factor (2004: SR flexibility,\n"
                "1.0 at 44100). Derived from the oracle harness's\n"
                "default CW (PC64), which no demo host used, so\n"
                "an Era::hostFpu mode overrides this row for the\n"
                "global reverb.",
                "channel dcf1/comp/boost/dcf2 + global sum comp\n"
                "absent (no code in the v0 binary)",
                "AuxA/B busses absent (default-handled: rcv/send\n"
                "gains canonicalize to 0)",
                "reverb low-cut stage absent (ENGINE-GATED, not\n"
                "default-handled: the canonical global defaults\n"
                "give pre-v4 files a NONZERO lowcut param, so the\n"
                "2004 hpf stage would be a real extra filter)",
                "MIDI CC6 on channel 15 also sets the master high-cut\n"
                "hcfreq = sqr((val+1)/128). Present at v0 (fr08\n"
                "ProcessControlChange @0x40bded) and v5 (candytron\n"
                "\".FAKE 2 : Lowcut!\"); removed in the 2004 asm.",
                "osc-noise seed from rdtsc (0 under the pinned-rdtsc\n"
                "convention); 2004: fixed seed table {0xdeadbeef,\n"
                "0xbaadf00d,0xd3adc0de}. NOT the LFO S&H seed: that\n"
                "is rdtsc (-> 0) in every era, v6 included. Old at v0 (fr08\n"
                "syOscInit/syLFOInit) and v5 (candytron syOscInit\n"
                "@0x41dc99). Independent of DELTA_NOISE_LCG_MSVC.",
                "osc mode 5 (FM sine) absent: the 2000 oscjtab\n"
                "(fr08 image @0x40a565) maps modes 5/6/7 to OFF.\n",
                "channel dcf1/dcf2 DC filters absent: the v5\n"
                "syChanProcess is comp -> boost -> dist/chorus ->\n"
                "sends with no DC filter stage.",
                "voice pool is 16, not bigger. With DELTA_POLY_32\n"
                "this gives the pool size 16/32/64 (voicePoolSize()).\n"
                "A dense song saturating the period pool makes the\n"
                "old engine steal the oldest gate-off voice where a\n"
                "bigger pool opens a fresh one.\n",
                "voice pool is 32, not 64 (the 2004 value).",
                "the channel mod matrix applies only sources < 8\n"
                "(velocity, ctl1..7); voice-private sources >= 8\n"
                "(aenv/env2, lfo, note) are skipped. Old through v5:\n"
                "fr014 syChanSet @0x40fe39, fr019 @0x429900,\n"
                "candytron @0x41f741, kkrieger @0x449d8b, all\n"
                "`cmp al,8; jae`. The 2004 asm applies all sources.\n"
                "Same loop quirk: it runs on the CHANNEL struct, so\n"
                "source 0 (velocity) reads chan a1gain (`fld\n"
                "[ebp+4]`; fr-027 @0x40eb03, candytron @0x41f739);\n"
                "the v6 asm reads the voice velo.",
                "the channel-15 -> Ronan (speech vocal tract)\n"
                "routing. Old: ch15 is an ordinary music channel;\n"
                "the fr08 core inits Ronan but its render makes no\n"
                "Ronan calls. New (v5): ch15 -> ronanCBProcess.",
                "SVF 2x-oversampled step adds fcdcoffset to input\n"
                "but omits the `- fcdcoffset` undo on `l` in step 1.\n"
                "PROVEN in v6 hybrid binaries (fr-052 @0x803c39,\n"
                "ELEKTROSPACK, Short Stuff): `fld [esi]; fadd dco`\n"
                "without `fsub dco` before `faddp st(4)`. Only\n"
                "observable when DELTA_NO_DCOFFSET is New (so\n"
                "dco != 0). In release2004 (synth.asm), `fsub dco`\n"
                "was added alongside the V2DCF DC blockers.",
                "the voice mod-matrix has no \"Note\" source. OLD: the\n"
                "voice mod loop is `cmp al,8; jae X; ... X: and\n"
                "al,3; mov eax,[eax*4+tab]`, so sources 8..15 alias\n"
                "table[src&3] = AmpEG, EG2, LFO1, LFO2 (src 12 ->\n"
                "AmpEG, 13 -> EG2, 14 -> LFO1, 15 -> LFO2). NEW:\n"
                "src >= 12 is Note = 2*(note-48).",
                "LFO sample&hold uses the MSVC LCG (214013/2531011) +\n"
                "low-16 extraction. Split from NOISE_LCG_MSVC: the\n"
                "brullwurfel build has the old LCG in the osc noise\n"
                "but the 2004 one in the LFO S&H.",
                "Ronan's CC4 text-select reset zeroes the whole\n"
                "sequencer/DSP state (memset). Old: candytron `rep\n"
                "stosd` 0x5b dwords @0x1445d, kkrieger, 12dolls, ino,\n"
                "Werkkzeug3 hybrids, VSTi 1.0. New: the LIGHT reset\n"
                "of the public V2 1.5 core (applied mediocrity\n"
                "@0x418229): res[] defs re-pointed, \"off\" frames\n"
                "rebuilt at the current pitch, curp1=curp2=18,\n"
                "spos=4; wait4on/wait4off, framecount, scounter,\n"
                "cursyl, durfactor, invdur and filter state stay.",
                "Ronan's phoneme-transition pow(x, rank1/rank2). Old:\n"
                "the fprem build (fyl2x; fld1; fld st1; fprem;\n"
                "f2xm1; faddp; fscale, truncating split). New: the\n"
                "fist build (fyl2x; fist round-to-nearest; fisub\n"
                "fraction at PC24; f2xm1; faddp at PC24; 2^int built\n"
                "directly)."
            };

            bool isChecked = entryDeltas & (1ull << i);
            if (!(entryOverriddenDeltas & (1ull << i)))
            {
                ImGui::PushItemFlag(ImGuiItemFlags_MixedValue, true);
                if (ImGui::Checkbox(deltaEnums[i], &isChecked))
                    entryOverriddenDeltas |= 1ull << i;
                ImGui::PopItemFlag();
            }
            else
            {
                if (ImGui::Checkbox(deltaEnums[i], &isChecked))
                {
                    if (!isChecked)
                    {
                        entryDeltas &= ~(1ull << i);
                        entryOverriddenDeltas &= ~(1ull << i);
                    }
                    else
                        entryDeltas |= 1ull << i;
                }
            }
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal))
                ImGui::Tooltip(deltaTooltips[i]);
        }
        entry->deltas[0] = uint32_t(entryDeltas & 0xffFFffFF);
        entry->deltas[1] = uint32_t(entryDeltas >> 32);
        entry->overriddenDeltas[0] = uint32_t(entryOverriddenDeltas & 0xffFFffFF);
        entry->overriddenDeltas[1] = uint32_t(entryOverriddenDeltas >> 32);

        uint64_t seed = entry->seed[0] | (uint64_t(entry->seed[1]) << 32);
        char buf[32] = "";
        if (seed)
            sprintf(buf, "%llX", seed);
        ImGui::SetNextItemWidth(-FLT_MIN);
        if (ImGui::InputTextWithHint("##Seed", "Seed", buf, NumItemsOf(buf), ImGuiInputTextFlags_CharsHexadecimal | ImGuiInputTextFlags_CharsUppercase))
        {
            seed = 0;
            for (int i = 0; i < 16; ++i)
            {
                if (buf[i] == 0)
                    break;
                seed = (seed << 4) + (buf[i] >= '0' && buf[i] <= '9') ? (buf[i] - '0') : (buf[i] - 'A' + 10);
            }
            entry->seed[0] = uint32_t(seed & 0xffFFffFF);
            entry->seed[1] = uint32_t(seed >> 32);
        }

        context.metadata.Update(entry, entry->version == 0 && entryDeltas == 0 && entryOverriddenDeltas == 0 && seed == 0);
    }

    int32_t ReplayV2::ms_patterns = 1;

    ReplayV2::~ReplayV2()
    {}

    ReplayV2::ReplayV2()
        : Replay(eExtension::_v2m, eReplay::V2)
    {}

    uint32_t ReplayV2::Render(StereoSample* output, uint32_t numSamples)
    {
        if (!m_player.isPlaying())
        {
            if (!m_hasEnded)
            {
                m_hasEnded = true;
                return 0;
            }
        }
        auto oldFP = _mm_getcsr();
        _mm_setcsr(oldFP & ~(_MM_FLUSH_ZERO_MASK | _MM_DENORMALS_ZERO_MASK));
        m_player.render(pCast<float>(output), numSamples);
        _mm_setcsr(oldFP);
        return numSamples;
    }

    uint32_t ReplayV2::Seek(uint32_t timeInMs)
    {
        m_hasEnded = false;
        auto oldFP = _mm_getcsr();
        _mm_setcsr(oldFP & ~(_MM_FLUSH_ZERO_MASK | _MM_DENORMALS_ZERO_MASK));
        m_player.play(timeInMs);
        m_numPatSamples = uint32_t((timeInMs * kSampleRate) / 1000ull);
        _mm_setcsr(oldFP);
        return timeInMs;
    }

    void ReplayV2::ResetPlayback()
    {
        m_hasEnded = false;
        m_numPatSamples = 0;
        auto oldFP = _mm_getcsr();
        _mm_setcsr(oldFP & ~(_MM_FLUSH_ZERO_MASK | _MM_DENORMALS_ZERO_MASK));
        m_player.play();
        _mm_setcsr(oldFP);
    }

    void ReplayV2::ApplySettings(const CommandBuffer metadata)
    {
        if (auto settings = metadata.Find<Settings>())
        {
            uint64_t seed = settings->seed[0] | (uint64_t(settings->seed[1]) << 32);
            m_player.setSeed(seed);
        }
    }

    void ReplayV2::SetSubsong(uint32_t /*subsongIndex*/)
    {
        ResetPlayback();
    }

    uint32_t ReplayV2::GetDurationMs() const
    {
        return uint32_t(m_player.lengthMs());
    }

    uint32_t ReplayV2::GetNumSubsongs() const
    {
        return 1;
    }

    std::string ReplayV2::GetExtraInfo() const
    {
        return {};
    }

    std::string ReplayV2::GetInfo() const
    {
        char txt[32];
        sprintf(txt, "%d channels\n", std::popcount(m_pattern.used_channels));
        std::string info = txt;
        sprintf(txt, "%d", m_player.fileVersion());
        info += "v2m version ";
        info += txt;
        info +="\nV2 Redux";
        return info;
    }

    Replay::Patterns ReplayV2::UpdatePatterns(uint32_t numSamples, uint32_t numLines, uint32_t charWidth, uint32_t spaceWidth, Patterns::Flags flags)
    {
        m_numPatSamples += numSamples;

        uint32_t numVisChannels = std::popcount(m_pattern.used_channels);
        if (!ms_patterns && !(flags & Patterns::kEnablePatterns) && numVisChannels) // kEnablePatterns has priority over internal flag
            return {};

        int32_t numChannels = numVisChannels;

        // Rows are timed, not counted: find the last row that has already started.
        const std::vector<uint64_t>& times = m_pattern.row_sample;
        uint32_t lo = 0;
        uint32_t hi = m_pattern.rows - 1;
        while (lo < hi) {
            uint32_t mid = (lo + hi + 1) / 2;
            if (times[mid] <= m_numPatSamples) {
                lo = mid;
            }
            else {
                hi = mid - 1;
            }
        }

        Patterns patterns;
        patterns.lines.Reserve(65536);
        patterns.sizes.Resize(numLines);
        patterns.currentLine = lo;
        if (flags & (Patterns::kEnableInstruments | Patterns::kEnableEffects))
            patterns.width = (numChannels * 4 - 1) * charWidth;
        else
            patterns.width = (numChannels * 3) * charWidth + (numChannels - 1) * spaceWidth;
        uint16_t size = uint16_t(numChannels * 4 - 1);
        if (flags & Patterns::kEnableInstruments)
        {
            patterns.width += numChannels * 2 * charWidth + spaceWidth * numChannels;
            size += uint16_t(numChannels * 3);
        }
        if (flags & Patterns::kEnableEffects)
        {
            patterns.width += numChannels * 2 * charWidth + spaceWidth * numChannels;
            size += uint16_t(numChannels * 3);
        }

        int32_t numRows = m_pattern.rows;
        auto currentRow = patterns.currentLine - int32_t(numLines) / 2;

        for (uint32_t line = 0; line < numLines; currentRow++, line++)
        {
            if (currentRow >= 0 && currentRow < numRows)
            {
                char colorBit = -128; // 0x80

                for (auto channels = m_pattern.used_channels;;)
                {
                    auto channel = std::countr_zero(channels);

                    const auto& source = m_pattern.cells[currentRow * v2mpat::CHANNELS + channel];

                    char notename[4] = "...";
                    if (source.note)
                    {
                        static const char* names[12] = { "C-", "C#", "D-", "D#", "E-", "F-", "F#", "G-", "G#", "A-", "A#", "B-" };
                        if (source.vel)
                            core::sprintf(notename, "===");
                        else
                            sprintf(notename, "%s%d", names[source.note % 12], source.note / 12 + 1);
                    }

                    if (flags & Patterns::kEnableColors)
                    {
                        patterns.lines.Add(colorBit | (source.note ? Patterns::kColorText : Patterns::kColorEmpty));
                    }
                    patterns.lines.Add(notename, 3);
                    if (flags & Patterns::kEnableInstruments)
                    {
                        if (source.pgm)
                        {
                            if (flags & Patterns::kEnableColors)
                                patterns.lines.Add(colorBit | Patterns::kColorInstrument);
                            char buf[4];
                            sprintf(buf, " %02X", source.pgm);
                            patterns.lines.Add(buf, 3);
                        }
                        else
                        {
                            if (flags & Patterns::kEnableColors)
                                patterns.lines.Add(colorBit | Patterns::kColorEmpty);
                            patterns.lines.Add(" ..", 3);
                        }
                    }
                    if (flags & Patterns::kEnableEffects)
                    {
                        if (source.note && source.vel)
                        {
                            if (flags & Patterns::kEnableColors)
                                patterns.lines.Add(colorBit | Patterns::kColorPitch);
                            char buf[4];
                            sprintf(buf, " %02X", source.vel);
                            patterns.lines.Add(buf, 3);
                        }
                        else
                        {
                            if (flags & Patterns::kEnableColors)
                                patterns.lines.Add(colorBit | Patterns::kColorEmpty);
                            patterns.lines.Add(" ..", 3);
                        }
                    }
                    channels &= ~(1 << channel);
                    if (channels == 0)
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