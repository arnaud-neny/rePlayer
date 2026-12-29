// SPDX-License-Identifier: MIT
// Musicline real-time waveform DSP effects (Phase, Mix, Transform, Filter, Resonance).

#include "musicline_internal.h"

// Strict-C11 helpers for the 68k 8-bit integer DSP path (player->hq_mode == false).
// Waveform buffers remain f32* carrying exact k/128 values so buffers stay shared and hq_mode can toggle live.

static inline i8 ml_to_i8(i32 bits) {
    const i32 byte = bits & 0xff;
    return (i8)((byte >= 128) ? (byte - 256) : byte);
}

static inline i16 ml_to_i16(u32 bits) {
    bits &= 0xffffu;
    return (i16)((bits >= 0x8000u) ? ((i32)bits - 0x10000) : (i32)bits);
}

static inline i8 ml_f32_to_i8(f32 value) {
    return ml_to_i8((i32)floorf(value * 128.0f));
}

static inline f32 ml_i8_to_f32(i8 value) {
    return (f32)value / 128.0f;
}

// Well-defined arithmetic right shift matching 68k `asr` (rounds toward -infinity).
static inline i32 ml_asr_i32(i32 value, u32 shift) {
    if (shift == 0 || value >= 0) {
        return (shift == 0) ? value : (value >> shift);
    }
    const u32 mag = (u32)(-(i64)value);
    const u32 q = (mag + ((1u << shift) - 1u)) >> shift;
    return -(i32)q;
}

static u16 ml_step_effect_counter(MlPlayInst* pi, MlPlayer* player, MlCounter* count, u8 par, u8 step_bit, u8 init_bit,
                                  i32 delta, i32 min_val, i32 max_val, bool oneway) {
    const bool stepping = (par & (1 << step_bit)) != 0;
    const bool reset_on_step = (par & (1 << init_bit)) != 0;

    if (!stepping || pi->part_note != 0) {
        count->save_counter = count->counter;
    }

    if (!stepping || reset_on_step || pi->part_note != 0) {
        if (oneway) {
            ml_inst_one_way_counter(pi, player, count);
        } else {
            ml_inst_counter(pi, player, count);
        }
    }

    const u16 cnt = count->save_counter;
    if (stepping) {
        if (count->delay != 0) {
            count->delay -= 1;
        } else {
            i32 next = (i32)count->save_counter + delta;
            if (next < min_val) {
                next = min_val;
            } else if (next > max_val) {
                next = max_val;
            }
            count->save_counter = (u16)next;
        }
    }
    return cnt;
}

typedef struct {
    u16 min_len; // strictly greater than (0 = fallback)
    u16 offset;
    u8 shift;
    const u8* sizer_tab;
    u32 sizer_size;
    const u16* sizer_off;
} MlWaveSizeSpec;

static const MlWaveSizeSpec* ml_wave_size_spec(u16 len) {
    static const MlWaveSizeSpec k_specs[5] = {
        { 128, 0, 1, ml_sizer_table_256, (u32)sizeof(ml_sizer_table_256), ml_sizer_offset_256 },
        { 64, 256, 2, ml_sizer_table_128, (u32)sizeof(ml_sizer_table_128), ml_sizer_offset_128 },
        { 32, 256 + 128, 3, ml_sizer_table_64, (u32)sizeof(ml_sizer_table_64), ml_sizer_offset_64 },
        { 16, 256 + 128 + 64, 4, ml_sizer_table_32, (u32)sizeof(ml_sizer_table_32), ml_sizer_offset_32 },
        { 0, 256 + 128 + 64 + 32, 5, ml_sizer_table_16, (u32)sizeof(ml_sizer_table_16), ml_sizer_offset_16 },
    };
    for (i32 i = 0; i < 4; i++) {
        if (len > k_specs[i].min_len) {
            return &k_specs[i];
        }
    }
    return &k_specs[4];
}

typedef struct {
    i32 phase_weight;
    i32 seq_weight;
    u32 shift;
    f32 scale;
    bool wrap_fill; // Mline116.asm: only Phase_Med rewinds the sizer pointer every fill pass
} MlPhaseBlendSpec;

static inline f32 ml_phase_blend(f32 phase_val, f32 seq_val, const MlPhaseBlendSpec* spec, bool hq) {
    if (hq) {
        return ((f32)spec->phase_weight * phase_val + (f32)spec->seq_weight * seq_val) * spec->scale;
    }
    const i32 sum = spec->phase_weight * (i32)ml_f32_to_i8(phase_val) + spec->seq_weight * (i32)ml_f32_to_i8(seq_val);
    return ml_i8_to_f32(ml_to_i8(ml_asr_i32(sum, spec->shift)));
}

static inline i16 ml_filter_step_i16(i16 oldsmp, i16 fil, i16 term, i16 damp, u32 out_shift, i8* out_byte,
                                     i16* next_fil) {
    fil = ml_to_i16((u32)(i32)fil + (u32)(i32)term);
    oldsmp = ml_to_i16((u32)(i32)oldsmp + (u32)(i32)fil);
    *out_byte = ml_to_i8(ml_asr_i32((i32)oldsmp, out_shift));
    const u32 damp_prod = (u32)((i32)fil * (i32)damp) << 1; // muls d2,d3; add.l d3,d3
    *next_fil = ml_to_i16(damp_prod >> 16);                 // swap d3
    return oldsmp;
}

static inline f32 ml_filter_step_f32(f32 oldsmp, f32 fil, f32 term, f32 damp, f32 scale, f32* out_sample,
                                     f32* next_fil) {
    fil = ml_wrap_asm_word(fil + term);
    oldsmp = ml_wrap_asm_word(oldsmp + fil);
    *out_sample = ml_wrap_asm_byte(oldsmp * scale);
    *next_fil = fil * damp;
    return oldsmp;
}

static inline i16 ml_filter_damp_i16(u16 coeff, bool damp_unsigned) {
    if (damp_unsigned) {
        return ml_to_i16(((u32)(u16)(0x8000u - coeff) * 0xe666u) >> 16);
    }
    const i16 d2_s = ml_to_i16(0x8000u - coeff);
    return ml_to_i16((u32)((i32)d2_s * -0x1000) >> 16);
}

void ml_inst_phase_play(MlPlayInst* pi, MlPlayer* player) {
    static const MlPhaseBlendSpec k_blend_specs[3] = {
        { 3, 1, 2, 0.25f, false }, // Phase_High (Mline116.asm:13217-13268)
        { 1, 1, 1, 0.5f, true },   // Phase_Med  (Mline116.asm:13270-13314)
        { 1, 3, 2, 0.25f, false }, // Phase_Low  (Mline116.asm:13316-13367)
    };

    if (!pi->effects[MlInstEffect_Phase]) {
        return;
    }

    const u16 len = (u16)(pi->ws_rep_length << 1);
    u16 cnt = ml_step_effect_counter(pi, player, &pi->pha_data, pi->effects_par1, ML_BIT_PHASE_STEP, ML_BIT_PHASE_INIT,
                                     -(i32)(i8)pi->pha_spd, 2, 512, false);
    const MlWaveSizeSpec* ws = ml_wave_size_spec(len);
    cnt = (u16)((cnt + ((1u << ws->shift) - 1u)) >> ws->shift);

    f32* ssamp = pi->ws_rep_pointer;
    f32* dsamp = pi->pha_wave_buffer;
    pi->ws_rep_pointer = dsamp;
    if (!player->play) {
        return;
    }

    if (pi->effects[MlInstEffect_Loop] || pi->wave_or_sample != 0) {
        pi->ws_pointer = dsamp;
    }
    if ((player->play_bits & (1 << 1)) != 0) {
        return;
    }

    if (cnt >= len || cnt == 0) {
        for (i32 i = 0; i < len; i++) {
            dsamp[i] = ssamp[i];
        }
        return;
    }

    const u8* sizertab = ws->sizer_tab + ws->sizer_off[cnt - 1];
    const i32 sizer_avail = (i32)(ws->sizer_size - ws->sizer_off[cnt - 1]);
    const bool do_fill = (pi->effects_par1 & (1 << ML_BIT_PHASE_FILL)) != 0;

    if (pi->pha_type < 1 || pi->pha_type > 3) { // Phase_Quick
        u8 idx = 0;
        i32 i;
        for (i = 0; i < cnt; i++) {
            idx = sizertab[i];
            dsamp[i] = ssamp[idx];
        }
        if (!do_fill) {
            const f32 last_val = ssamp[idx];
            for (; i < len; i++) {
                dsamp[i] = last_val;
            }
        } else {
            for (; i < len; i++) {
                dsamp[i] = dsamp[i - cnt];
            }
        }
        return;
    }

    const MlPhaseBlendSpec* spec = &k_blend_specs[pi->pha_type - 1];
    const bool hq = player->hq_mode;
    u8 idx = 0;
    i32 i;
    for (i = 0; i < cnt; i++) {
        idx = sizertab[i];
        dsamp[i] = ml_phase_blend(ssamp[idx], ssamp[i], spec, hq);
    }
    if (!do_fill) {
        const f32 last_phase = ssamp[idx];
        for (; i < len; i++) {
            dsamp[i] = ml_phase_blend(last_phase, ssamp[i], spec, hq);
        }
    } else if (spec->wrap_fill) {
        i32 sizer_j = 0;
        for (; i < len; i++) {
            idx = sizertab[sizer_j];
            dsamp[i] = ml_phase_blend(ssamp[idx], ssamp[i], spec, hq);
            sizer_j++;
            if (sizer_j >= cnt) {
                sizer_j = 0;
            }
        }
    } else {
        for (i32 k = 0; i < len; i++, k++) {
            idx = sizertab[k < sizer_avail ? k : sizer_avail - 1];
            dsamp[i] = ml_phase_blend(ssamp[idx], ssamp[i], spec, hq);
        }
    }
}

void ml_inst_mix_play(MlPlayInst* pi, MlPlayer* player) {
    if (!pi->effects[MlInstEffect_Mix]) {
        return;
    }

    const u16 len = (u16)(pi->ws_rep_length << 1);
    const bool oneway = (pi->effects_par2 & (1 << ML_BIT_MIX_COUNTER)) != 0;
    u16 cnt = ml_step_effect_counter(pi, player, &pi->mix_data, pi->effects_par2, ML_BIT_MIX_STEP, ML_BIT_MIX_INIT,
                                     (i32)(i8)pi->mix_spd, 0, 510, oneway);
    const MlWaveSizeSpec* ws = ml_wave_size_spec(len);
    cnt >>= ws->shift;

    f32* ssamp1 = pi->ws_rep_pointer;
    f32* ssamp2 = pi->mix_wave_buffer;
    if ((pi->effects_par2 & (1 << ML_BIT_MIX_BUFF)) == 0) {
        ssamp2 = ssamp1;
        if (pi->mix_wave_num != 0) {
            MlSmpl* smpl = player->smpl_list[pi->mix_wave_num];
            if (smpl != nullptr && smpl->f_rep_pointer != nullptr) {
                ssamp2 = smpl->f_rep_pointer + ws->offset;
            }
        }
    }

    f32* dsamp = pi->mix_wave_buffer;
    pi->ws_rep_pointer = dsamp;
    if (pi->wave_or_sample != 0) {
        pi->ws_pointer = dsamp;
    }
    if (!player->play || (player->play_bits & (1 << 1)) != 0) {
        return;
    }

    const bool boost = (pi->mix_res_fil_boost & (1 << 2)) != 0;
    const f32 scale = boost ? 1.0f : 0.5f;
    const u32 shift = boost ? 0u : 1u;
    const bool hq = player->hq_mode;

    for (i32 i = 0; i < len; i++) {
        const i32 s2_idx = (i < len - cnt) ? (cnt + i) : (i - (len - cnt));
        if (hq) {
            dsamp[i] = ml_wrap_asm_byte((ssamp1[i] + ssamp2[s2_idx]) * scale);
        } else {
            const i32 sum = (i32)ml_f32_to_i8(ssamp1[i]) + (i32)ml_f32_to_i8(ssamp2[s2_idx]);
            dsamp[i] = ml_i8_to_f32(ml_to_i8(ml_asr_i32(sum, shift)));
        }
    }
}

void ml_inst_transform_play(MlPlayInst* pi, MlPlayer* player) {
    if (!pi->effects[MlInstEffect_Transform]) {
        return;
    }

    const u16 len = (u16)(pi->ws_rep_length << 1);
    const MlWaveSizeSpec* ws = ml_wave_size_spec(len);
    u16 cnt = ml_step_effect_counter(pi, player, &pi->tra_data, pi->effects_par1, ML_BIT_TRANSFORM_STEP,
                                     ML_BIT_TRANSFORM_INIT, (i32)(i8)pi->tra_spd, 0, 510, false);

    cnt >>= 1;
    u16 tra = 0;
    for (i32 i = 0; i < 5; i++) {
        if (cnt <= 256) {
            break;
        }
        cnt = (u16)(cnt - 256);
        tra += 1;
    }

    if (tra >= 5 || pi->tra_ws_ptrs[tra] == 0) {
        return;
    }

    f32* ssamp1 = pi->ws_rep_pointer;
    if (tra != 0) {
        MlSmpl* smpl1 = player->smpl_list[pi->tra_ws_ptrs[tra]];
        if (smpl1 == nullptr || smpl1->f_rep_pointer == nullptr) {
            return;
        }
        ssamp1 = smpl1->f_rep_pointer + ws->offset;
    }
    if (!player->play || pi->tra_ws_ptrs[tra + 1] == 0) {
        return;
    }

    MlSmpl* smpl2 = player->smpl_list[pi->tra_ws_ptrs[tra + 1]];
    if (smpl2 == nullptr || smpl2->f_rep_pointer == nullptr) {
        return;
    }
    f32* ssamp2 = smpl2->f_rep_pointer + ws->offset;
    f32* dsamp = pi->tra_wave_buffer;

    if ((player->play_bits & (1 << 1)) == 0) {
        if (player->hq_mode) {
            const f32 t = (f32)cnt / 256.0f;
            for (i32 i = 0; i < len; i++) {
                dsamp[i] = ssamp1[i] + (ssamp2[i] - ssamp1[i]) * t;
            }
        } else {
            for (i32 i = 0; i < len; i++) {
                const i16 s1 = ml_f32_to_i8(ssamp1[i]);
                const i16 s2 = ml_f32_to_i8(ssamp2[i]);
                const i32 prod = (i32)ml_to_i16((u32)(i32)s2 - (u32)(i32)s1) * (i32)(i16)cnt;
                const i16 step = (i16)ml_asr_i32(prod, 8);
                dsamp[i] = ml_i8_to_f32(ml_to_i8((i32)s1 + (i32)step));
            }
        }
    }

    pi->ws_rep_pointer = dsamp;
    if (pi->effects[MlInstEffect_Loop] || pi->wave_or_sample != 0) {
        pi->ws_pointer = dsamp;
    }
}

typedef struct {
    const u16* table;
    i32 input_shift;
    f32 input_scale;
    u32 init_shift;
    bool damp_unsigned;
} MlFilterSpec;

void ml_inst_filter_play(MlPlayInst* pi, MlPlayer* player) {
    static const MlFilterSpec k_filter_specs[2] = {
        { ml_filter_list, 128, 1.0f, 0u, false },   // Normal filter
        { ml_res_filter_list, 64, 0.5f, 1u, true }, // Resonance filter
    };

    if (!pi->effects[MlInstEffect_Filter]) {
        return;
    }

    u16 cnt = ml_step_effect_counter(pi, player, &pi->fil_data, pi->effects_par1, ML_BIT_FILTER_STEP,
                                     ML_BIT_FILTER_INIT, (i32)(i8)pi->fil_spd, 0, 510, false);

    f32* ssamp = pi->ws_rep_pointer;
    f32* dsamp = pi->fil_wave_buffer;
    pi->ws_rep_pointer = dsamp;
    if (pi->effects[MlInstEffect_Loop] || pi->wave_or_sample != 0) {
        pi->ws_pointer = dsamp;
    }
    if (!player->play || (player->play_bits & (1 << 1)) != 0) {
        return;
    }

    const i32 len = pi->ws_rep_length << 1;
    const MlFilterSpec* spec = &k_filter_specs[pi->fil_type != 0 ? 1 : 0];
    cnt &= 0xfffeu;
    const u16 coeff = spec->table[cnt >> 1];
    const i16 damp_i16 = ml_filter_damp_i16(coeff, spec->damp_unsigned);

    if (!player->hq_mode) {
        const u32 out_shift = (pi->mix_res_fil_boost & 1) ? 6u : 7u;
        const u16 coeff_half = (u16)(coeff >> 1);
        i16 oldsmp;
        if (pi->fil_last_init != 0) {
            pi->fil_last_init = 0;
            oldsmp = (i16)(ml_asr_i32((i32)ml_f32_to_i8(ssamp[len - 1]), spec->init_shift) * 128);
        } else {
            oldsmp = (i16)((i32)ml_f32_to_i8(pi->fil_last_sample) * 128);
        }

        i16 fil = 0;
        i8 out_byte = 0;
        for (i32 i = 0; i < len; i++) {
            const i16 input = (i16)((i32)ml_f32_to_i8(ssamp[i]) * spec->input_shift);
            const i16 diff = ml_to_i16((u32)(i32)input - (u32)(i32)oldsmp);
            const u32 prod = (u32)((i32)diff * (i32)coeff_half) << 2;
            const i16 term = ml_to_i16(prod >> 16);
            oldsmp = ml_filter_step_i16(oldsmp, fil, term, damp_i16, out_shift, &out_byte, &fil);
            dsamp[i] = ml_i8_to_f32(out_byte);
        }
        pi->fil_last_sample = ml_i8_to_f32(out_byte);
        return;
    }

    f32 oldsmp_f;
    if (pi->fil_last_init != 0) {
        pi->fil_last_init = 0;
        oldsmp_f = ssamp[len - 1] * spec->input_scale;
    } else {
        oldsmp_f = pi->fil_last_sample;
    }

    const f32 coeff_f = (f32)coeff / 32768.0f;
    const f32 damp_f = (f32)damp_i16 * 2.0f / 65536.0f;
    const f32 scale = (pi->mix_res_fil_boost & 1) ? 2.0f : 1.0f;
    f32 fil_f = 0.0f;

    for (i32 i = 0; i < len; i++) {
        const f32 diff = ml_wrap_asm_word(ssamp[i] * spec->input_scale - oldsmp_f);
        oldsmp_f = ml_filter_step_f32(oldsmp_f, fil_f, diff * coeff_f, damp_f, scale, &dsamp[i], &fil_f);
    }
    pi->fil_last_sample = ml_save_asm_byte_state(oldsmp_f * scale);
}

void ml_inst_resonance_play(MlPlayInst* pi, MlPlayer* player) {
    if (!pi->effects[MlInstEffect_Resonance]) {
        return;
    }

    u32 cnt = ml_step_effect_counter(pi, player, &pi->res_data, pi->effects_par2, ML_BIT_RESONANCE_STEP,
                                     ML_BIT_RESONANCE_INIT, (i32)(i8)pi->res_spd, 0, 510, false);

    f32* ssamp = pi->ws_rep_pointer;
    f32* dsamp = pi->res_wave_buffer;
    pi->ws_rep_pointer = dsamp;
    if (pi->effects[MlInstEffect_Loop] || pi->wave_or_sample != 0) {
        pi->ws_pointer = dsamp;
    }
    if (!player->play || (player->play_bits & (1 << 1)) != 0) {
        return;
    }

    const u16 len = (u16)(pi->ws_rep_length << 1);
    cnt >>= 1;
    const i16 damp_i16 = ml_filter_damp_i16(ml_res_amp_list[pi->res_amp], true);

    if (!player->hq_mode) {
        i16 oldsmp;
        if (pi->res_last_init != 0) {
            pi->res_last_init = 0;
            oldsmp = (i16)(ml_asr_i32((i32)ml_f32_to_i8(ssamp[len - 1]), 2) * 128);
        } else {
            oldsmp = (i16)((i32)ml_f32_to_i8(pi->res_last_sample) * 128);
        }

        const i32 res = (i32)ml_resonance_list[cnt];
        const u32 out_shift = (pi->mix_res_fil_boost & (1 << 1)) ? 6u : 7u;
        i16 fil = 0;
        i8 out_byte = 0;

        for (i32 i = 0; i < len; i++) {
            const i16 input = (i16)((i32)ml_f32_to_i8(ssamp[i]) * 32);
            const i16 diff = ml_to_i16((u32)(i32)input - (u32)(i32)oldsmp);
            const i32 dividend = (i32)diff * 128;
            const i32 quotient = dividend / res;
            const i16 term = (quotient >= -32768 && quotient <= 32767) ? (i16)quotient : ml_to_i16((u32)dividend);
            oldsmp = ml_filter_step_i16(oldsmp, fil, term, damp_i16, out_shift, &out_byte, &fil);
            dsamp[i] = ml_i8_to_f32(out_byte);
        }

        pi->reso_sinus = 0.0f;
        pi->res_last_sample = ml_i8_to_f32(out_byte);
        return;
    }

    f32 oldsmp_f;
    if (pi->res_last_init != 0) {
        pi->res_last_init = 0;
        oldsmp_f = ssamp[len - 1] * 0.25f;
    } else {
        oldsmp_f = pi->res_last_sample;
    }

    const f32 res_f = (f32)ml_resonance_list[cnt];
    const f32 amp_f = (f32)damp_i16 * 2.0f / 65536.0f;
    const f32 scale = (pi->mix_res_fil_boost & (1 << 1)) ? 2.0f : 1.0f;
    f32 fil_f = 0.0f;

    for (i32 i = 0; i < len; i++) {
        const f32 diff = ml_wrap_asm_word(ssamp[i] * 0.25f - oldsmp_f);
        const f32 dividend = diff * 128.0f;
        const f32 quotient = dividend / res_f;
        const f32 term = ml_fits_asm_word(quotient) ? quotient : ml_wrap_asm_word(dividend);
        oldsmp_f = ml_filter_step_f32(oldsmp_f, fil_f, term, amp_f, scale, &dsamp[i], &fil_f);
    }

    pi->reso_sinus = 0.0f;
    pi->res_last_sample = ml_save_asm_byte_state(oldsmp_f * scale);
}
