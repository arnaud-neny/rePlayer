#include "pretracker_internal.h"

#include <math.h>
#include <string.h>

// Semitone frequency ratios (matches DAT_0047bbe0 in PreTracker2.exe)
static const f32 s_pt2_semitone_ratio[12] = {
    1.0f,
    1.0594600439071655f,
    1.1224600076675415f,
    1.1892000436782837f,
    1.2599200010299683f,
    1.3348300457000732f,
    1.4142099618911743f,
    1.4982999563217163f,
    1.587399959564209f,
    1.6817899942398071f,
    1.781790018081665f,
    1.8877400159835815f,
};

// 8-tap Schroeder reverb comb lengths (matches Prt2Player.bin @ 0x0fa8)
static const u16 s_reverb_tap_lens[8] = {
    599, 617, 647, 683, 719, 751, 773, 797
};

#define REVERB_MAX_TAP_LEN 797

static inline i16 clamp_i16(i32 v) {
    if (v > 32767)
        return 32767;
    if (v < -32768)
        return -32768;
    return (i16)v;
}

static inline i8 clamp_i8(i32 v) {
    if (v > 127)
        return 127;
    if (v < -128)
        return -128;
    return (i8)v;
}

// Convert stored float sample back to 16-bit signed (Hi-Fi) or 8-bit signed (Amiga)
static inline i16 sample_f32_to_i16(f32 s) {
    i32 v = (i32)lrintf(s * 32768.0f);
    return clamp_i16(v);
}

static inline i8 sample_f32_to_i8(f32 s) {
    i32 v = (i32)lrintf(s * 128.0f);
    return clamp_i8(v);
}

// Compute exponential ADSR decay/release multiplier (matches FUN_0040e614 in PreTracker2.exe)
static u16 calc_wave_adsr_rate(i16 val) {
    if (val <= 0)
        return 0;
    if (val > 256)
        val = 256;
    f64 base = (f64)((256.0f - (f32)val) * (1.0f / 256.0f));
    f32 t = (f32)pow(base, 3.0);
    f32 v = ((1.0f - t) * 128.0f + 128.0f) * t;
    f32 u = v * (1.0f / 256.0f);
    f32 scale = 1.0f + (32.0f - 1.0f) * u; // std::lerp(1.0f, 32.0f, u)
    f32 f_res = 65535.0f - scale * v;
    if (!(f_res > 0.0f))
        return 0;
    if (f_res >= 65535.0f)
        return 65535;
    return (u16)(i32)f_res;
}

// Compute bitmask of all nodes reachable backwards from out_idx in O(PT2_MAX_NODES)
static u32 compute_reachable_mask(const Pt2WaveNode* nodes, int out_idx) {
    u32 visited = 1u << out_idx;
    int stack[PT2_MAX_NODES];
    int top = 0;
    stack[top++] = out_idx;

    while (top > 0) {
        int cur = stack[--top];
        if (nodes[cur].type == PT2_NODE_NONE)
            continue;
        for (int k = 0; k < 3; k++) {
            i8 in_idx = nodes[cur].inputs[k];
            if (in_idx >= 0 && in_idx < PT2_MAX_NODES && nodes[in_idx].type != PT2_NODE_NONE) {
                u32 bit = 1u << (u32)in_idx;
                if (!(visited & bit)) {
                    visited |= bit;
                    stack[top++] = in_idx;
                }
            }
        }
    }
    return visited;
}

// Clean disconnected/self inputs and prune unreachable nodes (matches FUN_0040dc3a)
static int preprocess_and_sort_nodes(const Pt2WaveNode src_nodes[PT2_MAX_NODES],
                                     Pt2WaveNode sorted_nodes[PT2_MAX_NODES]) {
    Pt2WaveNode work[PT2_MAX_NODES];
    memcpy(work, src_nodes, sizeof(work));

    int out_idx = -1;
    for (int i = 0; i < PT2_MAX_NODES; i++) {
        if (work[i].type == PT2_NODE_OUT) {
            out_idx = i;
            break;
        }
    }
    if (out_idx < 0)
        return 0;

    // Sanitize self-references and references to empty nodes
    for (int i = 0; i < PT2_MAX_NODES; i++) {
        for (int k = 0; k < 3; k++) {
            i8 in_idx = work[i].inputs[k];
            if (in_idx == i || (in_idx != -1 && (in_idx < 0 || in_idx >= PT2_MAX_NODES || work[in_idx].type == PT2_NODE_NONE))) {
                work[i].inputs[k] = -1;
            }
        }
    }

    // Prune nodes that do not feed Out
    u32 reachable = compute_reachable_mask(work, out_idx);
    for (int i = 0; i < PT2_MAX_NODES; i++) {
        if (work[i].type != PT2_NODE_NONE && !(reachable & (1u << (u32)i))) {
            work[i].type = PT2_NODE_NONE;
        }
    }

    // Topological sort (matches FUN_0040dcd6)
    typedef struct {
        int orig_idx;
        i8 rem_inputs[3];
    } SortEntry;

    SortEntry pending[PT2_MAX_NODES];
    int pending_count = 0;
    for (int i = 0; i < PT2_MAX_NODES; i++) {
        if (work[i].type != PT2_NODE_NONE) {
            pending[pending_count].orig_idx = i;
            pending[pending_count].rem_inputs[0] = work[i].inputs[0];
            pending[pending_count].rem_inputs[1] = work[i].inputs[1];
            pending[pending_count].rem_inputs[2] = work[i].inputs[2];
            pending_count++;
        }
    }

    // If only Out node remains, wave is silent
    if (pending_count == 0 || (pending_count == 1 && work[pending[0].orig_idx].type == PT2_NODE_OUT))
        return 0;

    int order[PT2_MAX_NODES];
    int order_count = 0;

    for (int guard = 0; guard < PT2_MAX_NODES * PT2_MAX_NODES && pending_count > 0; guard++) {
        bool progressed = false;
        for (int i = 0; i < pending_count; i++) {
            bool ready = true;
            for (int k = 0; k < 3; k++) {
                if (pending[i].rem_inputs[k] != -1) {
                    ready = false;
                    break;
                }
            }
            if (ready) {
                int picked = pending[i].orig_idx;
                order[order_count++] = picked;
                // Remove picked from pending
                for (int j = i; j < pending_count - 1; j++) {
                    pending[j] = pending[j + 1];
                }
                pending_count--;
                // Clear references to picked in remaining pending entries
                for (int j = 0; j < pending_count; j++) {
                    for (int k = 0; k < 3; k++) {
                        if (pending[j].rem_inputs[k] == picked) {
                            pending[j].rem_inputs[k] = -1;
                        }
                    }
                }
                progressed = true;
                break;
            }
        }
        if (!progressed) {
            // Unresolved cycle: reject graph safely (silence wave)
            return 0;
        }
    }

    int remap[PT2_MAX_NODES];
    memset(remap, 0, sizeof(remap));
    for (int i = 0; i < order_count; i++) {
        remap[order[i]] = i;
    }

    int synth_count = 0;
    for (int i = 0; i < order_count; i++) {
        Pt2WaveNode n = work[order[i]];
        if (n.type == PT2_NODE_OUT) {
            // Stop at Out node (matches FUN_0040df3e)
            break;
        }
        for (int k = 0; k < 3; k++) {
            if (n.inputs[k] >= 0 && n.inputs[k] < PT2_MAX_NODES) {
                n.inputs[k] = (i8)remap[n.inputs[k]];
            }
        }
        // Handle node mute/bypass flag (bit 0 -> Add(in0, 0))
        if (n.flags & 1) {
            n.type = PT2_NODE_ADD;
            n.inputs[1] = -1;
            n.params[0] = 0;
            n.params[1] = 0;
        }
        sorted_nodes[synth_count++] = n;
    }

    return synth_count;
}

typedef struct {
    Pt2WaveNode node;
    // Generic 16-bit phase / state accumulator
    u16 state_u16;
    i16 noise_hold;
    // Filter state (SVF)
    i16 flt_lp;
    i16 flt_bp;
    // ADSR compiled params & runtime state
    i16 adsr_attack_inc;
    u16 adsr_decay_mul;
    u16 adsr_sustain_scaled;
    u16 adsr_wait_samples;
    u16 adsr_release_mul;
    u16 adsr_gain;
    u16 adsr_env;
    u16 adsr_wait_cnt;
    u8 adsr_phase;
    // Get Wave compiled params & runtime state
    i32 gw_src_wave;
    u32 gw_src_len_fp;
    u32 gw_loop_len_fp;
    u32 gw_step;
    i32 gw_start_sample;
    i32 gw_end_sample;
    u32 gw_pos;
    // Chord compiled params & runtime state
    bool chord_valid;
    i32 chord_src_wave;
    u32 chord_src_len_fp;
    u32 chord_loop_len_fp;
    u16 chord_steps[4];
    u32 chord_pos[4];
    // Reverb state (each reverb node gets its own delay slice)
    u16 rev_idx[8];
    int rev_slot;
} CompiledNode;

static void compile_node(CompiledNode* cn, const Pt2WaveNode* n, const SongState* song, int cur_wave_idx) {
    memset(cn, 0, sizeof(*cn));
    cn->node = *n;

    // Initial phase for oscillators 1..4 comes from input 1 literal (matches FUN_00446fb6)
    if (n->type >= PT2_NODE_OSC_SAW && n->type <= PT2_NODE_OSC_SINE) {
        cn->state_u16 = (n->inputs[1] == -1) ? (u16)n->params[1] : 0;
    }

    if (n->type == PT2_NODE_ADSR) {
        i32 atk = n->params[0];
        if (atk < 0)
            atk = 0;
        if (atk > 256)
            atk = 256;
        cn->adsr_attack_inc = (i16)(0x7FFF / (atk * 16 + 1));
        cn->adsr_decay_mul = calc_wave_adsr_rate(n->params[1]);
        i32 sus_raw = (i32)n->params[2] * 128;
        if (sus_raw > 0x7FFF)
            sus_raw = 0x7FFF;
        if (sus_raw < 0)
            sus_raw = 0;
        i32 wait_p = n->params[3];
        if (wait_p < 0)
            wait_p = 0;
        if (wait_p > 256)
            wait_p = 256;
        cn->adsr_wait_samples = (u16)((wait_p * wait_p) / 2);
        u16 rel = calc_wave_adsr_rate(n->params[4]);
        cn->adsr_release_mul = rel < 1 ? 1 : rel;
        i32 gain = (i32)n->params[5] * 256;
        if (gain > 0xFFFF)
            gain = 0xFFFF;
        if (gain < 0)
            gain = 0;
        cn->adsr_gain = (u16)gain;
        cn->adsr_sustain_scaled = (u16)(i32)(((f32)cn->adsr_gain / 65535.0f) * (f32)sus_raw);
        cn->adsr_env = 0;
        cn->adsr_wait_cnt = 0;
        cn->adsr_phase = 0;
    } else if (n->type == PT2_NODE_GET_WAVE) {
        i32 src = (i32)n->params[0] - 1;
        cn->gw_src_wave = src;
        if (src >= 0 && src < cur_wave_idx && src < MAX_WAVES) {
            const WaveInfoV2* sw = &song->waveinfo_v2[src];
            u32 src_len = song->wavelength_table[src];
            u32 loop_len = (sw->loop_mode == PT2_LOOP_LOOP && sw->loop_end > sw->loop_start)
                               ? (u32)(sw->loop_end - sw->loop_start)
                               : (u32)sw->chipram;
            if (loop_len == 0 || loop_len > src_len)
                loop_len = src_len;
            cn->gw_src_len_fp = src_len << 8;
            cn->gw_loop_len_fp = loop_len << 8;

            // Pitch calculation (matches FUN_0040df3e lines 192-222), clamped to documented ranges
            i32 note = n->params[1];
            if (note < -71)
                note = -71;
            if (note > 71)
                note = 71;
            i32 fine = n->params[2];
            if (fine < -32)
                fine = -32;
            if (fine > 32)
                fine = 32;
            i32 oct = (note >= 0) ? (note / 12) : -((-note + 11) / 12);
            i32 rem = note - oct * 12;

            f32 ratio = (f32)((f64)fine / 384.0) + s_pt2_semitone_ratio[rem];
            if (oct < 0) {
                for (int k = 0; k < -oct; k++)
                    ratio *= 0.5f;
            } else {
                for (int k = 0; k < oct; k++)
                    ratio += ratio;
            }
            f32 step_f = ratio * 256.0f;
            if (!(step_f > 0.0f))
                step_f = 0.0f;
            if (step_f > 32767.0f)
                step_f = 32767.0f;
            cn->gw_step = (u32)(i32)step_f;
            cn->gw_start_sample = n->params[3] < 0 ? 0 : n->params[3];
            i32 end_s = (i32)n->params[3] + (i32)n->params[4];
            if (end_s < 0)
                end_s = 0;
            if (end_s > 0x7FFF)
                end_s = 0x7FFF;
            cn->gw_end_sample = end_s;
        } else {
            cn->gw_start_sample = 0;
            cn->gw_end_sample = 0;
        }
    } else if (n->type == PT2_NODE_CHORD) {
        i32 src = (i32)n->params[0] - 1;
        if (src >= 0 && src < cur_wave_idx && src < MAX_WAVES) {
            cn->chord_valid = true;
            cn->chord_src_wave = src;
            const WaveInfoV2* sw = &song->waveinfo_v2[src];
            u32 src_len = song->wavelength_table[src];
            u32 loop_len = (sw->loop_mode == PT2_LOOP_LOOP && sw->loop_end > sw->loop_start)
                               ? (u32)(sw->loop_end - sw->loop_start)
                               : (u32)sw->chipram;
            if (loop_len == 0 || loop_len > src_len)
                loop_len = src_len;
            cn->chord_src_len_fp = src_len << 8;
            cn->chord_loop_len_fp = loop_len << 8;

            for (int v = 0; v < 4; v++) {
                cn->chord_steps[v] = 0x0100;
            }

            i32 base_semi = n->params[1];
            if (base_semi < -48)
                base_semi = -48;
            if (base_semi > 48)
                base_semi = 48;

            for (int v = 0; v < 4; v++) {
                i32 semis;
                if (v == 0) {
                    semis = base_semi;
                } else {
                    i32 off = n->params[1 + v];
                    if (off <= 0)
                        continue;
                    if (off > 24)
                        off = 24;
                    semis = base_semi + off;
                }
                f32 mult = 1.0f;
                if (semis >= 12) {
                    int octs = semis / 12;
                    semis %= 12;
                    for (int k = 0; k < octs; k++)
                        mult = (f32)((f64)mult + (f64)mult);
                }
                if (semis < 0) {
                    int octs = (-semis - 1) / 12 + 1;
                    semis += octs * 12;
                    for (int k = 0; k < octs; k++)
                        mult = (f32)((f64)mult * 0.5);
                }
                f32 step_f = floorf(mult * s_pt2_semitone_ratio[semis] * 256.0f);
                if (!(step_f > 0.0f))
                    step_f = 0.0f;
                if (step_f > 65535.0f)
                    step_f = 65535.0f;
                cn->chord_steps[v] = (u16)step_f;
            }
        } else {
            cn->chord_valid = false;
        }
    }
}

static inline i16 read_input(const CompiledNode* cn, int slot, const i16* stack) {
    i8 idx = cn->node.inputs[slot];
    if (idx == -1) {
        return cn->node.params[slot];
    }
    return stack[idx];
}

static void generate_single_wave_v2(PlayerState* player, int wave_idx, PreWaveQuality quality) {
    const SongState* song = player->my_song;
    const WaveInfoV2* wi = &song->waveinfo_v2[wave_idx];
    f32* out_buf = player->wave_sample_table[wave_idx];
    u32 wave_len = song->wavelength_table[wave_idx];
    u32 total_len = song->wavetotal_table[wave_idx];

    memset(out_buf, 0, total_len * sizeof(f32));
    if (wave_len == 0)
        return;

    Pt2WaveNode sorted[PT2_MAX_NODES];
    int node_count = preprocess_and_sort_nodes(wi->nodes, sorted);
    if (node_count == 0)
        return;

    CompiledNode nodes[PT2_MAX_NODES];
    int reverb_count = 0;
    for (int i = 0; i < node_count; i++) {
        compile_node(&nodes[i], &sorted[i], song, wave_idx);
        if (nodes[i].node.type == PT2_NODE_REVERB) {
            nodes[i].rev_slot = reverb_count++;
        }
    }

    // Allocate dedicated 8-tap reverb delay lines per Reverb node
    i16* rev_buf = NULL;
    if (reverb_count > 0) {
        rev_buf = (i16*)calloc((size_t)reverb_count * 8 * REVERB_MAX_TAP_LEN, sizeof(i16));
    }

    // Per-wave noise PRNG (exact seeds from FUN_00446fb6 / Prt2Player.bin @ 0x0c52)
    u32 rng_a = 0x793A5678u;
    u32 rng_b = 0x1F3BA921u;
    u32 rng_c = 0u;

    const bool amiga_8bit = (quality == PRE_WAVE_QUALITY_AMIGA);

    for (u32 s = 0; s < wave_len; s++) {
        i16 stack[PT2_MAX_NODES];
        memset(stack, 0, sizeof(stack));
        i16 last_out = 0;

        for (int ni = 0; ni < node_count; ni++) {
            CompiledNode* cn = &nodes[ni];
            i16 out = 0;

            switch (cn->node.type) {
                case PT2_NODE_OSC_SAW: {
                    i16 freq = read_input(cn, 0, stack);
                    out = (i16)cn->state_u16;
                    cn->state_u16 = (u16)(cn->state_u16 + (u16)freq);
                    break;
                }
                case PT2_NODE_OSC_TRI: {
                    i16 freq = read_input(cn, 0, stack);
                    u16 p = cn->state_u16;
                    cn->state_u16 = (u16)(p + (u16)freq);
                    u16 folded = ((i16)p < 0) ? (u16)(~p) : p;
                    out = (i16)((u16)(folded + 0xC000u) * 2u);
                    break;
                }
                case PT2_NODE_OSC_PULSE: {
                    i16 freq = read_input(cn, 0, stack);
                    i16 duty_in = read_input(cn, 2, stack);
                    u16 p = cn->state_u16;
                    cn->state_u16 = (u16)(p + (u16)freq);
                    i16 duty = (duty_in < 0) ? (i16)(-duty_in) : duty_in;
                    out = ((i16)p >= duty) ? (i16)0x7FFF : (i16)0x8000;
                    break;
                }
                case PT2_NODE_OSC_SINE: {
                    i16 freq = read_input(cn, 0, stack);
                    cn->state_u16 = (u16)(cn->state_u16 + (u16)freq);
                    i16 x = (i16)(cn->state_u16 + 0xC000u);
                    i16 ax = (x < 0) ? (i16)(-x) : x;
                    out = (i16)((((i32)(i16)(0x7FFF - ax) * (i32)x) >> 16) * 8);
                    break;
                }
                case PT2_NODE_OSC_NOISE: {
                    i16 freq = read_input(cn, 0, stack);
                    i32 acc = (i32)(i16)cn->state_u16 + (i32)freq;
                    if (acc > 0x7FFF) {
                        rng_a ^= rng_b;
                        rng_c += rng_b;
                        rng_b += rng_a;
                        acc -= 0x8000;
                        cn->noise_hold = (i16)(u16)rng_c;
                    }
                    cn->state_u16 = (u16)acc;
                    out = cn->noise_hold;
                    break;
                }
                case PT2_NODE_MULTIPLY: {
                    i16 a = read_input(cn, 0, stack);
                    i16 b = read_input(cn, 1, stack);
                    out = clamp_i16(((i32)a * (i32)b) >> 15);
                    break;
                }
                case PT2_NODE_ADD: {
                    i16 a = read_input(cn, 0, stack);
                    i16 b = read_input(cn, 1, stack);
                    out = clamp_i16((i32)a + (i32)b);
                    break;
                }
                case PT2_NODE_ADD2: {
                    i16 a = read_input(cn, 0, stack);
                    i16 b = read_input(cn, 1, stack);
                    out = (i16)(((i32)a + (i32)b) >> 1);
                    break;
                }
                case PT2_NODE_DISTORTION: {
                    i16 a = read_input(cn, 0, stack);
                    i16 gain = read_input(cn, 1, stack);
                    i16 x = (i16)((a >> 6) * gain);
                    i16 ax = (x < 0) ? (i16)(-x) : x;
                    out = (i16)((((i32)(i16)(0x7FFF - ax) * (i32)x) >> 16) * 8);
                    break;
                }
                case PT2_NODE_FILTER: {
                    i16 in_sig = read_input(cn, 0, stack);
                    i16 cut_in = read_input(cn, 1, stack);
                    i16 res_in = read_input(cn, 2, stack);
                    i16 cutoff = (cut_in < 0) ? (i16)(-cut_in) : cut_in;
                    i16 reso = (res_in < 0) ? (i16)(-res_in) : res_in;

                    i32 bp_prev = (i32)cn->flt_bp;
                    i32 lp_delta = (i32)(i16)((i16)((bp_prev * (i32)cutoff) >> 16) * 2);
                    i32 lp = clamp_i16((i32)cn->flt_lp + lp_delta);

                    i32 q_term = (i32)(i16)((i16)(((i32)(i16)(0x7FFF - reso) * bp_prev) >> 16) * 2);
                    i32 hp = clamp_i16(((i32)in_sig >> 1) - q_term - lp);

                    i32 bp_delta = (i32)(i16)((i16)((hp * (i32)cutoff) >> 16) * 2);
                    i32 bp = clamp_i16(bp_prev + bp_delta);

                    cn->flt_lp = (i16)lp;
                    cn->flt_bp = (i16)bp;

                    i32 res = 0;
                    switch (cn->node.params[3]) {
                        case 0: res = lp * 2; break;
                        case 1: res = hp * 2; break;
                        case 2: res = bp * 2; break;
                        case 3: res = (bp + hp) * 2; break;
                        default: res = 0; break;
                    }
                    out = clamp_i16(res);
                    break;
                }
                case PT2_NODE_CHORD: {
                    if (!cn->chord_valid) {
                        out = 0;
                        break;
                    }
                    const f32* src_buf = player->wave_sample_table[cn->chord_src_wave];
                    u32 src_len = song->wavelength_table[cn->chord_src_wave];
                    if (amiga_8bit) {
                        i32 sum = 0;
                        int v = 0;
                        do {
                            u32 idx = cn->chord_pos[v] >> 8;
                            if (idx < src_len)
                                sum += (i32)sample_f32_to_i8(src_buf[idx]);
                            cn->chord_pos[v] += (u32)cn->chord_steps[v];
                            if (cn->chord_pos[v] >= cn->chord_src_len_fp &&
                                cn->chord_loop_len_fp > 0 &&
                                cn->chord_loop_len_fp <= cn->chord_src_len_fp) {
                                cn->chord_pos[v] =
                                    (cn->chord_src_len_fp - cn->chord_loop_len_fp) +
                                    ((cn->chord_pos[v] - cn->chord_src_len_fp) % cn->chord_loop_len_fp);
                            }
                            v++;
                        } while (v < 4 && cn->chord_steps[v] != 0x0100);
                        sum >>= 1;
                        out = (i16)((u32)(i32)clamp_i8(sum) << 8);
                    } else {
                        f32 sum = 0.0f;
                        int v = 0;
                        do {
                            u32 idx = cn->chord_pos[v] >> 8;
                            if (idx < src_len)
                                sum += src_buf[idx];
                            cn->chord_pos[v] += (u32)cn->chord_steps[v];
                            if (cn->chord_pos[v] >= cn->chord_src_len_fp &&
                                cn->chord_loop_len_fp > 0 &&
                                cn->chord_loop_len_fp <= cn->chord_src_len_fp) {
                                cn->chord_pos[v] =
                                    (cn->chord_src_len_fp - cn->chord_loop_len_fp) +
                                    ((cn->chord_pos[v] - cn->chord_src_len_fp) % cn->chord_loop_len_fp);
                            }
                            v++;
                        } while (v < 4 && cn->chord_steps[v] != 0x0100);
                        sum *= 0.5f;
                        out = sample_f32_to_i16(sum);
                    }
                    break;
                }
                case PT2_NODE_LOOP: {
                    i16 in_sig = read_input(cn, 0, stack);
                    u16 offset = (u16)cn->node.params[1];
                    u16 step = (u16)cn->node.params[2];
                    if (s < offset || offset == 0) {
                        out = in_sig;
                    } else {
                        u32 blend = cn->state_u16 >> 8;
                        cn->state_u16 = (u16)(cn->state_u16 + step);
                        i32 dry = ((i32)in_sig * (i32)(255u - blend)) >> 8;
                        if (amiga_8bit) {
                            i8 prev8 = sample_f32_to_i8(out_buf[s - offset]);
                            out = (i16)(dry + (i32)prev8 * (i32)blend);
                        } else {
                            i16 prev16 = sample_f32_to_i16(out_buf[s - offset]);
                            i32 wet = ((i32)prev16 * (i32)blend) >> 8;
                            out = clamp_i16(dry + wet);
                        }
                    }
                    break;
                }
                case PT2_NODE_GET_WAVE: {
                    if ((i32)s < cn->gw_start_sample || (i32)s >= cn->gw_end_sample ||
                        cn->gw_src_wave < 0 || cn->gw_src_wave >= wave_idx) {
                        out = 0;
                    } else {
                        const f32* src_buf = player->wave_sample_table[cn->gw_src_wave];
                        u32 src_len = song->wavelength_table[cn->gw_src_wave];
                        u32 idx = cn->gw_pos >> 8;
                        if (idx < src_len) {
                            if (amiga_8bit) {
                                out = (i16)((u32)(i32)sample_f32_to_i8(src_buf[idx]) << 8);
                            } else {
                                out = sample_f32_to_i16(src_buf[idx]);
                            }
                        }
                        cn->gw_pos += cn->gw_step;
                        if (cn->gw_pos >= cn->gw_src_len_fp &&
                            cn->gw_loop_len_fp > 0 &&
                            cn->gw_loop_len_fp <= cn->gw_src_len_fp) {
                            cn->gw_pos =
                                (cn->gw_src_len_fp - cn->gw_loop_len_fp) +
                                ((cn->gw_pos - cn->gw_src_len_fp) % cn->gw_loop_len_fp);
                        }
                    }
                    break;
                }
                case PT2_NODE_ADSR: {
                    switch (cn->adsr_phase) {
                        case 0: { // Attack
                            i32 next = (i32)(i16)cn->adsr_env + (i32)cn->adsr_attack_inc;
                            if (next < 0x7FFF) {
                                cn->adsr_env = (u16)next;
                                out = (i16)(((u32)cn->adsr_env * (u32)cn->adsr_gain) >> 16);
                            } else {
                                u16 peak = cn->adsr_gain >> 1;
                                cn->adsr_env = peak;
                                out = (i16)peak;
                                cn->adsr_phase = 1;
                            }
                            break;
                        }
                        case 1: { // Decay
                            cn->adsr_env = (u16)(((u32)cn->adsr_decay_mul * (u32)cn->adsr_env) >> 16);
                            if ((i16)cn->adsr_env <= (i16)cn->adsr_sustain_scaled) {
                                cn->adsr_env = cn->adsr_sustain_scaled;
                                cn->adsr_phase = 2;
                            }
                            out = (i16)cn->adsr_env;
                            break;
                        }
                        case 2: { // Sustain / Wait
                            u16 w = cn->adsr_wait_cnt++;
                            if (w == cn->adsr_wait_samples) {
                                cn->adsr_env = cn->adsr_sustain_scaled;
                                cn->adsr_phase = 3;
                            }
                            out = (i16)cn->adsr_env;
                            break;
                        }
                        default: { // Release
                            cn->adsr_env = (u16)(((u32)cn->adsr_release_mul * (u32)cn->adsr_env) >> 16);
                            out = (i16)cn->adsr_env;
                            break;
                        }
                    }
                    break;
                }
                case PT2_NODE_DELAY: {
                    i16 in_sig = read_input(cn, 0, stack);
                    i16 delay = read_input(cn, 1, stack);
                    if (delay < 1 || (i32)s <= (i32)delay) {
                        out = in_sig;
                    } else {
                        i16 fb = read_input(cn, 2, stack);
                        if (amiga_8bit) {
                            i8 prev8 = sample_f32_to_i8(out_buf[s - (u32)delay]);
                            out = clamp_i16((((i32)fb * (i32)prev8) >> 7) + (i32)in_sig);
                        } else {
                            i16 prev16 = sample_f32_to_i16(out_buf[s - (u32)delay]);
                            out = clamp_i16((((i32)fb * (i32)prev16) >> 15) + (i32)in_sig);
                        }
                    }
                    break;
                }
                case PT2_NODE_REVERB: {
                    i16 in_sig = read_input(cn, 0, stack);
                    i16 fb = read_input(cn, 1, stack);
                    if (!rev_buf) {
                        out = in_sig;
                        break;
                    }
                    i16* node_rev = rev_buf + (size_t)cn->rev_slot * 8 * REVERB_MAX_TAP_LEN;
                    i32 sum = 0;
                    if (amiga_8bit) {
                        i32 in8 = (i32)(i8)(in_sig >> 8);
                        for (int t = 0; t < 8; t++) {
                            i16* tap_buf = node_rev + t * REVERB_MAX_TAP_LEN;
                            u16 idx = cn->rev_idx[t];
                            i32 d = (i32)tap_buf[idx];
                            // Exact Prt2Player.bin (0xfc2-0xfd0) formula: ((d * fb) >> 16) * 2 + in8
                            i32 y = clamp_i8((((d * (i32)fb) >> 16) * 2) + in8);
                            tap_buf[idx] = (i16)y;
                            idx++;
                            if (idx >= s_reverb_tap_lens[t])
                                idx = 0;
                            cn->rev_idx[t] = idx;
                            sum += y;
                        }
                        out = (i16)((u32)sum << 5);
                    } else {
                        for (int t = 0; t < 8; t++) {
                            i16* tap_buf = node_rev + t * REVERB_MAX_TAP_LEN;
                            u16 idx = cn->rev_idx[t];
                            i32 d = (i32)tap_buf[idx];
                            i32 y = clamp_i16(((d * (i32)fb) >> 15) + (i32)in_sig);
                            tap_buf[idx] = (i16)y;
                            idx++;
                            if (idx >= s_reverb_tap_lens[t])
                                idx = 0;
                            cn->rev_idx[t] = idx;
                            sum += y;
                        }
                        out = clamp_i16(sum >> 3);
                    }
                    break;
                }
                case PT2_NODE_MIX: {
                    i16 a = read_input(cn, 0, stack);
                    i16 b = read_input(cn, 1, stack);
                    i16 mix = read_input(cn, 2, stack);
                    i16 half_diff = (i16)(((i32)b - (i32)a) >> 1);
                    i32 interp = (i32)(i16)(((i32)half_diff * (i32)mix) >> 16) * 4;
                    out = clamp_i16((i32)a + interp);
                    break;
                }
                case PT2_NODE_XOR: {
                    i16 a = read_input(cn, 0, stack);
                    i16 b = read_input(cn, 1, stack);
                    out = (i16)((u16)a ^ (u16)b);
                    break;
                }
                case PT2_NODE_BOOST: {
                    i16 a = read_input(cn, 0, stack);
                    i16 shift = read_input(cn, 1, stack);
                    out = clamp_i16((i32)((u32)(i32)a << ((u8)shift & 0x1F)));
                    break;
                }
                default:
                    out = 0;
                    break;
            }

            stack[ni] = out;
            last_out = out;
        }

        if (amiga_8bit) {
            i8 s8 = (i8)(last_out >> 8);
            out_buf[s] = (f32)s8 / 128.0f;
        } else {
            out_buf[s] = (f32)last_out / 32768.0f;
        }
    }

    free(rev_buf);

    // Generate PT2_EXTRA_OCTAVES decimated octaves (matches FUN_004467ec lines 4844-4860)
    f32* dst = out_buf + wave_len;
    u32 stride = 1;
    for (int oct = 0; oct < PT2_EXTRA_OCTAVES; oct++) {
        stride *= 2;
        for (u32 pos = 0; pos < wave_len; pos += stride) {
            *dst++ = out_buf[pos];
        }
    }
}

void pretracker_v2_wavegen_generate(PlayerState* player, PreWaveQuality quality) {
    SongState* song = player->my_song;

    for (int w = 0; w < song->num_waves; w++) {
        generate_single_wave_v2(player, w, quality);
    }
}
