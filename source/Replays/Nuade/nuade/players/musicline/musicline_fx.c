// SPDX-License-Identifier: MIT
// Musicline pattern effect handlers.

#include "musicline_internal.h"

static void pfx_num_poly(MlPlayInst* pi, MlPlayer* player, u8 cmd, u8 arg) {
    (void)pi;
    (void)cmd;
    MlChannel* chan = player->channel_buf[player->channel_num];
    const i32 old = chan->inst_num_of;
    chan->inst_num_of = ((arg & 7) % 5);
    if (old != chan->inst_num_of) {
        for (i32 i = old; i < ML_INST_SLOTS; i++) {
            chan->instrument[i].old_inst = 0;
        }
    }
}

static void pfx_reverb_size(MlPlayInst* pi, MlPlayer* player, u8 cmd, u8 arg) {
    (void)cmd;
    pi->sfx.rev_size = (u32)((i32)(player->current_tick_size * 2 * arg));
}

static void pfx_reverb_amp(MlPlayInst* pi, MlPlayer* player, u8 cmd, u8 arg) {
    (void)player;
    (void)cmd;
    pi->sfx.rev_amp = (f32)arg / 256.0f;
}

static void pfx_echo_amp(MlPlayInst* pi, MlPlayer* player, u8 cmd, u8 arg) {
    (void)player;
    (void)cmd;
    pi->sfx.echo_amp = (f32)arg / 256.0f;
}

static void pfx_reverb_on(MlPlayInst* pi, MlPlayer* player, u8 cmd, u8 arg) {
    (void)cmd;
    ml_sfx_set_reverb_len(&pi->sfx, player->current_tick_size * arg * 2);
}

static void pfx_echo_on(MlPlayInst* pi, MlPlayer* player, u8 cmd, u8 arg) {
    (void)cmd;
    ml_sfx_set_echo_len(&pi->sfx, player->current_tick_size * arg * 2);
}

static void pfx_pan(MlPlayInst* pi, MlPlayer* player, u8 cmd, u8 arg) {
    (void)player;
    (void)cmd;
    pi->sfx.pan = (f32)arg / 256.0f;
}

static void pfx_pan_size(MlPlayInst* pi, MlPlayer* player, u8 cmd, u8 arg) {
    (void)player;
    (void)cmd;
    pi->sfx.pan_size = (f32)arg / 256.0f;
}

static void pfx_pan_add(MlPlayInst* pi, MlPlayer* player, u8 cmd, u8 arg) {
    (void)player;
    (void)cmd;
    if (arg == 0) {
        pi->auto_pan = false;
        return;
    }
    pi->auto_pan = true;
    pi->pan_add = (f32)arg / 256.0f;
}

static void pfx_chord(MlPlayInst* pi, MlPlayer* player, u8 cmd, u8 arg) {
    const i32 n1 = (pi->old_note + (cmd & 0x0f)) * 32;
    const i32 n2 = (pi->old_note + (arg >> 4)) * 32;
    const i32 n3 = (pi->old_note + (arg & 0x0f)) * 32;
    if (n1 != pi->old_note * 32) {
        pi->chord_period1 = ml_inst_get_period(pi, player, (i16)n1);
    }
    if (n2 != pi->old_note * 32) {
        pi->chord_period2 = ml_inst_get_period(pi, player, (i16)n2);
    }
    if (n3 != pi->old_note * 32) {
        pi->chord_period3 = ml_inst_get_period(pi, player, (i16)n3);
    }
}

static void pfx_set_reso_counter(MlPlayInst* pi, MlPlayer* player, u8 cmd, u8 arg) {
    (void)player;
    (void)cmd;
    pi->res_data.counter = arg;
    pi->res_data.save_counter = arg;
    pi->effects[MlInstEffect_Resonance] = true;
}

static void pfx_set_reso_amp(MlPlayInst* pi, MlPlayer* player, u8 cmd, u8 arg) {
    (void)player;
    (void)cmd;
    pi->res_amp = arg;
    pi->effects[MlInstEffect_Resonance] = true;
}

static void pfx_set_filt_counter(MlPlayInst* pi, MlPlayer* player, u8 cmd, u8 arg) {
    (void)player;
    (void)cmd;
    pi->fil_data.counter = arg;
    pi->fil_data.save_counter = arg;
    pi->effects[MlInstEffect_Filter] = true;
}

static void pfx_set_special_volume(MlPlayInst* pi, MlPlayer* player, u8 cmd, u8 arg) {
    (void)player;
    (void)cmd;
    pi->special_volume = (f32)arg / 128.0f;
}

static void pfx_set_surround(MlPlayInst* pi, MlPlayer* player, u8 cmd, u8 arg) {
    (void)player;
    (void)cmd;
    pi->sfx.surround = (arg == 0) ? 0.0f : (f32)arg / 255.0f;
}

// Pitch

static void pfx_slide_up(MlPlayInst* pi, MlPlayer* player, u8 cmd, u8 arg) {
    (void)player;
    pi->pch_sld = cmd;
    pi->pch_sld_type = 0;
    if (arg != 0) {
        pi->pch_sld_spd = arg;
    }
    pi->pch_sld_to_note = 59 * 32 + 32;
}

static void pfx_slide_down(MlPlayInst* pi, MlPlayer* player, u8 cmd, u8 arg) {
    (void)player;
    pi->pch_sld = cmd;
    pi->pch_sld_type = 1;
    if (arg != 0) {
        pi->pch_sld_spd = arg;
    }
    pi->pch_sld_to_note = 0;
}

static void pfx_portamento(MlPlayInst* pi, MlPlayer* player, u8 cmd, u8 arg) {
    (void)player;
    pi->pch_sld = cmd;
    if (arg != 0) {
        pi->pch_sld_spd = arg;
    }

    const i16 nte = (i16)(pi->note + pi->pch_sld_note);

    if (pi->part_note != 0) {
        pi->pch_sld_to_note = (i16)(pi->part_note << 5);
        pi->part_note = 0;

        if (nte < pi->pch_sld_to_note) {
            pi->pch_sld_type = 0;
        } else if (nte > pi->pch_sld_to_note) {
            pi->pch_sld_type = 1;
        } else {
            pi->pch_sld_to_note = -1;
            pi->pch_sld = 0;
        }
    } else if (pi->pch_sld_to_note == -1) {
        pi->pch_sld = 0;
    }
}

static void pfx_init_instrument_portamento(MlPlayInst* pi, MlPlayer* player, u8 cmd, u8 arg) {
    (void)player;
    (void)cmd;
    (void)arg;
    pi->inst_pch_sld = 0;
}

static void pfx_pitch_up(MlPlayInst* pi, MlPlayer* player, u8 cmd, u8 arg) {
    (void)player;
    (void)cmd;
    if (arg != 0) {
        pi->pch_add = (i16)(pi->pch_add + arg);
    }
}

static void pfx_pitch_down(MlPlayInst* pi, MlPlayer* player, u8 cmd, u8 arg) {
    (void)player;
    (void)cmd;
    if (arg != 0) {
        pi->pch_add = (i16)(pi->pch_add - arg);
    }
}

static void pfx_vibrato_speed(MlPlayInst* pi, MlPlayer* player, u8 cmd, u8 arg) {
    (void)player;
    (void)cmd;
    if (arg != 0) {
        pi->vib_cmd_speed = arg;
    }
}

static void vibrato_pfx(MlPlayInst* pi, u8 cmd, u8 arg, u8 dir) {
    pi->vib = cmd;

    if (pi->part_note != 0) {
        pi->vib_dir = dir;
        pi->vib_count = 0;
        pi->vib_cmd_depth = 0;
        pi->vib_cmd_delay = 0;
        pi->vib_atk_speed = 0;
        pi->vib_atk_length = 0;
    }

    if (arg != 0) {
        pi->vib_depth = (u16)(arg << 8);
    }

    pi->vib_wave_num = pi->part_vib_wave_num;
}

static void pfx_vibrato_up(MlPlayInst* pi, MlPlayer* player, u8 cmd, u8 arg) {
    (void)player;
    vibrato_pfx(pi, cmd, arg, 1);
}

static void pfx_vibrato_down(MlPlayInst* pi, MlPlayer* player, u8 cmd, u8 arg) {
    (void)player;
    vibrato_pfx(pi, cmd, arg, 0);
}

static void pfx_vibrato_wave(MlPlayInst* pi, MlPlayer* player, u8 cmd, u8 arg) {
    (void)player;
    (void)cmd;
    if (arg <= 3) {
        pi->vib_wave_num = arg;
        pi->part_vib_wave_num = arg;
    }
}

static void pfx_set_finetune(MlPlayInst* pi, MlPlayer* player, u8 cmd, u8 arg) {
    (void)player;
    (void)cmd;
    i8 ftn = (i8)arg;
    if (ftn > 31) {
        ftn = 31;
    } else if (ftn < -31) {
        ftn = -31;
    }
    pi->fine_tune = ftn;
    pi->play |= (1 << 2);
}

// Instrument volume

static void pfx_volume(MlPlayInst* pi, MlPlayer* player, u8 cmd, u8 arg) {
    (void)player;
    pi->vol = cmd;
    pi->vol_set = (u16)(arg << 4);
}

static void pfx_volume_slide_up(MlPlayInst* pi, MlPlayer* player, u8 cmd, u8 arg) {
    (void)player;
    pi->vol_sld = cmd;
    if (arg != 0) {
        pi->vol_sld_spd = arg;
    }
}

static void pfx_volume_slide_down(MlPlayInst* pi, MlPlayer* player, u8 cmd, u8 arg) {
    (void)player;
    pi->vol_sld = cmd;
    if (arg != 0) {
        pi->vol_sld_spd = arg;
    }
}

static void pfx_volume_slide_to_vol_set(MlPlayInst* pi, MlPlayer* player, u8 cmd, u8 arg) {
    (void)player;
    (void)cmd;
    pi->vol_sld_to_vol = (i16)(arg << 4);
}

static void pfx_volume_slide_to_vol(MlPlayInst* pi, MlPlayer* player, u8 cmd, u8 arg) {
    (void)player;
    pi->vol_sld = cmd;
    if (arg != 0) {
        pi->vol_sld_spd = arg;
    }

    pi->vol_sld_vol = pi->volume1;

    if (pi->vol_sld_vol < pi->vol_sld_to_vol) {
        pi->vol_sld_type = 0;
        pi->vol_sld_to_vol_off = 0;
    } else if (pi->vol_sld_vol > pi->vol_sld_to_vol) {
        pi->vol_sld_type = 1;
        pi->vol_sld_to_vol_off = 0;
    } else {
        pi->vol_sld_to_vol_off = 1;
    }
}

static void pfx_volume_add(MlPlayInst* pi, MlPlayer* player, u8 cmd, u8 arg) {
    (void)player;
    pi->vol_add = cmd;
    if (arg != 0) {
        pi->vol_add_num = (i16)(arg << 4);
    }
}

static void pfx_volume_sub(MlPlayInst* pi, MlPlayer* player, u8 cmd, u8 arg) {
    (void)player;
    pi->vol_add = cmd;
    if (arg != 0) {
        pi->vol_add_num = (i16)(-(arg << 4));
    }
}

static void pfx_tremolo_speed(MlPlayInst* pi, MlPlayer* player, u8 cmd, u8 arg) {
    (void)player;
    (void)cmd;
    if (arg != 0) {
        pi->tre_cmd_speed = arg;
    }
}

static void tremolo_pfx(MlPlayInst* pi, u8 cmd, u8 arg, u8 dir) {
    pi->tre = cmd;

    if (pi->part_note != 0) {
        pi->tre_dir = dir;
        pi->tre_count = 0;
        pi->tre_cmd_depth = 0;
        pi->tre_cmd_delay = 0;
        pi->tre_atk_speed = 0;
        pi->tre_atk_length = 0;
    }

    if (arg != 0) {
        pi->tre_depth = (u16)(arg << 8);
    }

    pi->tre_wave_num = pi->part_tre_wave_num;
}

static void pfx_tremolo_up(MlPlayInst* pi, MlPlayer* player, u8 cmd, u8 arg) {
    (void)player;
    tremolo_pfx(pi, cmd, arg, 1);
}

static void pfx_tremolo_down(MlPlayInst* pi, MlPlayer* player, u8 cmd, u8 arg) {
    (void)player;
    tremolo_pfx(pi, cmd, arg, 0);
}

static void pfx_tremolo_wave(MlPlayInst* pi, MlPlayer* player, u8 cmd, u8 arg) {
    (void)player;
    (void)cmd;
    if (arg <= 3) {
        pi->tre_wave_num = arg;
        pi->part_tre_wave_num = arg;
    }
}

// Channel volume

static void pfx_channel_vol(MlPlayInst* pi, MlPlayer* player, u8 cmd, u8 arg) {
    (void)pi;
    (void)cmd;
    player->channel_buf[player->channel_num]->c_volume = (u16)(arg << 4);
}

static void pfx_channel_vol_slide_up(MlPlayInst* pi, MlPlayer* player, u8 cmd, u8 arg) {
    (void)pi;
    MlChannel* chan = player->channel_buf[player->channel_num];
    chan->cvol_sld = cmd;
    if (arg != 0) {
        chan->cvol_sld_spd = arg;
    }
}

static void pfx_channel_vol_slide_down(MlPlayInst* pi, MlPlayer* player, u8 cmd, u8 arg) {
    (void)pi;
    MlChannel* chan = player->channel_buf[player->channel_num];
    chan->cvol_sld = cmd;
    if (arg != 0) {
        chan->cvol_sld_spd = arg;
    }
}

static void pfx_channel_vol_slide_to_vol_set(MlPlayInst* pi, MlPlayer* player, u8 cmd, u8 arg) {
    (void)pi;
    (void)cmd;
    player->channel_buf[player->channel_num]->cvol_sld_to_vol = (i16)(arg << 4);
}

static void pfx_channel_vol_slide_to_vol(MlPlayInst* pi, MlPlayer* player, u8 cmd, u8 arg) {
    (void)pi;
    MlChannel* chan = player->channel_buf[player->channel_num];
    chan->cvol_sld = cmd;
    if (arg != 0) {
        chan->cvol_sld_spd = arg;
    }

    chan->cvol_sld_vol = chan->c_volume;

    if (chan->cvol_sld_vol < chan->cvol_sld_to_vol) {
        chan->cvol_sld_type = 0;
        chan->cvol_sld_to_vol_off = 0;
    } else if (chan->cvol_sld_vol > chan->cvol_sld_to_vol) {
        chan->cvol_sld_type = 1;
        chan->cvol_sld_to_vol_off = 0;
    } else {
        chan->cvol_sld_to_vol_off = 1;
    }
}

static void pfx_channel_vol_add(MlPlayInst* pi, MlPlayer* player, u8 cmd, u8 arg) {
    (void)pi;
    (void)cmd;
    MlChannel* chan = player->channel_buf[player->channel_num];
    if (arg != 0) {
        chan->cvol_add_num = (i16)(arg << 4);
    }
    i32 vol = chan->c_volume + chan->cvol_add_num;
    if (vol > (64 * 16)) {
        vol = 64 * 16;
    }
    chan->c_volume = (u16)vol;
}

static void pfx_channel_vol_sub(MlPlayInst* pi, MlPlayer* player, u8 cmd, u8 arg) {
    (void)pi;
    (void)cmd;
    MlChannel* chan = player->channel_buf[player->channel_num];
    if (arg != 0) {
        chan->cvol_add_num = (i16)(arg << 4);
    }
    i32 vol = chan->c_volume - chan->cvol_add_num;
    if (vol < 0) {
        vol = 0;
    }
    chan->c_volume = (u16)vol;
}

static void pfx_all_channel_vol(MlPlayInst* pi, MlPlayer* player, u8 cmd, u8 arg) {
    (void)pi;
    (void)cmd;
    const u16 vol = (u16)(arg << 4);
    for (i32 i = 0; i < player->chan_num; i++) {
        player->channel_buf[i]->c_volume = vol;
    }
}

// Master volume

static void pfx_master_vol(MlPlayInst* pi, MlPlayer* player, u8 cmd, u8 arg) {
    (void)pi;
    (void)cmd;
    player->master_vol = (u16)(arg << 4);
}

static void pfx_master_vol_slide_up(MlPlayInst* pi, MlPlayer* player, u8 cmd, u8 arg) {
    (void)player;
    pi->mvol_sld = cmd;
    if (arg != 0) {
        pi->mvol_sld_spd = arg;
    }
}

static void pfx_master_vol_slide_down(MlPlayInst* pi, MlPlayer* player, u8 cmd, u8 arg) {
    (void)player;
    pi->mvol_sld = cmd;
    if (arg != 0) {
        pi->mvol_sld_spd = arg;
    }
}

static void pfx_master_vol_slide_to_vol_set(MlPlayInst* pi, MlPlayer* player, u8 cmd, u8 arg) {
    (void)player;
    (void)cmd;
    pi->mvol_sld_to_vol = (i16)(arg << 4);
}

static void pfx_master_vol_slide_to_vol(MlPlayInst* pi, MlPlayer* player, u8 cmd, u8 arg) {
    (void)player;
    pi->mvol_sld = cmd;
    if (arg != 0) {
        pi->mvol_sld_spd = arg;
    }

    // Replicates the original ASM bug (Mline116.asm:2724): compares cmd * 4 instead of master_vol.
    pi->mvol_sld_vol = (u16)(cmd * 4);

    if (pi->mvol_sld_vol < pi->mvol_sld_to_vol) {
        pi->mvol_sld_type = 0;
        pi->mvol_sld_to_vol_off = 0;
    } else if (pi->mvol_sld_vol > pi->mvol_sld_to_vol) {
        pi->mvol_sld_type = 1;
        pi->mvol_sld_to_vol_off = 0;
    } else {
        pi->mvol_sld_to_vol_off = 1;
    }
}

static void pfx_master_vol_add(MlPlayInst* pi, MlPlayer* player, u8 cmd, u8 arg) {
    (void)cmd;
    if (arg != 0) {
        pi->mvol_add_num = (i16)(arg << 4);
    }
    i32 vol = player->master_vol + pi->mvol_add_num;
    if (vol > (64 * 16)) {
        vol = 64 * 16;
    }
    player->master_vol = (u16)vol;
}

static void pfx_master_vol_sub(MlPlayInst* pi, MlPlayer* player, u8 cmd, u8 arg) {
    (void)cmd;
    if (arg != 0) {
        pi->mvol_add_num = (i16)(arg << 4);
    }
    i32 vol = player->master_vol - pi->mvol_add_num;
    if (vol < 0) {
        vol = 0;
    }
    player->master_vol = (u16)vol;
}

// Other

static void pfx_speed_part(MlPlayInst* pi, MlPlayer* player, u8 cmd, u8 arg) {
    (void)pi;
    (void)cmd;
    if (arg != 0) {
        u8 spd = (arg > 0x1f) ? 0x1f : arg;
        MlChannel* chan = player->channel_buf[player->channel_num];
        chan->spd_part = 1;
        chan->spd = spd;
        if (chan->grv == 0 || chan->part_grv == 0) {
            chan->spd_cnt = spd;
        }
    }
}

static void pfx_groove_part(MlPlayInst* pi, MlPlayer* player, u8 cmd, u8 arg) {
    (void)pi;
    (void)cmd;
    if (arg != 0) {
        u8 grv = (arg > 0x1f) ? 0x1f : arg;
        MlChannel* chan = player->channel_buf[player->channel_num];
        chan->grv_part = 1;
        chan->grv = grv;
        if (chan->grv == 0 || chan->part_grv != 0) {
            chan->spd_cnt = grv;
        }
    }
}

static void pfx_speed_all(MlPlayInst* pi, MlPlayer* player, u8 cmd, u8 arg) {
    (void)pi;
    (void)cmd;
    if (arg == 0) {
        return;
    }
    if (arg < 0x20) {
        player->tune_spd = arg;
        const i32 current_ch = (i32)player->channel_num;
        for (i32 i = 0; i < player->chan_num; i++) {
            MlChannel* chan2 = player->channel_buf[i];
            if (i <= current_ch) {
                if (chan2->spd_part == 0) {
                    chan2->spd = arg;
                    if (chan2->grv == 0 || chan2->part_grv == 0) {
                        chan2->spd_cnt = arg;
                    }
                }
            } else {
                chan2->spd = arg;
            }
        }
    } else {
        player->tune_tmp = arg;
    }
}

static void pfx_groove_all(MlPlayInst* pi, MlPlayer* player, u8 cmd, u8 arg) {
    (void)pi;
    (void)cmd;
    if (arg == 0) {
        return;
    }
    const u8 grv = (u8)(arg & 0x1f);
    player->tune_grv = grv;
    const i32 current_ch = (i32)player->channel_num;
    for (i32 i = 0; i < player->chan_num; i++) {
        MlChannel* chan2 = player->channel_buf[i];
        if (i <= current_ch) {
            if (chan2->grv_part == 0) {
                chan2->grv = grv;
                if (chan2->grv != 0 && chan2->part_grv == 0) {
                    chan2->spd_cnt = grv;
                }
            }
        } else {
            chan2->grv = grv;
        }
    }
}

static void pfx_arpeggio_list(MlPlayInst* pi, MlPlayer* player, u8 cmd, u8 arg) {
    (void)player;
    (void)cmd;
    pi->arp |= (1 << 2);
    pi->arp_tab = arg;
}

static void pfx_arpeggio_list_one_step(MlPlayInst* pi, MlPlayer* player, u8 cmd, u8 arg) {
    (void)player;
    (void)cmd;
    pi->arp |= 0x14;
    pi->arp_tab = arg;
}

static void pfx_hold_sustain(MlPlayInst* pi, MlPlayer* player, u8 cmd, u8 arg) {
    (void)player;
    (void)cmd;
    pi->effects[MlInstEffect_HoldSustain] = true;
    pi->effects_par1 &= (u8) ~(1 << ML_BIT_ADSR_HOLD_SUSTAIN);
    if (arg != 0) {
        pi->effects_par1 |= (1 << ML_BIT_ADSR_HOLD_SUSTAIN);
    }
}

static void pfx_filter(MlPlayInst* pi, MlPlayer* player, u8 cmd, u8 arg) {
    (void)pi;
    (void)cmd;
    player->led_filter = (arg != 0);
}

static void pfx_sample_offset(MlPlayInst* pi, MlPlayer* player, u8 cmd, u8 arg) {
    (void)player;
    pi->smp_ofs = cmd;
    if (arg != 0) {
        pi->smpl_ofs = arg;
    }
}

static void pfx_restart_no_volume(MlPlayInst* pi, MlPlayer* player, u8 cmd, u8 arg) {
    (void)player;
    (void)cmd;
    (void)arg;
    if (pi->part_inst == 0) {
        pi->restart = 1;
    }
}

static void pfx_wave_sample(MlPlayInst* pi, MlPlayer* player, u8 cmd, u8 arg) {
    (void)cmd;
    if (arg != 0) {
        MlSmpl* smpl = player->smpl_list[arg];
        if (smpl != nullptr) {
            pi->ws_ptr = smpl;
            pi->arp |= (1 << 3);
        }
    }
}

static void pfx_init_instrument(MlPlayInst* pi, MlPlayer* player, u8 cmd, u8 arg) {
    (void)player;
    (void)cmd;
    (void)arg;
    pi->pha_init = 0;
    pi->res_init = 0;
    pi->fil_init = 0;
    pi->tra_init = 0;
    pi->mix_init = 0;
    pi->loo_init = 0;
}

// ProTracker pitch / volume

static void pfx_pt_slide_up(MlPlayInst* pi, MlPlayer* player, u8 cmd, u8 arg) {
    (void)player;
    pi->pt_pch_sld = cmd;
    pi->pt_pch_sld_type = 0;
    if (arg != 0) {
        pi->pt_pch_sld_spd = arg;
    }
    pi->pt_pch_sld_to_note = 106;
}

static void pfx_pt_slide_down(MlPlayInst* pi, MlPlayer* player, u8 cmd, u8 arg) {
    (void)player;
    pi->pt_pch_sld = cmd;
    pi->pt_pch_sld_type = 1;
    if (arg != 0) {
        pi->pt_pch_sld_spd = arg;
    }
    pi->pt_pch_sld_to_note = 3591;
}

static void pfx_pt_portamento(MlPlayInst* pi, MlPlayer* player, u8 cmd, u8 arg) {
    pi->pch_sld = MlFx_Portamento;
    pi->pt_pch_sld = cmd;
    if (arg != 0) {
        pi->pt_pch_sld_spd2 = arg;
    }

    u16 per = (u16)(ml_inst_get_period(pi, player, pi->note) + pi->pt_pch_sld_note);

    if (pi->part_note != 0) {
        pi->pt_pch_sld_to_note = (i16)ml_inst_get_period(pi, player, (i16)(pi->part_note << 5));
        pi->part_note = 0;

        if (per > pi->pt_pch_sld_to_note) {
            pi->pt_pch_sld_type = 0;
        } else if (per < pi->pt_pch_sld_to_note) {
            pi->pt_pch_sld_type = 1;
        } else {
            pi->pt_pch_sld_to_note = -1;
            pi->pt_pch_sld = 0;
            pi->pch_sld = 0;
        }
    } else if (pi->pt_pch_sld_to_note == -1) {
        pi->pt_pch_sld = 0;
        pi->pch_sld = 0;
    }
}

static void pfx_pt_fine_slide_up(MlPlayInst* pi, MlPlayer* player, u8 cmd, u8 arg) {
    (void)player;
    (void)cmd;
    if (arg != 0) {
        pi->pt_pch_add = (i16)(pi->pt_pch_add - (arg & 0x0f));
    }
}

static void pfx_pt_fine_slide_down(MlPlayInst* pi, MlPlayer* player, u8 cmd, u8 arg) {
    (void)player;
    (void)cmd;
    if (arg != 0) {
        pi->pt_pch_add = (i16)(pi->pt_pch_add + (arg & 0x0f));
    }
}

static void pfx_pt_tremolo(MlPlayInst* pi, MlPlayer* player, u8 cmd, u8 arg) {
    (void)player;
    pi->tre = cmd;
    if (arg != 0) {
        if ((arg & 0x0f) != 0) {
            pi->pt_tre_cmd = (u8)((pi->pt_tre_cmd & 0xf0) | (arg & 0x0f));
        }
        if ((arg & 0xf0) != 0) {
            pi->pt_tre_cmd = (u8)((pi->pt_tre_cmd & 0x0f) | (arg & 0xf0));
        }
    }
}

static void pfx_pt_tremolo_wave(MlPlayInst* pi, MlPlayer* player, u8 cmd, u8 arg) {
    (void)player;
    (void)cmd;
    pi->pt_tre_wave = (u8)(arg & 0x0f);
}

static void pfx_pt_vibrato(MlPlayInst* pi, MlPlayer* player, u8 cmd, u8 arg) {
    (void)player;
    pi->vib = cmd;
    if (arg != 0) {
        if ((arg & 0x0f) != 0) {
            pi->pt_vib_cmd = (u8)((pi->pt_vib_cmd & 0xf0) | (arg & 0x0f));
        }
        if ((arg & 0xf0) != 0) {
            pi->pt_vib_cmd = (u8)((pi->pt_vib_cmd & 0x0f) | (arg & 0xf0));
        }
    }
}

static void pfx_pt_vibrato_wave(MlPlayInst* pi, MlPlayer* player, u8 cmd, u8 arg) {
    (void)player;
    (void)cmd;
    pi->pt_vib_wave = (u8)(arg & 0x0f);
}

void ml_inst_play_fx(MlPlayInst* pi, MlPlayer* player, u8 cmd, u8 arg) {
    switch (cmd) {
        case MlFx_SlideUp:
            pfx_slide_up(pi, player, cmd, arg);
            break;
        case MlFx_SlideDown:
            pfx_slide_down(pi, player, cmd, arg);
            break;
        case MlFx_Portamento:
            pfx_portamento(pi, player, cmd, arg);
            break;
        case MlFx_InitInstrumentPortamento:
            pfx_init_instrument_portamento(pi, player, cmd, arg);
            break;
        case MlFx_PitchUp:
            pfx_pitch_up(pi, player, cmd, arg);
            break;
        case MlFx_PitchDown:
            pfx_pitch_down(pi, player, cmd, arg);
            break;
        case MlFx_VibratoSpeed:
            pfx_vibrato_speed(pi, player, cmd, arg);
            break;
        case MlFx_VibratoUp:
            pfx_vibrato_up(pi, player, cmd, arg);
            break;
        case MlFx_VibratoDown:
            pfx_vibrato_down(pi, player, cmd, arg);
            break;
        case MlFx_VibratoWave:
            pfx_vibrato_wave(pi, player, cmd, arg);
            break;
        case MlFx_SetFinetune:
            pfx_set_finetune(pi, player, cmd, arg);
            break;
        case MlFx_Volume:
            pfx_volume(pi, player, cmd, arg);
            break;
        case MlFx_VolumeSlideUp:
            pfx_volume_slide_up(pi, player, cmd, arg);
            break;
        case MlFx_VolumeSlideDown:
            pfx_volume_slide_down(pi, player, cmd, arg);
            break;
        case MlFx_VolumeSlideToVolSet:
            pfx_volume_slide_to_vol_set(pi, player, cmd, arg);
            break;
        case MlFx_VolumeSlideToVol:
            pfx_volume_slide_to_vol(pi, player, cmd, arg);
            break;
        case MlFx_VolumeAdd:
            pfx_volume_add(pi, player, cmd, arg);
            break;
        case MlFx_VolumeSub:
            pfx_volume_sub(pi, player, cmd, arg);
            break;
        case MlFx_TremoloSpeed:
            pfx_tremolo_speed(pi, player, cmd, arg);
            break;
        case MlFx_TremoloUp:
            pfx_tremolo_up(pi, player, cmd, arg);
            break;
        case MlFx_TremoloDown:
            pfx_tremolo_down(pi, player, cmd, arg);
            break;
        case MlFx_TremoloWave:
            pfx_tremolo_wave(pi, player, cmd, arg);
            break;
        case MlFx_SetSurround:
            pfx_set_surround(pi, player, cmd, arg);
            break;
        case MlFx_SpecialVolume:
            pfx_set_special_volume(pi, player, cmd, arg);
            break;
        case MlFx_ChannelVol:
            pfx_channel_vol(pi, player, cmd, arg);
            break;
        case MlFx_ChannelVolSlideUp:
            pfx_channel_vol_slide_up(pi, player, cmd, arg);
            break;
        case MlFx_ChannelVolSlideDown:
            pfx_channel_vol_slide_down(pi, player, cmd, arg);
            break;
        case MlFx_ChannelVolSlideToVolSet:
            pfx_channel_vol_slide_to_vol_set(pi, player, cmd, arg);
            break;
        case MlFx_ChannelVolSlideToVol:
            pfx_channel_vol_slide_to_vol(pi, player, cmd, arg);
            break;
        case MlFx_ChannelVolAdd:
            pfx_channel_vol_add(pi, player, cmd, arg);
            break;
        case MlFx_ChannelVolSub:
            pfx_channel_vol_sub(pi, player, cmd, arg);
            break;
        case MlFx_AllChannelVol:
            pfx_all_channel_vol(pi, player, cmd, arg);
            break;
        case MlFx_MasterVol:
            pfx_master_vol(pi, player, cmd, arg);
            break;
        case MlFx_MasterVolSlideUp:
            pfx_master_vol_slide_up(pi, player, cmd, arg);
            break;
        case MlFx_MasterVolSlideDown:
            pfx_master_vol_slide_down(pi, player, cmd, arg);
            break;
        case MlFx_MasterVolSlideToVolSet:
            pfx_master_vol_slide_to_vol_set(pi, player, cmd, arg);
            break;
        case MlFx_MasterVolSlideToVol:
            pfx_master_vol_slide_to_vol(pi, player, cmd, arg);
            break;
        case MlFx_MasterVolAdd:
            pfx_master_vol_add(pi, player, cmd, arg);
            break;
        case MlFx_MasterVolSub:
            pfx_master_vol_sub(pi, player, cmd, arg);
            break;
        case MlFx_SpeedPart:
            pfx_speed_part(pi, player, cmd, arg);
            break;
        case MlFx_GroovePart:
            pfx_groove_part(pi, player, cmd, arg);
            break;
        case MlFx_SpeedAll:
            pfx_speed_all(pi, player, cmd, arg);
            break;
        case MlFx_GrooveAll:
            pfx_groove_all(pi, player, cmd, arg);
            break;
        case MlFx_ArpeggioList:
            pfx_arpeggio_list(pi, player, cmd, arg);
            break;
        case MlFx_ArpeggioListOneStep:
            pfx_arpeggio_list_one_step(pi, player, cmd, arg);
            break;
        case MlFx_HoldSustain:
            pfx_hold_sustain(pi, player, cmd, arg);
            break;
        case MlFx_Filter:
            pfx_filter(pi, player, cmd, arg);
            break;
        case MlFx_SampleOffset:
            pfx_sample_offset(pi, player, cmd, arg);
            break;
        case MlFx_RestartNoVolume:
            pfx_restart_no_volume(pi, player, cmd, arg);
            break;
        case MlFx_WaveSample:
            pfx_wave_sample(pi, player, cmd, arg);
            break;
        case MlFx_InitInstrument:
            pfx_init_instrument(pi, player, cmd, arg);
            break;
        case MlFx_PtSlideUp:
            pfx_pt_slide_up(pi, player, cmd, arg);
            break;
        case MlFx_PtSlideDown:
            pfx_pt_slide_down(pi, player, cmd, arg);
            break;
        case MlFx_PtPortamento:
            pfx_pt_portamento(pi, player, cmd, arg);
            break;
        case MlFx_PtFineSlideUp:
            pfx_pt_fine_slide_up(pi, player, cmd, arg);
            break;
        case MlFx_PtFineSlideDown:
            pfx_pt_fine_slide_down(pi, player, cmd, arg);
            break;
        case MlFx_PtVolSlideUp:
            pfx_volume_slide_up(pi, player, cmd, arg);
            break;
        case MlFx_PtVolSlideDown:
            pfx_volume_slide_down(pi, player, cmd, arg);
            break;
        case MlFx_PtTremolo:
            pfx_pt_tremolo(pi, player, cmd, arg);
            break;
        case MlFx_PtTremoloWave:
            pfx_pt_tremolo_wave(pi, player, cmd, arg);
            break;
        case MlFx_PtVibrato:
            pfx_pt_vibrato(pi, player, cmd, arg);
            break;
        case MlFx_PtVibratoWave:
            pfx_pt_vibrato_wave(pi, player, cmd, arg);
            break;
        case MlFx_ReverbOn:
            pfx_reverb_on(pi, player, cmd, arg);
            break;
        case MlFx_ReverbAmp:
            pfx_reverb_amp(pi, player, cmd, arg);
            break;
        case MlFx_ReverbSize:
            pfx_reverb_size(pi, player, cmd, arg);
            break;
        case MlFx_Pan:
            pfx_pan(pi, player, cmd, arg);
            break;
        case MlFx_PanAdd:
            pfx_pan_add(pi, player, cmd, arg);
            break;
        case MlFx_PanSize:
            pfx_pan_size(pi, player, cmd, arg);
            break;
        case MlFx_EchoOn:
            pfx_echo_on(pi, player, cmd, arg);
            break;
        case MlFx_EchoAmp:
            pfx_echo_amp(pi, player, cmd, arg);
            break;
        case MlFx_NumPoly:
            pfx_num_poly(pi, player, cmd, arg);
            break;
        case MlFx_SetResoCounter:
            pfx_set_reso_counter(pi, player, cmd, arg);
            break;
        case MlFx_SetResoAmp:
            pfx_set_reso_amp(pi, player, cmd, arg);
            break;
        case MlFx_SetFiltCounter:
            pfx_set_filt_counter(pi, player, cmd, arg);
            break;
        default:
            if (cmd >= MlFx_Chord && cmd <= MlFx_Chord + 15) {
                pfx_chord(pi, player, cmd, arg);
            }
            break;
    }
}
