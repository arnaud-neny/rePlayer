// SPDX-License-Identifier: MIT
// Musicline 8-channel software mixer.

#include "musicline_internal.h"

static i32 soft_mix_tick_len(const MlPlayer* player) {
    i32 len = (i32)player->current_tick_size;
    if (len <= 0) {
        return 1;
    }
    if (len > ML_SOFT_MIX_MAX) {
        return ML_SOFT_MIX_MAX;
    }
    return len;
}

void ml_soft_mix_resample(MlPlayer* player, i32 ch, bool add) {
    const i32 mix_len = soft_mix_tick_len(player);
    MlChannel* chan = player->channel_buf[ch];
    const i32 idx = ch * 16 + chan->inst_num * 4;
    const MlSfx* sfx = player->p_channel[idx];

    const i32 pair = ch % 4;
    f32* dest = player->soft_mix_buf[pair][player->double_buf];
    f32* vdest = player->voice_soft_buf[ch][player->double_buf];
    MlSoftMixChan* state = &player->soft_mix_chan[ch];
    f32* waveform = state->mix_ws_ptr;

    if (waveform == nullptr || sfx->period == 0 || state->ended) {
        if (!add) {
            memset(dest, 0, (size_t)mix_len * sizeof(f32));
            memset(vdest, 0, (size_t)mix_len * sizeof(f32));
        }
        return;
    }

    const i32 vol = player->p_mix_chord[ch]->volume_int;
    const u16 period = sfx->period;
    const u32 period_value = (u32)(3546900.0 * 32768.0 / (f64)player->output_rate);
    const u32 full_quotient = period_value / period;
    const u16 quotient = (full_quotient > 0xffffu) ? 0u : (u16)full_quotient;
    const u32 step = (u32)quotient * 2u;
    const u16 int_step = (u16)(step >> 16);
    const u16 frac_step = (u16)(step & 0xffffu);

    u32 pos = state->pos;
    u16 frac_acc = state->frac_acc;
    u32 wave_len = state->mix_ws_len;
    MlPlayInst* pi = ml_channel_playing_inst(chan);

    for (i32 i = 0; i < mix_len; i++) {
        if (pos >= wave_len) {
            if (pi->ws_rep_length > 1) {
                state->mix_ws_ptr = pi->ws_rep_pointer;
                state->mix_ws_len = (u32)pi->ws_rep_length << 1;
                waveform = state->mix_ws_ptr;
                wave_len = state->mix_ws_len;
                pos = 0;
                frac_acc = 0;
            } else {
                state->ended = true;
                if (!add) {
                    memset(dest + i, 0, (size_t)(mix_len - i) * sizeof(f32));
                    memset(vdest + i, 0, (size_t)(mix_len - i) * sizeof(f32));
                }
                break;
            }
        }

        const f32 scaled = waveform[pos] * (f32)vol / 64.0f;
        if (add) {
            dest[i] += scaled;
            vdest[i] += scaled;
        } else {
            dest[i] = scaled;
            vdest[i] = scaled;
        }

        const u16 old_frac = frac_acc;
        frac_acc = (u16)(frac_acc + frac_step);
        const u32 carry = (frac_acc < old_frac) ? 1u : 0u;
        pos += int_step + carry;
    }

    state->pos = pos;
    state->frac_acc = frac_acc;
}

void ml_soft_mix_finalize(MlPlayer* player, i32 size) {
    if (size <= 0) {
        return;
    }
    if (size > ML_SOFT_MIX_MAX) {
        size = ML_SOFT_MIX_MAX;
    }

    for (i32 pair = 0; pair < 4; pair++) {
        f32* dest = player->p_mix_chord[pair]->mix_buf;
        const f32* src = player->soft_mix_buf[pair][player->double_buf ^ 1];
        for (i32 i = 0; i < size; i++) {
            dest[i] = src[i] * (64.0f / 128.0f);
        }
    }
    const i32 vlen = size < player->max_output_tick ? size : player->max_output_tick;
    for (i32 ch = 0; ch < player->chan_num && ch < ML_MAX_CHANNELS; ch++) {
        if (player->voice_temp[ch] == nullptr) {
            continue;
        }
        const f32* vsrc = player->voice_soft_buf[ch][player->double_buf ^ 1];
        for (i32 i = 0; i < vlen; i++) {
            // Match ml_soft_mix_finalize (64/128) and save_float_data (0.5f).
            player->voice_temp[ch][i] = vsrc[i] * (64.0f / 128.0f) * 0.5f;
        }
    }
}
