// SPDX-License-Identifier: MIT
// Musicline instrument playback, delta depacker, envelopes, and modulation.

#include "musicline_internal.h"

u32 ml_smpl_delta_depacker(const u8* source, i8 command, f32* dest, u32 size, u32 srclen) {
    u32 length = 0;
    bool exhausted = false;

    while (size != 0) {
        if (length >= srclen) {
            break;
        }
        length++;
        i8 delta = (i8)*source++;

        if (delta != command) {
            size--;
            *dest++ = (f32)delta / 128.0f;
        } else {
            if (length >= srclen) {
                break;
            }
            length++;
            delta = (i8)*source++;

            if (length >= srclen) {
                break;
            }
            length++;
            u16 count = *source++;

            if (length >= srclen) {
                break;
            }
            length++;
            count = (u16)((count << 8) | *source++);

            size--;
            *dest++ = (f32)delta / 128.0f;

            while (count != 0) {
                if (length >= srclen) {
                    exhausted = true;
                    break;
                }
                length++;
                u8 crunch = *source++;

                delta = (i8)(delta + (((crunch >> 4) & 0x07) - ((crunch >> 4) & 0x08)));
                if (size != 0) {
                    size--;
                } else {
                    break;
                }
                *dest++ = (f32)delta / 128.0f;

                count--;
                if (count == 0) {
                    break;
                }

                delta = (i8)(delta + ((crunch & 0x07) - (crunch & 0x08)));
                if (size != 0) {
                    size--;
                } else {
                    break;
                }
                *dest++ = (f32)delta / 128.0f;

                count--;
            }

            if (exhausted) {
                break;
            }
        }
    }

    return length;
}

void ml_inst_init(MlPlayInst* pi) {
    const size_t state_size = offsetof(MlPlayInst, sfx);
    memset(pi, 0, state_size);
    ml_sfx_reset(&pi->sfx);
    pi->sfx.pan = 0.5f;
}

static bool is_deferred_fx(u8 cmd) {
    return cmd >= MlFx_ReverbOn && cmd <= MlFx_SetFiltCounter;
}

void ml_inst_check(MlPlayInst* pi, MlPlayer* player) {
    u8 ins = pi->part_inst;
    if (ins != 0) {
        MlInst* inst = player->inst_list[ins];
        if (inst != nullptr) {
            pi->inst_ptr = inst;
            if (pi->old_inst != ins) {
                pi->arp = 0;
                pi->inst_pch_sld = 0;
                pi->old_inst = ins;
            }
        }
    }

    player->channel_buf[player->channel_num]->cvol_sld = 0;

    ml_inst_init_part_fx(pi);
    ml_inst_play_part_fx(pi, player);
    ml_inst_play_arpg(pi, player);
    ml_inst_play(pi, player);
    ml_inst_play_special_fx(pi, player);
}

void ml_inst_init_part_fx(MlPlayInst* pi) {
    pi->play |= (1 << 1);
    pi->vol = 0;
    pi->sfx.pan = 0.5f;
    pi->effects[MlInstEffect_HoldSustain] = false;
    pi->vib = 0;
    pi->vib_note = 0;
    pi->pt_vib_note = 0;
    pi->tre = 0;
    pi->vol_add = 0;
    pi->vol_sld = 0;
    pi->mvol_sld = 0;
    pi->pch_sld = 0;
    pi->pt_pch_sld = 0;
    pi->smp_ofs = 0;
    pi->restart = 0;
    pi->arp &= 0xf5;

    if ((pi->arp & (1 << 4)) != 0) {
        pi->arp = 0;
        pi->arp_vol_sld = 0;
        pi->arp_pch_sld = 0;
        pi->arp_pch_sld_note = 0;
    }

    if (pi->part_note != 0) {
        pi->pch_sld_to_note = -1;
        pi->pt_pch_sld_to_note = -1;
        pi->old_note = pi->part_note;
    }
}

void ml_inst_play_part_fx(MlPlayInst* pi, MlPlayer* player) {
    for (i32 i = 0; i < 5; i++) {
        const u8 cmd = (u8)(pi->part_effects[i] >> 8);
        if (!is_deferred_fx(cmd)) {
            ml_inst_play_fx(pi, player, cmd, (u8)(pi->part_effects[i] & 0xff));
        }
    }
}

void ml_inst_play_special_fx(MlPlayInst* pi, MlPlayer* player) {
    for (i32 i = 0; i < 5; i++) {
        const u8 cmd = (u8)(pi->part_effects[i] >> 8);
        if (is_deferred_fx(cmd)) {
            ml_inst_play_fx(pi, player, cmd, (u8)(pi->part_effects[i] & 0xff));
        }
    }
}

void ml_inst_fix_wave_length(MlPlayInst* pi, const MlSmpl* wave, u16 length, u8 type) {
    f32* samp = wave->f_pointer;
    u16 offset = 0;
    u16 max_length = wave->length;

    if (wave->octave_slices != 0) {
        switch (type) {
            case 0:
            case 1:
                offset = 480;
                length >>= 4;
                max_length = 8;
                break;
            case 2:
                offset = 448;
                length >>= 3;
                max_length = 16;
                break;
            case 3:
                offset = 384;
                length >>= 2;
                max_length = 32;
                break;
            case 4:
                offset = 256;
                length >>= 1;
                max_length = 64;
                break;
            default:
                max_length = 128;
                break;
        }
    }

    if (length > max_length) {
        length = max_length;
    }

    pi->ws_pointer = samp + offset;
    pi->ws_rep_pointer = samp + offset;
    pi->ws_rep_ptr_org = samp + offset;
    pi->ws_length = length;
    pi->ws_rep_length = length;
}

void ml_inst_play(MlPlayInst* pi, MlPlayer* player) {
    if ((pi->arp_wait & (1 << 0)) != 0) {
        return;
    }

    MlInst* inst = pi->inst_ptr;
    if (inst == nullptr) {
        return;
    }

    MlSmpl* smpl = &inst->smpl;
    u8 type = 0;
    bool skip_to_playnote = false;
    bool skip_to_getvol = false;

    if ((pi->restart & 3) != 0) {
        pi->ws_number = inst->smpl.number;
        type = inst->smpl.type;
    } else if (pi->part_inst == 0) {
        skip_to_playnote = true;
    } else if (pi->pch_sld == MlFx_Portamento) {
        skip_to_getvol = true;
    } else if (pi->part_note == 0) {
        skip_to_getvol = true;
    } else if ((pi->arp & (1 << 3)) == 0) {
        pi->ws_number = inst->smpl.number;
        type = inst->smpl.type;
    } else if (pi->ws_ptr != nullptr) {
        smpl = pi->ws_ptr;
        type = (smpl->type != 0) ? inst->smpl.type : smpl->type;
    } else {
        return;
    }

    f32* samp = smpl->f_pointer;
    if (!skip_to_playnote && !skip_to_getvol) {
        if (samp == nullptr) {
            return;
        }

        if (inst->transpose == 0) {
            pi->transpose = 0;
        }

        u8 bits = inst->tra.env_tra_pha_fil_bits;
        if (pi->effects[MlInstEffect_HoldSustain]) {
            bits &= 0xfe;
            bits |= pi->effects_par1 & 0x01;
        }

        pi->effects_par1 = bits;
        pi->effects_par2 = inst->mix.res_loo_bits;

        for (i32 i = 0; i < MlInstEffect_Count; i++) {
            pi->effects[i] = inst->effects[i];
        }

        pi->wave_or_sample = type;

        if (pi->wave_or_sample != 0) {
            ml_inst_fix_wave_length(pi, smpl, inst->smpl.length, pi->wave_or_sample);
        } else {
            u16 len = smpl->length;
            if (pi->smp_ofs != 0) {
                if ((u32)(pi->smpl_ofs << 7) < len) {
                    len = (u16)(len - (pi->smpl_ofs << 7));
                    samp += (pi->smpl_ofs << 8);
                } else {
                    len = 1;
                }
            }

            pi->ws_pointer = samp;
            pi->ws_length = len;

            samp = smpl->f_rep_pointer;
            len = smpl->rep_length;

            if ((pi->arp & (1 << 3)) != 0) {
                if (len == 0) {
                    samp = ml_zero_sample;
                    len = 1;
                }
            } else {
                if (!inst->effects[MlInstEffect_WsLoop]) {
                    samp = ml_zero_sample;
                    len = 1;
                }
            }

            pi->ws_rep_pointer = samp;
            pi->ws_rep_ptr_org = samp;
            pi->ws_rep_length = len;
        }

        pi->restart &= 7;
        if (pi->restart == 0) {
            skip_to_getvol = true;
        }
    }

    if (skip_to_getvol) {
        pi->volume1 = (u16)(inst->volume << 4);
    }

    i16 vol = (pi->vol == 0) ? (i16)pi->volume1 : (i16)pi->vol_set;
    if (pi->vol_add != 0) {
        vol = (i16)(vol + pi->vol_add_num);
        if (vol < 0) {
            vol = 0;
        } else if (vol > (64 * 16)) {
            vol = 64 * 16;
        }
    }

    pi->volume1 = (u16)vol;
    pi->volume2 = (u16)vol;
    pi->volume3 = (u16)vol;

    if (pi->pch_sld != MlFx_Portamento) {
        if (inst->slide_speed != 0 && pi->part_note != 0) {
            pi->pch_sld_spd = inst->slide_speed;
            pi->pch_sld_to_note = (i16)(pi->part_note << 5);
            pi->pch_sld_type = ((pi->note + pi->pch_sld_note) <= pi->pch_sld_to_note) ? 0 : 1;

            if (pi->inst_pch_sld != 0) {
                ml_inst_start(pi, player, inst);
                return;
            }
            pi->inst_pch_sld = MlFx_Portamento;
        }

        if ((pi->arp & (1 << 1)) != 0) {
            pi->arp &= (u8) ~(1 << 1);
        } else {
            if (pi->part_note != 0) {
                pi->note = (i16)(pi->part_note << 5);
                pi->arp_vol_sld = 0;
                pi->arp_pch_sld = 0;
                pi->arp_pch_sld_note = 0;
            } else {
                return;
            }
        }

        pi->semi_tone = (i16)((u16)smpl->semi_tone << 5);
        if ((pi->play & (1 << 2)) == 0) {
            pi->fine_tune = smpl->fine_tune;
        }

        pi->pt_pch_sld_note = 0;
        pi->pch_sld_note = 0;
        pi->pt_vib_note = 0;
        pi->pt_tre_pos = 0;
        pi->pt_vib_pos = 0;
        pi->vib_note = 0;
        pi->pt_pch_add = 0;
        pi->pch_add = 0;

        if (pi->part_inst != 0 || (pi->restart & 3) != 0) {
            ml_inst_start(pi, player, inst);
        }
    }
}

void ml_inst_start(MlPlayInst* pi, MlPlayer* player, MlInst* inst) {
    if (pi->pch_sld == MlFx_Portamento || (pi->arp_wait & (1 << 0)) != 0) {
        return;
    }

    pi->play |= (1 << 0);

    // vibrato
    if (pi->vib == 0 && pi->effects[MlInstEffect_Vibrato]) {
        pi->vib_count = 0;
        pi->vib_cmd_depth = 0;
        pi->vib_cmd_speed = inst->vib.speed;
        pi->vib_cmd_delay = inst->vib.delay;
        pi->vib_atk_speed = inst->vib.atk_spd;
        pi->vib_atk_length = inst->vib.attack;
        pi->vib_depth = inst->vib.depth;
        pi->vib_wave_num = inst->vib.wave_num;
        pi->vib_dir = inst->vib.dir;
    }

    // tremolo
    if (pi->tre == 0 && pi->effects[MlInstEffect_Tremolo]) {
        pi->tre_count = 0;
        pi->tre_cmd_depth = 0;
        pi->tre_cmd_speed = inst->tre.speed;
        pi->tre_cmd_delay = inst->tre.delay;
        pi->tre_atk_speed = inst->tre.atk_spd;
        pi->tre_atk_length = inst->tre.attack;
        pi->tre_depth = inst->tre.depth;
        pi->tre_wave_num = inst->tre.wave_num;
        pi->tre_dir = inst->tre.dir;
    }

    // adsr
    if (pi->effects[MlInstEffect_Adsr]) {
        pi->adsr_volume = 0;
        pi->adsr_data = inst->env;
    }

    // phasing
    if (pi->effects[MlInstEffect_Phase]) {
        u8 ins;
        pi->pha_type = inst->pha.type;

        if ((pi->effects_par1 & (1 << ML_BIT_PHASE_STEP)) == 0) {
            pi->pha_data.step = 0;
            pi->pha_data.turns = (i16)inst->pha.turns;
            if ((pi->effects_par1 & (1 << ML_BIT_PHASE_INIT)) == 0) {
                ins = 0xff;
                pi->pha_init = 0;
            } else {
                ins = pi->pha_init;
                pi->pha_init = pi->part_inst;
            }
        } else {
            pi->pha_data.step = 1;
            pi->pha_spd = (i16)inst->pha.turns;
            pi->pha_data.turns = 0;
            ins = pi->pha_init;
            pi->pha_init = pi->part_inst;
        }

        if (pi->pha_init != ins) {
            pi->pha_data.counter = inst->pha.start;
            pi->pha_data.speed = (i16)inst->pha.speed;
            pi->pha_data.repeat = inst->pha.repeat;
            pi->pha_data.repeat_end = inst->pha.rep_end;
            if (pi->pha_data.counter > pi->pha_data.repeat) {
                pi->pha_data.speed = (i16)-pi->pha_data.speed;
            }
        }
        pi->pha_data.delay = inst->pha.delay;
    }

    // resonance
    pi->mix_res_fil_boost = inst->res.mix_res_fil_boost;

    if (pi->effects[MlInstEffect_Resonance]) {
        u8 ins;
        pi->res_amp = inst->res.amp;

        if ((pi->effects_par2 & (1 << ML_BIT_RESONANCE_STEP)) == 0) {
            pi->res_data.step = 0;
            pi->res_data.turns = (i16)inst->res.turns;
            if ((pi->effects_par2 & (1 << ML_BIT_RESONANCE_INIT)) == 0) {
                ins = 0xff;
                pi->res_init = 0;
            } else {
                ins = pi->res_init;
                pi->res_init = pi->part_inst;
            }
        } else {
            pi->res_data.step = 1;
            pi->res_spd = (i16)inst->res.turns;
            pi->res_data.turns = 0;
            ins = pi->res_init;
            pi->res_init = pi->part_inst;
        }

        if (pi->res_init != ins) {
            pi->res_last_init = 1;
            pi->res_data.counter = inst->res.start;
            pi->res_data.speed = (i16)inst->res.speed;
            pi->res_data.repeat = inst->res.repeat;
            pi->res_data.repeat_end = inst->res.rep_end;
            if (pi->res_data.counter > pi->res_data.repeat) {
                pi->res_data.speed = (i16)-pi->res_data.speed;
            }
        }
        pi->res_data.delay = inst->res.delay;
    }

    // filtering
    if (pi->effects[MlInstEffect_Filter]) {
        u8 ins;
        pi->fil_type = inst->fil.type;

        if ((pi->effects_par1 & (1 << ML_BIT_FILTER_STEP)) == 0) {
            pi->fil_data.step = 0;
            pi->fil_data.turns = (i16)inst->fil.turns;
            if ((pi->effects_par1 & (1 << ML_BIT_FILTER_INIT)) == 0) {
                ins = 0xff;
                pi->fil_init = 0;
            } else {
                ins = pi->fil_init;
                pi->fil_init = pi->part_inst;
            }
        } else {
            pi->fil_data.step = 1;
            pi->fil_spd = (i16)inst->fil.turns;
            pi->fil_data.turns = 0;
            ins = pi->fil_init;
            pi->fil_init = pi->part_inst;
        }

        if (pi->fil_init != ins) {
            pi->fil_last_init = 1;
            pi->fil_data.counter = inst->fil.start;
            pi->fil_data.speed = (i16)inst->fil.speed;
            pi->fil_data.repeat = inst->fil.repeat;
            pi->fil_data.repeat_end = inst->fil.rep_end;
            if (pi->fil_data.counter > pi->fil_data.repeat) {
                pi->fil_data.speed = (i16)-pi->fil_data.speed;
            }
        }
        pi->fil_data.delay = inst->fil.delay;
    }

    // mix
    if (pi->effects[MlInstEffect_Mix]) {
        u8 ins;
        pi->mix_wave_num = inst->mix.wave_num;

        if ((pi->effects_par2 & (1 << ML_BIT_MIX_STEP)) == 0) {
            pi->mix_data.step = 0;
            pi->mix_data.turns = (i16)inst->mix.turns;
            if ((pi->effects_par2 & (1 << ML_BIT_MIX_INIT)) == 0) {
                ins = 0xff;
                pi->mix_init = 0;
            } else {
                ins = pi->mix_init;
                pi->mix_init = pi->part_inst;
            }
        } else {
            pi->mix_data.step = 1;
            pi->mix_spd = (i16)inst->mix.turns;
            pi->mix_data.turns = 0;
            ins = pi->mix_init;
            pi->mix_init = pi->part_inst;
        }

        if (pi->mix_init != ins) {
            pi->mix_data.counter = inst->mix.start;
            pi->mix_data.speed = (i16)inst->mix.speed;
            pi->mix_data.repeat = inst->mix.repeat;
            pi->mix_data.repeat_end = inst->mix.rep_end;
            if (pi->mix_data.counter > pi->mix_data.repeat) {
                pi->mix_data.speed = (i16)-pi->mix_data.speed;
            }
        }
        pi->mix_data.delay = inst->mix.delay;
    }

    // transform
    if (pi->effects[MlInstEffect_Transform]) {
        u8 ins;
        pi->tra_ws_ptrs[0] = inst->smpl.number;
        pi->tra_ws_ptrs[1] = inst->tra.wave_nums[0];
        pi->tra_ws_ptrs[2] = inst->tra.wave_nums[1];
        pi->tra_ws_ptrs[3] = inst->tra.wave_nums[2];
        pi->tra_ws_ptrs[4] = inst->tra.wave_nums[3];
        pi->tra_ws_ptrs[5] = inst->tra.wave_nums[4];

        if ((pi->effects_par1 & (1 << ML_BIT_TRANSFORM_STEP)) == 0) {
            pi->tra_data.step = 0;
            pi->tra_data.turns = (i16)inst->tra.turns;
            if ((pi->effects_par1 & (1 << ML_BIT_TRANSFORM_INIT)) == 0) {
                ins = 0xff;
                pi->tra_init = 0;
            } else {
                ins = pi->tra_init;
                pi->tra_init = pi->part_inst;
            }
        } else {
            pi->tra_data.step = 1;
            pi->tra_spd = (i16)inst->tra.turns;
            pi->tra_data.turns = 0;
            ins = pi->tra_init;
            pi->tra_init = pi->part_inst;
        }

        if (pi->tra_init != ins) {
            pi->tra_data.counter = inst->tra.start;
            pi->tra_data.speed = (i16)inst->tra.speed;
            pi->tra_data.repeat = inst->tra.repeat;
            pi->tra_data.repeat_end = inst->tra.rep_end;
            if (pi->tra_data.counter > pi->tra_data.repeat) {
                pi->tra_data.speed = (i16)-pi->tra_data.speed;
            }
        }
        pi->tra_data.delay = inst->tra.delay;
    }

    // playloop
    if (pi->effects[MlInstEffect_Loop]) {
        if (inst->smpl.type != 0 || inst->loo.length == 0) {
            pi->effects[MlInstEffect_Loop] = false;
        } else {
            u8 ins;
            if ((pi->effects_par2 & (1 << ML_BIT_LOOP_STEP)) == 0) {
                pi->loo_turns = (i16)inst->loo.turns;
                if ((pi->effects_par2 & (1 << ML_BIT_LOOP_INIT)) == 0) {
                    ins = 0xff;
                    pi->loo_init = 0;
                } else {
                    ins = (u8)pi->loo_init;
                    pi->loo_init = pi->part_inst;
                }
            } else {
                pi->loo_spd = (i16)inst->loo.turns;
                pi->loo_turns = 0;
                ins = (u8)pi->loo_init;
                pi->loo_init = pi->part_inst;
            }

            if (pi->loo_init != ins) {
                MlSmpl* smpl = player->smpl_list[inst->smpl.number];
                if (smpl == nullptr) {
                    pi->effects[MlInstEffect_Loop] = false;
                    return;
                }
                pi->loo_ws_pointer = smpl->f_pointer;
                pi->loo_counter = inst->loo.start;
                pi->loo_counter_save = inst->loo.start;
                pi->loo_ws_counter_max = (u16)(smpl->length - inst->loo.length);
                pi->loo_length = inst->loo.length;
                pi->loo_rep_end = inst->loo.rep_end;
                pi->loo_wait = inst->loo.wait;
                pi->loo_step = inst->loo.lp_step;
                pi->loo_repeat = inst->loo.repeat;
                if (pi->loo_counter > pi->loo_repeat) {
                    pi->loo_step = -pi->loo_step;
                }
            } else {
                pi->play &= (u8) ~(1 << 0);
            }

            pi->loo_delay = inst->loo.delay;
            pi->loo_wait_counter = 0;
            pi->ws_pointer = pi->loo_ws_pointer + (pi->loo_counter_save << 1);
            pi->ws_rep_pointer = pi->loo_ws_pointer + (pi->loo_counter_save << 1);
            pi->ws_rep_ptr_org = pi->loo_ws_pointer + (pi->loo_counter_save << 1);
            pi->ws_length = (u16)pi->loo_length;
            pi->ws_rep_length = (u16)pi->loo_length;
        }
    }

    if (pi->ws_rep_length != 8 && pi->ws_rep_length != 16 && pi->ws_rep_length != 32 && pi->ws_rep_length != 64
        && pi->ws_rep_length != 128) {
        for (i32 i = MlInstEffect_Transform; i <= MlInstEffect_Filter; i++) {
            pi->effects[i] = false;
        }
    }
}

void ml_inst_move_loop(MlPlayInst* pi, MlPlayer* player) {
    if (!pi->effects[MlInstEffect_Loop]) {
        return;
    }

    if ((pi->effects_par2 & (1 << ML_BIT_LOOP_STEP)) == 0) {
        if (pi->loo_delay != 0) {
            pi->loo_delay -= 1;
            pi->ws_rep_pointer = pi->loo_ws_pointer + (pi->loo_counter_save << 1);
            pi->ws_rep_ptr_org = pi->loo_ws_pointer + (pi->loo_counter_save << 1);
            return;
        }
        if (pi->loo_wait != 0) {
            if (pi->loo_wait_counter != 0) {
                pi->loo_wait_counter -= 1;
                return;
            }
            pi->loo_wait_counter = pi->loo_wait;
        }
        pi->loo_counter_save = pi->loo_counter;
        ml_inst_loop_counter(pi, player);
    } else {
        if ((pi->effects_par2 & (1 << ML_BIT_LOOP_INIT)) == 0) {
            if (pi->part_note != 0) {
                pi->loo_counter_save = pi->loo_counter;
                ml_inst_loop_counter(pi, player);
            }
        } else {
            if (pi->part_note != 0) {
                pi->loo_counter_save = pi->loo_counter;
            }
            ml_inst_loop_counter(pi, player);
        }
    }

    i32 cnt = pi->loo_counter_save;

    if ((pi->effects_par2 & (1 << ML_BIT_LOOP_STEP)) != 0) {
        if (pi->loo_delay != 0) {
            pi->loo_delay -= 1;
        } else {
            if (pi->loo_wait != 0) {
                if (pi->loo_wait_counter != 0) {
                    pi->loo_wait_counter -= 1;
                } else {
                    pi->loo_wait_counter = pi->loo_wait;
                }
            }

            if (pi->loo_wait == 0 || pi->loo_wait == pi->loo_wait_counter) {
                i16 step = (i16)pi->loo_step;
                if (step < 0) {
                    step = (i16)-step;
                }
                const i8 spd = (i8)pi->loo_spd;
                i32 counter = pi->loo_counter_save + (spd * step);

                if (spd < 0) {
                    if (counter < 0) {
                        counter = 0;
                    }
                } else {
                    if ((u32)counter >= (u32)pi->loo_ws_counter_max) {
                        counter = pi->loo_ws_counter_max;
                    }
                }

                pi->loo_counter_save = (u16)counter;
            }
        }
    }

    pi->ws_rep_pointer = pi->loo_ws_pointer + (cnt << 1);
    pi->ws_rep_ptr_org = pi->loo_ws_pointer + (cnt << 1);

    if (pi->loo_turns < 0 && pi->effects[MlInstEffect_LoopStop]) {
        pi->effects[MlInstEffect_Loop] = false;
        pi->vu_ws_pointer = ml_zero_sample;
        pi->vu_ws_rep_pointer = ml_zero_sample;
        pi->vu_ws_length = 2;
        pi->vu_ws_rep_length = 2;
    }
}

void ml_inst_loop_counter(MlPlayInst* pi, MlPlayer* player) {
    (void)player;
    if (pi->loo_turns < 0) {
        return;
    }

    i32 cnt = pi->loo_counter;

    if (pi->loo_repeat < pi->loo_rep_end) {
        if (pi->loo_step < 0) {
            cnt += pi->loo_step;
            if (pi->loo_repeat > cnt) {
                if (pi->loo_turns != 0) {
                    pi->loo_turns -= 1;
                    if (pi->loo_turns == 0) {
                        pi->loo_turns = -1;
                    }
                }
                cnt -= pi->loo_step;
                pi->loo_step = -pi->loo_step;
            }
        } else {
            cnt += pi->loo_step;
            if (pi->loo_rep_end < cnt) {
                if (pi->loo_turns != 0) {
                    pi->loo_turns -= 1;
                    if (pi->loo_turns == 0) {
                        pi->loo_turns = -1;
                    }
                }
                cnt -= pi->loo_step;
                pi->loo_step = -pi->loo_step;
            }
        }
    } else {
        if (pi->loo_step < 0) {
            cnt += pi->loo_step;
            if (pi->loo_rep_end > cnt) {
                if (pi->loo_turns != 0) {
                    pi->loo_turns -= 1;
                    if (pi->loo_turns == 0) {
                        pi->loo_turns = -1;
                    }
                }
                cnt -= pi->loo_step;
                pi->loo_step = -pi->loo_step;
            }
        } else {
            cnt += pi->loo_step;
            if (pi->loo_repeat < cnt) {
                if (pi->loo_turns != 0) {
                    pi->loo_turns -= 1;
                    if (pi->loo_turns == 0) {
                        pi->loo_turns = -1;
                    }
                }
                cnt -= pi->loo_step;
                pi->loo_step = -pi->loo_step;
            }
        }
    }

    pi->loo_counter = (u16)cnt;
}

void ml_inst_pan(MlPlayInst* pi, MlPlayer* player) {
    (void)player;
    if (!pi->auto_pan) {
        return;
    }

    f32 pan = pi->sfx.pan;
    bool dir = pi->sfx.pan_up;
    const f32 pan_size = pi->sfx.pan_size;

    if (dir) {
        pan += pi->pan_add * pan_size;
        if (pan >= (0.5f + (pan_size / 2.0f))) {
            dir = false;
            pan = 0.5f + (pan_size / 2.0f);
        }
    } else {
        pan -= pi->pan_add * pan_size;
        if (pan <= (0.5f - (pan_size / 2.0f))) {
            dir = true;
            pan = 0.5f - (pan_size / 2.0f);
        }
    }

    pi->sfx.pan = pan;
    pi->sfx.pan_up = dir;
}

void ml_inst_slide_note(MlPlayInst* pi, MlPlayer* player) {
    if (pi->pt_pch_sld == 0) {
        if ((pi->pch_sld != 0 || pi->inst_pch_sld != 0) && pi->pch_sld_to_note >= 0) {
            if (pi->pch_sld_type == 0) {
                pi->pch_sld_note = (i16)(pi->pch_sld_note + pi->pch_sld_spd);
                const i16 nte = (i16)(pi->note + pi->pch_sld_note - pi->pch_sld_to_note);
                if (nte >= 0) {
                    pi->pch_sld_note = (i16)(pi->pch_sld_note - nte);
                    pi->pch_sld_to_note = -1;
                }
            } else {
                pi->pch_sld_note = (i16)(pi->pch_sld_note - pi->pch_sld_spd);
                const i16 nte = (i16)(pi->note + pi->pch_sld_note - pi->pch_sld_to_note);
                if (nte <= 0) {
                    pi->pch_sld_note = (i16)(pi->pch_sld_note - nte);
                    pi->pch_sld_to_note = -1;
                }
            }
        }
    } else if ((pi->play & (1 << 1)) == 0 && pi->pt_pch_sld_to_note >= 0) {
        const i16 spd = (pi->pt_pch_sld == MlFx_PtPortamento) ? (i16)pi->pt_pch_sld_spd2 : (i16)pi->pt_pch_sld_spd;
        if (pi->pt_pch_sld_type == 0) {
            pi->pt_pch_sld_note = (i16)(pi->pt_pch_sld_note - spd);
            i16 per = (i16)ml_inst_get_period(pi, player, pi->note);
            per = (i16)(per + pi->pt_pch_sld_note - pi->pt_pch_sld_to_note);
            if (per <= 0) {
                pi->pt_pch_sld_note = (i16)(pi->pt_pch_sld_note - per);
                pi->pt_pch_sld_to_note = -1;
            }
        } else {
            pi->pt_pch_sld_note = (i16)(pi->pt_pch_sld_note + spd);
            i16 per = (i16)ml_inst_get_period(pi, player, pi->note);
            per = (i16)(per + pi->pt_pch_sld_note - pi->pt_pch_sld_to_note);
            if (per >= 0) {
                pi->pt_pch_sld_note = (i16)(pi->pt_pch_sld_note - per);
                pi->pt_pch_sld_to_note = -1;
            }
        }
    }
}

u16 ml_inst_get_period(MlPlayInst* pi, MlPlayer* player, i16 note) {
    (void)player;
    note = (i16)(note + pi->vib_note + pi->pch_sld_note + pi->arp_pch_sld_note + pi->semi_tone + pi->fine_tune
                 + pi->pch_add);
    if (pi->transpose != 0) {
        note = (i16)(note + pi->transpose);
    }
    if (note < -32) {
        note = -32;
    } else if (note > (5 * 12 * 32)) {
        note = 5 * 12 * 32;
    }
    return ml_pal_pitch(note);
}

void ml_inst_slide_arp_note(MlPlayInst* pi, MlPlayer* player) {
    (void)player;
    if (pi->arp_pch_sld != 0 && pi->arp_pch_sld_to_note >= 0) {
        if (pi->arp_pch_sld_type == 0) {
            pi->arp_pch_sld_note = (i16)(pi->arp_pch_sld_note + pi->arp_pch_sld_spd);
            const i16 arp = (i16)(pi->arp_note + pi->arp_pch_sld_note - pi->arp_pch_sld_to_note);
            if (arp >= 0) {
                pi->arp_pch_sld_note = (i16)(pi->arp_pch_sld_note - arp);
                pi->arp_pch_sld_to_note = -1;
            }
        } else {
            pi->arp_pch_sld_note = (i16)(pi->arp_pch_sld_note - pi->arp_pch_sld_spd);
            const i16 arp = (i16)(pi->arp_note + pi->arp_pch_sld_note - pi->arp_pch_sld_to_note);
            if (arp <= 0) {
                pi->arp_pch_sld_note = (i16)(pi->arp_pch_sld_note - arp);
                pi->arp_pch_sld_to_note = -1;
            }
        }
    }
}

void ml_inst_slide_vol(MlPlayInst* pi, MlPlayer* player) {
    (void)player;
    i16 vol;

    if (pi->vol_sld == MlFx_VolumeSlideToVol) {
        if (pi->vol_sld_to_vol_off == 0) {
            if (pi->vol_sld_type == 0) {
                vol = (i16)(pi->volume1 + pi->vol_sld_spd);
                if (vol > pi->vol_sld_to_vol) {
                    vol = pi->vol_sld_to_vol;
                    pi->vol_sld_to_vol_off = 1;
                }
                pi->volume1 = (u16)vol;
                pi->volume2 = (u16)vol;
                pi->volume3 = (u16)vol;
            } else {
                vol = (i16)(pi->volume1 - pi->vol_sld_spd);
                if (vol < pi->vol_sld_to_vol) {
                    vol = pi->vol_sld_to_vol;
                    pi->vol_sld_to_vol_off = 1;
                }
                pi->volume1 = (u16)vol;
                pi->volume2 = (u16)vol;
                pi->volume3 = (u16)vol;
            }
        }
    } else if (pi->vol_sld == MlFx_VolumeSlideUp || (pi->vol_sld == MlFx_PtVolSlideUp && (pi->play & (1 << 1)) == 0)) {
        vol = (i16)(pi->volume1 + pi->vol_sld_spd);
        if (vol > (64 * 16)) {
            vol = 64 * 16;
        }
        pi->volume1 = (u16)vol;
        pi->volume2 = (u16)vol;
        pi->volume3 = (u16)vol;
    } else if (pi->vol_sld == MlFx_VolumeSlideDown
               || (pi->vol_sld == MlFx_PtVolSlideDown && (pi->play & (1 << 1)) == 0)) {
        vol = (i16)(pi->volume1 - pi->vol_sld_spd);
        if (vol < 0) {
            vol = 0;
        }
        pi->volume1 = (u16)vol;
        pi->volume2 = (u16)vol;
        pi->volume3 = (u16)vol;
    }
}

void ml_inst_slide_master_vol(MlPlayInst* pi, MlPlayer* player) {
    i16 vol;

    if (pi->mvol_sld == MlFx_MasterVolSlideToVol) {
        if (pi->mvol_sld_to_vol_off == 0) {
            if (pi->mvol_sld_type == 0) {
                vol = (i16)(player->master_vol + pi->mvol_sld_spd);
                if (vol > pi->mvol_sld_to_vol) {
                    vol = pi->mvol_sld_to_vol;
                    pi->mvol_sld_to_vol_off = 1;
                }
                player->master_vol = (u16)vol;
            } else {
                vol = (i16)(player->master_vol - pi->mvol_sld_spd);
                if (vol < pi->mvol_sld_to_vol) {
                    vol = pi->mvol_sld_to_vol;
                    pi->mvol_sld_to_vol_off = 1;
                }
                player->master_vol = (u16)vol;
            }
        }
    } else if (pi->mvol_sld == MlFx_MasterVolSlideUp) {
        vol = (i16)(player->master_vol + pi->mvol_sld_spd);
        if (vol > (64 * 16)) {
            vol = 64 * 16;
        }
        player->master_vol = (u16)vol;
    } else if (pi->mvol_sld == MlFx_MasterVolSlideDown) {
        vol = (i16)(player->master_vol - pi->mvol_sld_spd);
        if (vol < 0) {
            vol = 0;
        }
        player->master_vol = (u16)vol;
    }
}

void ml_inst_slide_arp_vol(MlPlayInst* pi, MlPlayer* player) {
    (void)player;
    i16 vol;

    if (pi->arp_vol_sld == 4) {
        vol = (i16)(pi->volume1 + pi->arp_vol_sld_spd);
        if (vol > (64 * 16)) {
            vol = 64 * 16;
        }
        pi->volume1 = (u16)vol;
        pi->volume2 = (u16)vol;
        pi->volume3 = (u16)vol;
    } else if (pi->arp_vol_sld == 5) {
        vol = (i16)(pi->volume1 - pi->arp_vol_sld_spd);
        if (vol < 0) {
            vol = 0;
        }
        pi->volume1 = (u16)vol;
        pi->volume2 = (u16)vol;
        pi->volume3 = (u16)vol;
    }
}

void ml_inst_arpeggio_play(MlPlayInst* pi, MlPlayer* player) {
    if (((pi->arp & (1 << 2)) == 0) && ((pi->arp & (1 << 0)) == 0)) {
        return;
    }

    pi->arp_spd_cnt -= 1;
    if (pi->arp_spd_cnt != 0) {
        return;
    }

    MlInst* inst = pi->inst_ptr;
    u8 spd = inst->arp.speed;
    pi->arpg_grv ^= 1;
    if (pi->arpg_grv != 0 && inst->arp.groove != 0) {
        spd = inst->arp.groove;
    }
    pi->arp_spd_cnt = spd;

    MlArpg* arpg = ((pi->arp & (1 << 2)) == 0) ? player->arpg_list[inst->arp.table] : player->arpg_list[pi->arp_tab];
    if (arpg == nullptr) {
        return;
    }

    MlArpgLine* aline;
    i8 nte;
    for (;;) {
        const u8 pos = pi->arp_pos;
        pi->arp_pos = (u8)((pi->arp_pos + 1) & 0x7f);
        aline = &arpg->data[pos];
        nte = (i8)aline->note;

        if (pi->arp_wait != 0 && nte == 0) {
            return;
        }
        if (nte == 61) {
            pi->arp = 0;
            pi->note = pi->arp_note;
            return;
        }
        if (nte == 62) {
            if (aline->smpl != pos) {
                pi->arp_pos = aline->smpl;
            }
            continue;
        }
        break;
    }

    const u8 smp = aline->smpl;
    pi->ws_number = (smp == 0) ? inst->smpl.number : smp;
    pi->restart = 0;
    pi->arp_pch_sld = 0;
    pi->arp_vol_sld = 0;

    for (i32 i = 0; i < 2; i++) {
        const u8 cmd = (u8)(aline->fx[i] >> 8);
        const u8 arg = (u8)(aline->fx[i] & 0xff);
        switch (cmd) {
            case 0:
                ml_arp_rts(pi, player, cmd, arg);
                break;
            case 1:
                ml_arp_sld_up(pi, player, cmd, arg);
                break;
            case 2:
                ml_arp_sld_dwn(pi, player, cmd, arg);
                break;
            case 3:
                ml_arp_set_vol(pi, player, cmd, arg);
                break;
            case 4:
                ml_arp_sld_vol(pi, player, cmd, arg);
                break;
            case 5:
                ml_arp_sld_vol(pi, player, cmd, arg);
                break;
            case 6:
                ml_arp_restart(pi, player, cmd, arg);
                break;
            default:
                break;
        }
    }

    pi->arp &= (u8) ~(1 << 5);

    if (nte == 0) {
        return;
    }

    if (nte >= 0) {
        pi->arp |= (1 << 5);
    } else {
        nte = (i8)(nte + 61 + (i8)pi->arpg_note);
    }

    pi->arp_note = (i16)(nte << 5);
    pi->note = (i16)(nte << 5);
    pi->arp_pch_sld_note = 0;

    if ((pi->arp_wait & (1 << 0)) != 0) {
        pi->arp_wait &= (u8) ~(1 << 0);
        if (smp != 0) {
            MlSmpl* smpl = player->smpl_list[smp];
            if (smpl != nullptr) {
                pi->ws_ptr = smpl;
                pi->arp |= (1 << 3);
            }
        }
        ml_inst_play(pi, player);
    } else if ((pi->restart & (1 << 1)) != 0) {
        pi->arp |= (1 << 1);
        if (smp == 0) {
            ml_inst_play(pi, player);
        } else {
            MlSmpl* smpl = player->smpl_list[smp];
            if (smpl != nullptr) {
                pi->ws_ptr = smpl;
                pi->arp |= (1 << 3);
                ml_inst_play(pi, player);
            }
        }
    } else if (smp == 0) {
        pi->semi_tone = (i16)((u16)inst->smpl.semi_tone << 5);
        if ((pi->play & (1 << 2)) == 0) {
            pi->fine_tune = inst->smpl.fine_tune;
        }
    } else {
        pi->play |= (1 << 0);
        MlSmpl* smpl = player->smpl_list[smp];
        if (smpl != nullptr) {
            pi->semi_tone = (i16)((u16)smpl->semi_tone << 5);
            if ((pi->play & (1 << 2)) == 0) {
                pi->fine_tune = smpl->fine_tune;
            }
            f32* samp = smpl->f_pointer;
            pi->wave_or_sample = smpl->type;

            if (pi->wave_or_sample != 0) {
                pi->wave_or_sample = (inst->smpl.type != 0) ? inst->smpl.type : 3;
                ml_inst_fix_wave_length(pi, smpl, inst->smpl.length, pi->wave_or_sample);
            } else {
                pi->ws_pointer = samp;
                pi->ws_length = smpl->length;
                u16 slen;
                if (smpl->rep_length == 0) {
                    samp = ml_zero_sample;
                    slen = 1;
                } else {
                    samp = smpl->f_rep_pointer;
                    slen = smpl->rep_length;
                }
                pi->ws_rep_pointer = samp;
                pi->ws_rep_ptr_org = samp;
                pi->ws_rep_length = slen;
            }

            if (pi->ws_rep_length != 8 && pi->ws_rep_length != 16 && pi->ws_rep_length != 32 && pi->ws_rep_length != 64
                && pi->ws_rep_length != 128) {
                for (i32 i = MlInstEffect_Transform; i <= MlInstEffect_Filter; i++) {
                    pi->effects[i] = false;
                }
            } else {
                for (i32 i = MlInstEffect_Transform; i <= MlInstEffect_Filter; i++) {
                    pi->effects[i] = inst->effects[i];
                }
            }
        }
    }
}

void ml_inst_adsr_play(MlPlayInst* pi, MlPlayer* player) {
    (void)player;
    if (!pi->effects[MlInstEffect_Adsr]) {
        return;
    }

    MlEnv* env = &pi->adsr_data;
    u16 vol;

    if (env->att_len != 0) {
        env->att_len -= 1;
        pi->adsr_volume = (i16)(pi->adsr_volume + env->att_spd);
        vol = (env->att_len != 0) ? (u16)((u16)pi->adsr_volume >> 8) : env->att_vol;
    } else if (env->dec_len != 0) {
        env->dec_len -= 1;
        pi->adsr_volume = (i16)(pi->adsr_volume + env->dec_spd);
        vol = (env->dec_len != 0) ? (u16)((u16)pi->adsr_volume >> 8) : env->dec_vol;
    } else if (env->sus_len != 0) {
        env->sus_len -= 1;
        pi->adsr_volume = (i16)(pi->adsr_volume + env->sus_spd);
        vol = (env->sus_len != 0) ? (u16)((u16)pi->adsr_volume >> 8) : env->sus_vol;
    } else if ((pi->effects_par1 & (1 << ML_BIT_ADSR_HOLD_SUSTAIN)) != 0) {
        vol = env->sus_vol;
    } else if (env->rel_len != 0) {
        env->rel_len -= 1;
        pi->adsr_volume = (i16)(pi->adsr_volume + env->rel_spd);
        vol = (env->rel_len != 0) ? (u16)((u16)pi->adsr_volume >> 8) : env->rel_vol;
    } else {
        vol = env->rel_vol;
    }

    pi->volume3 = (u16)((vol * pi->volume2) >> 6);
}

void ml_inst_tremolo_play(MlPlayInst* pi, MlPlayer* player) {
    (void)player;
    if (pi->tre != MlFx_PtTremolo) {
        if (pi->tre != 0 || (pi->effects[MlInstEffect_Tremolo] && pi->tre_cmd_delay == 0)) {
            if (pi->tre_atk_length == 0) {
                pi->tre_cmd_depth = pi->tre_depth;
            } else {
                pi->tre_cmd_depth = (u16)(pi->tre_cmd_depth + pi->tre_atk_speed);
                pi->tre_atk_length -= 1;
                if (pi->tre_atk_length == 0) {
                    pi->tre_cmd_depth = pi->tre_depth;
                }
            }

            const u16 pos = (u16)(pi->tre_count >> 2);
            i16 tre = 0;
            switch (pi->tre_wave_num & 3) {
                case 0:
                    tre = ml_sine[pos];
                    break;
                case 1:
                    tre = ml_down_ramp[pos];
                    break;
                case 2:
                    tre = ml_saw_tooth[pos];
                    break;
                case 3:
                    tre = ml_square[pos];
                    break;
            }

            if (pi->tre_dir == 0) {
                tre = (i16)-tre;
            }

            tre = (i16)((tre * (pi->tre_cmd_depth >> 8)) >> 1);
            if (tre < 0) {
                tre = (i16)(tre + 16);
            }

            i16 vol = (i16)pi->volume1;
            if (vol != 0) {
                vol = (i16)(vol + tre);
                if (vol < 0) {
                    vol = 0;
                } else if (vol > (64 * 16)) {
                    vol = 64 * 16;
                }
            }

            pi->volume2 = (u16)vol;
            pi->volume3 = (u16)vol;
            pi->tre_count = (u16)((pi->tre_count + pi->tre_cmd_speed) & 0x1ff);
        } else if (pi->effects[MlInstEffect_Tremolo] && pi->tre_cmd_delay != 0) {
            pi->tre_cmd_delay -= 1;
        }
    } else if ((pi->play & (1 << 1)) == 0) {
        const u16 pos = (u16)((pi->pt_tre_pos >> 2) & 0x1f);
        i16 tre;
        switch (pi->pt_tre_wave & 3) {
            case 0:
                tre = ml_pt_vibrato_table[pos];
                break;
            case 1:
                tre = (pi->pt_tre_pos < 128) ? (i16)(pos << 3) : (i16)(255 - (pos << 3));
                break;
            default:
                tre = 255;
                break;
        }

        tre = (i16)((tre * (pi->pt_tre_cmd & 15)) >> 2);
        if (pi->pt_tre_pos < 128) {
            if (tre < 0) {
                tre = (i16)-tre;
            }
        } else if (tre > 0) {
            tre = (i16)-tre;
        }

        i16 vol = (i16)pi->volume1;
        if (vol != 0) {
            vol = (i16)(vol + tre);
            if (vol < 0) {
                vol = 0;
            } else if (vol > (64 * 16)) {
                vol = 64 * 16;
            }
        }

        pi->volume2 = (u16)vol;
        pi->volume3 = (u16)vol;
        pi->pt_tre_pos = (u8)((pi->pt_tre_pos + ((pi->pt_tre_cmd >> 2) & 0x3c)) & 0xff);
    }
}

void ml_inst_vibrato_play(MlPlayInst* pi, MlPlayer* player) {
    (void)player;
    if (pi->vib != MlFx_PtVibrato) {
        if (pi->vib != 0 || (pi->effects[MlInstEffect_Vibrato] && pi->vib_cmd_delay == 0)) {
            if (pi->vib_atk_length == 0) {
                pi->vib_cmd_depth = pi->vib_depth;
            } else {
                pi->vib_cmd_depth = (u16)(pi->vib_cmd_depth + pi->vib_atk_speed);
                pi->vib_atk_length -= 1;
                if (pi->vib_atk_length == 0) {
                    pi->vib_cmd_depth = pi->vib_depth;
                }
            }

            const u16 pos = (u16)(pi->vib_count >> 2);
            i16 vib = 0;
            switch (pi->vib_wave_num & 3) {
                case 0:
                    vib = ml_sine[pos];
                    break;
                case 1:
                    vib = ml_down_ramp[pos];
                    break;
                case 2:
                    vib = ml_saw_tooth[pos];
                    break;
                case 3:
                    vib = ml_square[pos];
                    break;
            }

            if (pi->vib_dir == 0) {
                vib = (i16)-vib;
            }

            vib = (i16)((vib * (pi->vib_cmd_depth >> 8)) >> 4);
            if (vib < 0) {
                vib = (i16)(vib + 1);
            }

            pi->vib_note = vib;
            pi->vib_count = (u16)((pi->vib_count + pi->vib_cmd_speed) & 0x1ff);
        } else if (pi->effects[MlInstEffect_Vibrato] && pi->vib_cmd_delay != 0) {
            pi->vib_cmd_delay -= 1;
        }
    } else if ((pi->play & (1 << 1)) == 0) {
        const u16 pos = (u16)((pi->pt_vib_pos >> 2) & 0x1f);
        i16 vib;
        switch (pi->pt_vib_wave & 3) {
            case 0:
                vib = ml_pt_vibrato_table[pos];
                break;
            case 1:
                vib = (pi->pt_vib_pos < 128) ? (i16)(pos << 3) : (i16)(255 - (pos << 3));
                break;
            default:
                vib = 255;
                break;
        }

        vib = (i16)((vib * (pi->pt_vib_cmd & 15)) >> 7);
        if (pi->pt_vib_pos < 128) {
            if (vib < 0) {
                vib = (i16)-vib;
            }
        } else if (vib > 0) {
            vib = (i16)-vib;
        }

        pi->pt_vib_note = vib;
        pi->pt_vib_pos = (u8)((pi->pt_vib_pos + ((pi->pt_vib_cmd >> 2) & 0x3c)) & 0xff);
    }
}

void ml_inst_one_way_counter(MlPlayInst* pi, MlPlayer* player, MlCounter* count) {
    (void)pi;
    (void)player;
    if (count->step == 0 && count->delay != 0) {
        count->delay -= 1;
    } else {
        count->counter = (u16)((count->counter + count->speed) & 0x01ff);
    }
}

void ml_inst_counter(MlPlayInst* pi, MlPlayer* player, MlCounter* count) {
    (void)pi;
    (void)player;
    if (count->step == 0 && count->delay != 0) {
        count->delay -= 1;
        return;
    }
    if (count->turns < 0) {
        return;
    }

    i32 cnt = count->counter;

    if (count->repeat < count->repeat_end) {
        if (count->speed < 0) {
            cnt += count->speed;
            if (count->repeat > cnt) {
                if (count->turns != 0) {
                    count->turns -= 1;
                    if (count->turns == 0) {
                        count->turns = -1;
                    }
                }
                cnt -= count->speed;
                count->speed = (i16)-count->speed;
            }
        } else {
            cnt += count->speed;
            if (count->repeat_end < cnt) {
                if (count->turns != 0) {
                    count->turns -= 1;
                    if (count->turns == 0) {
                        count->turns = -1;
                    }
                }
                cnt -= count->speed;
                count->speed = (i16)-count->speed;
            }
        }
    } else {
        if (count->speed < 0) {
            cnt += count->speed;
            if (count->repeat_end > cnt) {
                if (count->turns != 0) {
                    count->turns -= 1;
                    if (count->turns == 0) {
                        count->turns = -1;
                    }
                }
                cnt -= count->speed;
                count->speed = (i16)-count->speed;
            }
        } else {
            cnt += count->speed;
            if (count->repeat < cnt) {
                if (count->turns != 0) {
                    count->turns -= 1;
                    if (count->turns == 0) {
                        count->turns = -1;
                    }
                }
                cnt -= count->speed;
                count->speed = (i16)-count->speed;
            }
        }
    }

    count->counter = (u16)cnt;
}

void ml_inst_remove_pitch_effects(MlPlayInst* pi) {
    pi->pt_pch_sld = 0;
    pi->pch_sld = 0;
    pi->vol_sld = 0;
    pi->part_note = 0;
    pi->part_inst = 0;
}
