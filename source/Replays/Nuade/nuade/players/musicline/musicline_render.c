// SPDX-License-Identifier: MIT
// Musicline per-tick instrument effect pipeline, period calculation, and DMA trigger.

#include "musicline_internal.h"

void ml_inst_sync_mix_chord(MlPlayInst* pi, MlPlayer* player) {
    MlSfx* p_s = player->p_mix_chord[player->channel_num];
    pi->sfx.surround_buf = p_s->surround_buf;
    pi->sfx.surround_buf_samples = p_s->surround_buf_samples;
    const bool saved_owns_surround_buf = p_s->owns_surround_buf;
    pi->sfx.echo = p_s->echo;
    pi->sfx.size = p_s->size;

    const f32 saved_pan = p_s->pan;
    const bool pattern_pan_used = (pi->sfx.pan != 0.5f);

    f32* saved_mix_buf = p_s->mix_buf;
    const bool saved_owns_mix_buf = p_s->owns_mix_buf;
    const i32 saved_mix_buf_samples = p_s->mix_buf_samples;
    const i32 saved_mix_buf_channels = p_s->mix_buf_channels;
    const f32 saved_stereo_sep = p_s->stereo_sep;

    ml_sfx_copy_values(p_s, &pi->sfx);

    p_s->mix_buf = saved_mix_buf;
    p_s->owns_mix_buf = saved_owns_mix_buf;
    p_s->mix_buf_samples = saved_mix_buf_samples;
    p_s->mix_buf_channels = saved_mix_buf_channels;
    p_s->owns_surround_buf = saved_owns_surround_buf;
    p_s->stereo_sep = saved_stereo_sep;
    if (!pattern_pan_used) {
        p_s->pan = saved_pan;
    }
}

void ml_inst_play_effects(MlPlayInst* pi, MlPlayer* player) {
    pi->ws_rep_pointer = pi->ws_rep_ptr_org;
    ml_inst_pan(pi, player);
    ml_inst_sync_mix_chord(pi, player);

    if ((pi->play & (1 << 0)) == 0) {
        ml_inst_slide_vol(pi, player);
        ml_inst_slide_master_vol(pi, player);
        ml_inst_slide_arp_vol(pi, player);
        ml_inst_slide_note(pi, player);
        ml_inst_slide_arp_note(pi, player);
        ml_inst_arpeggio_play(pi, player);
        ml_inst_vibrato_play(pi, player);
        ml_inst_tremolo_play(pi, player);
    }

    ml_inst_per_calc(pi);
    ml_inst_adsr_play(pi, player);
    ml_inst_move_loop(pi, player);
    ml_inst_transform_play(pi, player);
    ml_inst_phase_play(pi, player);
    ml_inst_mix_play(pi, player);
    ml_inst_resonance_play(pi, player);
    ml_inst_filter_play(pi, player);

    pi->effect_modified_waveform = (pi->ws_rep_pointer != pi->ws_rep_ptr_org);
}

void ml_inst_play_dma_and_mix(MlPlayInst* pi, MlPlayer* player) {
    ml_inst_sync_mix_chord(pi, player);

    if (player->play) {
        pi->sfx_ptr->octave = 1;
        player->p_mix_chord[player->channel_num]->octave = 1;

        ml_inst_play_dma(pi, player);

        if (pi->effect_modified_waveform) {
            pi->vu_ws_pointer = pi->ws_rep_pointer;
            pi->vu_ws_rep_pointer = pi->ws_rep_pointer;
            pi->vu_ws_length = (u32)pi->ws_rep_length << 1;
            pi->vu_ws_rep_length = (u32)pi->ws_rep_length << 1;
        }

        ml_module_update_channel(player);
    }

    if ((pi->play & (1 << 0)) == 0 && pi->effects[MlInstEffect_Loop]) {
        pi->ws_rep_length = (u16)pi->loo_length;
    }

    if (pi->arp_wait == 0) {
        pi->part_note = 0;
    }

    if (player->play_mode == 0) {
        const u32 ch = player->channel_num;
        MlSfx* src = player->p_mix_chord[ch];
        if (src->mix && src->mix_buf != nullptr && player->voice_temp[ch] != nullptr) {
            i32 n = (i32)player->current_tick_size;
            if (n > player->max_output_tick) {
                n = player->max_output_tick;
            }
            if (n > src->mix_buf_samples) {
                n = src->mix_buf_samples;
            }
            for (i32 i = 0; i < n; i++) {
                // ml_sfx_mix preserves L+R = sample; save_float_data scales the stereo mix by 0.5f.
                player->voice_temp[ch][i] += src->mix_buf[i] * 0.5f;
            }
        }
        player->p_mix_chan->song_speed = player->current_tick_size;
        ml_sfx_mix(src, player->p_mix_chan);
    }

    ml_sfx_copy_values(&pi->sfx, player->p_mix_chord[player->channel_num]);
    ml_inst_loop_vu_pointers(pi);
    pi->play &= 1;
}

void ml_inst_loop_vu_pointers(MlPlayInst* pi) {
    if ((pi->play & (1 << 0)) != 0 || !pi->effects[MlInstEffect_Loop]) {
        return;
    }

    f32* base = pi->effect_modified_waveform ? pi->ws_rep_pointer : pi->loo_ws_pointer;
    const u32 loop_start = (u32)(pi->ws_rep_pointer - base);
    const u32 loop_len = pi->loo_length << 1;

    pi->vu_ws_pointer = base;
    pi->vu_ws_length = loop_start + loop_len;
    pi->vu_ws_rep_pointer = pi->ws_rep_pointer;
    pi->vu_ws_rep_length = loop_len;
}

void ml_inst_play_dma(MlPlayInst* pi, MlPlayer* player) {
    MlChannel* chan = player->channel_buf[player->channel_num];
    pi->play_bit0_was_set = (pi->play & (1 << 0)) != 0;

    if ((pi->play & (1 << 0)) != 0) {
        pi->play &= (u8) ~(1 << 0);

        pi->vu_ws_pointer = pi->ws_pointer;
        pi->vu_ws_length = (u32)pi->ws_length << 1;

        if (pi->wave_or_sample < 6) {
            pi->vu_ws_rep_pointer = pi->ws_rep_pointer;
            pi->vu_ws_rep_length = (u32)pi->ws_rep_length << 1;
        }
    }

    pi->vu_period = pi->period2;
    const i32 i = (i32)player->channel_num * 16 + chan->inst_num * 4;
    const i32 j = (i32)player->channel_num;
    const f32 pal_clock = 3546895.0f;

    if (pi->vu_period != 0) {
        player->p_channel[i]->pitch = pal_clock / (f32)pi->vu_period;
        player->p_channel[i]->period = pi->vu_period;
    } else {
        player->p_channel[i]->pitch = 1.0f;
        player->p_channel[i]->period = 0;
    }

    if (pi->chord_period1 != 0) {
        player->p_channel[i + 1]->pitch = pal_clock / (f32)pi->chord_period1;
        player->p_channel[i + 1]->period = pi->chord_period1;
    } else {
        player->p_channel[i + 1]->pitch = 1.0f;
        player->p_channel[i + 1]->period = 0;
    }
    if (pi->chord_period2 != 0) {
        player->p_channel[i + 2]->pitch = pal_clock / (f32)pi->chord_period2;
        player->p_channel[i + 2]->period = pi->chord_period2;
    } else {
        player->p_channel[i + 2]->pitch = 1.0f;
        player->p_channel[i + 2]->period = 0;
    }
    if (pi->chord_period3 != 0) {
        player->p_channel[i + 3]->pitch = pal_clock / (f32)pi->chord_period3;
        player->p_channel[i + 3]->period = pi->chord_period3;
    } else {
        player->p_channel[i + 3]->pitch = 1.0f;
        player->p_channel[i + 3]->period = 0;
    }

    if (chan->channel_off == 0) {
        const u16 vol = (u16)((((u32)pi->volume3 * (u32)chan->c_volume) >> 10) * (u32)player->master_vol >> 14);
        pi->vu_volume = vol;
        const f32 final_vol = (f32)pi->vu_volume * pi->special_volume;
        player->p_mix_chord[j]->volume = final_vol;
        player->p_mix_chord[j]->volume_int = (vol > 63) ? 63 : vol;
    } else {
        player->p_mix_chord[j]->volume = 0.0f;
        player->p_mix_chord[j]->volume_int = 0;
    }
}

void ml_inst_per_calc(MlPlayInst* pi) {
    i16 nte = pi->note;
    nte = (i16)(nte + pi->vib_note + pi->pch_sld_note + pi->arp_pch_sld_note + pi->semi_tone + pi->fine_tune
                + pi->pch_add);

    if ((pi->arp & (1 << 5)) == 0 && pi->transpose != 0) {
        nte = (i16)(nte + pi->transpose);
    }

    if (nte < -32) {
        nte = -32;
    } else if (nte > (5 * 12 * 32)) {
        nte = 5 * 12 * 32;
    }

    i16 per = (i16)ml_pal_pitch(nte);
    per = (i16)(per + pi->pt_pch_sld_note + pi->pt_vib_note + pi->pt_pch_add);

    if (per < 106) {
        per = 106;
    } else if (per > 3591) {
        per = 3591;
    }

    pi->period1 = (u16)per;
    pi->period2 = (u16)per;
}
