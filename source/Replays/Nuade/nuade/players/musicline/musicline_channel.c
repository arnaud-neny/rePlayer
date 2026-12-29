// SPDX-License-Identifier: MIT
// Musicline channel sequencer and pattern playback.

#include "musicline_internal.h"

void ml_channel_clear(MlChannel* chan) {
    for (i32 i = 0; i < ML_INST_SLOTS; i++) {
        ml_inst_init(&chan->instrument[i]);
    }
    const size_t state_size = offsetof(MlChannel, instrument);
    memset(chan, 0, state_size);
}

void ml_channel_advance_inst_slot(MlChannel* chan) {
    chan->inst_num++;
    if (chan->inst_num > chan->inst_num_of - 1) {
        chan->inst_num = 0;
    }
}

void ml_channel_play_effects(MlChannel* chan, MlPlayer* player) {
    i32 numof = 1;
    if (numof < chan->inst_num_of) {
        numof = chan->inst_num_of;
    }
    const i32 inst = chan->inst_num;

    if ((ml_channel_playing_inst(chan)->play & (1 << 0)) == 0) {
        ml_channel_slide_channel_vol(chan);
    }

    for (i32 i = 0; i < numof; i++) {
        chan->inst_num = i;
        ml_inst_play_effects(&chan->instrument[i], player);
    }
    chan->inst_num = inst;
}

void ml_channel_play_voice(MlChannel* chan, MlPlayer* player) {
    if (chan->chnl == nullptr) {
        chan->voice_off = 1;
    }

    if (chan->voice_off != 0) {
        return;
    }

    chan->spd_cnt -= 1;
    if (chan->spd_cnt != 0) {
        return;
    }

    chan->part_pos_work = chan->part_pos;

    u8 spd = chan->spd;
    chan->part_grv ^= 1;
    if (chan->part_grv != 0 && chan->grv != 0) {
        spd = chan->grv;
    }

    chan->spd_cnt = spd;
    chan->spd_part = 0;
    chan->grv_part = 0;

    for (i32 i = 0; i < 256; i++) {
        u8 pos = chan->tune_pos;
        if (!player->play) {
            if (chan->tune_pos == player->channel_pos_check && (i32)player->channel_num == player->channel_check) {
                player->play = true;
            }
        }

        if (pos == player->tune_pos) {
            chan->play_error |= (1 << 1);
        }

        const u16 fx = chan->chnl->data[pos].fx;
        const u8 iscom = ml_chli_iscom(fx);
        const u8 cmd = ml_chli_command(fx);
        const u8 data_byte = ml_chli_data(fx);
        const u8 hi = ml_chli_hi(fx);

        if (iscom != 0) {
            if (cmd == 1) {
                // end
                chan->voice_off = 1;
                chan->play_error |= (1 << 0);
                break;
            } else if (cmd == 2) {
                // jump
                if (chan->tune_jump_count != 0) {
                    chan->tune_jump_count -= 1;
                    if (chan->tune_jump_count != 0) {
                        chan->tune_pos = data_byte;
                        continue;
                    } else {
                        chan->tune_pos += 1;
                        continue;
                    }
                } else {
                    if (pos > data_byte) {
                        chan->tune_jump_count = hi;
                        if (chan->tune_jump_count == 0) {
                            chan->play_error |= (1 << 0);
                        }
                        chan->tune_pos = data_byte;
                        continue;
                    } else {
                        chan->tune_pos += 1;
                        continue;
                    }
                }
            } else if (cmd == 3) {
                // wait
                if (chan->tune_wait != 0) {
                    chan->tune_wait -= 1;
                    if (chan->tune_wait == 0) {
                        chan->tune_pos += 1;
                        continue;
                    } else {
                        break;
                    }
                } else {
                    chan->tune_wait = data_byte;
                    if (chan->tune_wait != 0) {
                        for (i32 k = 0; k < 4; k++) {
                            ml_inst_remove_pitch_effects(&chan->instrument[k]);
                        }
                        if (hi != 0) {
                            chan->spd = hi;
                            chan->spd_cnt = hi;
                        }
                        break;
                    } else {
                        chan->tune_pos += 1;
                        continue;
                    }
                }
            }
        }

        chan->tune_pos_work = pos;
        chan->part_num = (u16)(((u16)cmd << 8) | data_byte);
        chan->transpose_num = (i8)(hi - 0x10);
        MlPart* part = player->part_list[chan->part_num];

        for (;;) {
            pos = chan->part_pos;
            chan->part_pos = (u8)((chan->part_pos + 1) & 0x7f);

            if (chan->part_pos == 0) {
                chan->tune_pos += 1;
                chan->spd = player->tune_spd;
                chan->grv = player->tune_grv;
            }

            const MlPartLine* pline = &part->data[pos];
            chan->part_note = pline->note;
            chan->part_inst = pline->inst;
            for (i32 j = 0; j < 5; j++) {
                chan->part_effects[j] = pline->fx[j];
            }

            u8 nte = chan->part_note;

            if (nte == 127) {
                // end of part
                if (pos == 0) {
                    ml_module_end_tune(player);
                    return;
                } else {
                    chan->part_pos = 0;
                    chan->part_pos_work = 0;
                    chan->spd = player->tune_spd;
                    chan->grv = player->tune_grv;
                    chan->spd_cnt = chan->spd;
                    chan->tune_pos += 1;
                    break;
                }
            }

            if (player->note != 0) {
                nte = (u8)player->note;
                chan->part_note = (u8)player->note;
            }
            if (player->inst != 0) {
                chan->part_inst = (u8)player->inst;
            }
            player->note = 0;
            player->inst = 0;

            if ((nte & (1 << 7)) != 0) {
                nte &= (u8) ~(1 << 7);

                // jump
                if (chan->part_jmp_cnt != 0) {
                    chan->part_jmp_cnt -= 1;
                    if (chan->part_jmp_cnt != 0) {
                        chan->part_pos = nte;
                        chan->part_pos_work = nte;
                    }
                } else {
                    if (pos > nte) {
                        chan->part_jmp_cnt = chan->part_inst;
                        if (chan->part_jmp_cnt == 0) {
                            chan->play_error |= (1 << 0);
                        }
                        chan->part_pos = nte;
                        chan->part_pos_work = nte;
                    }
                }
            } else {
                // playinst
                if (nte != 0) {
                    ml_inst_remove_pitch_effects(&chan->instrument[chan->inst_num]);
                    for (i32 j = 0; j < 5; j++) {
                        chan->instrument[chan->inst_num].part_effects[j] = 0;
                    }
                    ml_channel_advance_inst_slot(chan);
                    MlPlayInst* pi = &chan->instrument[chan->inst_num];
                    pi->chord_period1 = 0;
                    pi->chord_period2 = 0;
                    pi->chord_period3 = 0;
                    pi->transpose = (i16)((u16)chan->transpose_num << 5);
                    pi->part_inst = chan->part_inst;
                    pi->part_note = chan->part_note;
                    pi->sfx.new_note = true;
                    pi->special_volume = 1.0f;
                } else {
                    MlPlayInst* pi = &chan->instrument[chan->inst_num];
                    pi->part_note = chan->part_note;
                    pi->part_inst = chan->part_inst;
                }
                MlPlayInst* pi = &chan->instrument[chan->inst_num];
                for (i32 j = 0; j < 5; j++) {
                    pi->part_effects[j] = chan->part_effects[j];
                }
                ml_inst_check(pi, player);
                return;
            }
        }
    }
}

void ml_channel_play_pattern(MlChannel* chan, MlPlayer* player, i32 pattern) {
    if (chan->chnl == nullptr) {
        chan->voice_off = 1;
    }

    if (chan->voice_off != 0) {
        return;
    }

    chan->spd_cnt -= 1;
    if (chan->spd_cnt != 0) {
        return;
    }

    chan->part_pos_work = chan->part_pos;

    u8 spd = chan->spd;
    chan->part_grv ^= 1;
    if (chan->part_grv != 0 && chan->grv != 0) {
        spd = chan->grv;
    }

    chan->spd_cnt = spd;
    chan->spd_part = 0;
    chan->grv_part = 0;
    chan->part_num = (u16)pattern;
    chan->transpose_num = 0;
    MlPart* part = player->part_list[chan->part_num];

    for (;;) {
        const u8 pos = chan->part_pos;
        chan->part_pos = (u8)((chan->part_pos + 1) & 0x7f);

        if (chan->part_pos == 0) {
            chan->spd = player->tune_spd;
            chan->grv = player->tune_grv;
        }

        const MlPartLine* pline = &part->data[pos];
        chan->part_note = pline->note;
        chan->part_inst = pline->inst;
        for (i32 j = 0; j < 5; j++) {
            chan->part_effects[j] = pline->fx[j];
        }

        u8 nte = chan->part_note;

        if (nte == 127) {
            chan->part_pos = 0;
            chan->part_pos_work = 0;
            chan->spd = player->tune_spd;
            chan->grv = player->tune_grv;
            chan->spd_cnt = chan->spd;

            if (pos == 0) {
                return;
            }
            continue;
        }

        if (player->note != 0) {
            nte = (u8)player->note;
            chan->part_note = (u8)player->note;
        }
        if (player->inst != 0) {
            chan->part_inst = (u8)player->inst;
        }
        player->note = 0;
        player->inst = 0;

        if ((nte & (1 << 7)) != 0) {
            nte &= (u8) ~(1 << 7);

            if (chan->part_jmp_cnt != 0) {
                chan->part_jmp_cnt -= 1;
                if (chan->part_jmp_cnt != 0) {
                    chan->part_pos = nte;
                    chan->part_pos_work = nte;
                }
            } else {
                if (pos > nte) {
                    chan->part_jmp_cnt = chan->part_inst;
                    if (chan->part_jmp_cnt == 0) {
                        chan->play_error |= (1 << 0);
                    }
                    chan->part_pos = nte;
                    chan->part_pos_work = nte;
                }
            }
        } else {
            if (nte != 0) {
                MlPlayInst* prev = &chan->instrument[chan->inst_num];
                prev->part_inst = 0;
                prev->part_note = 0;
                for (i32 j = 0; j < 5; j++) {
                    prev->part_effects[j] = 0;
                }
                ml_channel_advance_inst_slot(chan);
                MlPlayInst* pi = &chan->instrument[chan->inst_num];
                pi->chord_period1 = 0;
                pi->chord_period2 = 0;
                pi->chord_period3 = 0;
                pi->transpose = (i16)((u16)chan->transpose_num << 5);
                pi->part_inst = chan->part_inst;
                pi->part_note = chan->part_note;
                pi->sfx.new_note = true;
                pi->special_volume = 1.0f;
            } else {
                MlPlayInst* pi = &chan->instrument[chan->inst_num];
                pi->part_note = chan->part_note;
                pi->part_inst = chan->part_inst;
            }
            MlPlayInst* pi = &chan->instrument[chan->inst_num];
            for (i32 j = 0; j < 5; j++) {
                pi->part_effects[j] = chan->part_effects[j];
            }
            ml_inst_check(pi, player);
            return;
        }
    }
}

void ml_channel_slide_channel_vol(MlChannel* chan) {
    i16 vol;

    if (chan->cvol_sld == MlFx_ChannelVolSlideToVol) {
        if (chan->cvol_sld_to_vol_off == 0) {
            if (chan->cvol_sld_type == 0) {
                vol = (i16)(chan->c_volume + chan->cvol_sld_spd);
                if (vol > chan->cvol_sld_to_vol) {
                    vol = chan->cvol_sld_to_vol;
                    chan->cvol_sld_to_vol_off = 1;
                }
                chan->c_volume = (u16)vol;
            } else {
                vol = (i16)(chan->c_volume - chan->cvol_sld_spd);
                if (vol < chan->cvol_sld_to_vol) {
                    vol = chan->cvol_sld_to_vol;
                    chan->cvol_sld_to_vol_off = 1;
                }
                chan->c_volume = (u16)vol;
            }
        }
    } else if (chan->cvol_sld == MlFx_ChannelVolSlideUp) {
        vol = (i16)(chan->c_volume + chan->cvol_sld_spd);
        if (vol > (64 * 16)) {
            vol = 64 * 16;
        }
        chan->c_volume = (u16)vol;
    } else if (chan->cvol_sld == MlFx_ChannelVolSlideDown) {
        vol = (i16)(chan->c_volume - chan->cvol_sld_spd);
        if (vol < 0) {
            vol = 0;
        }
        chan->c_volume = (u16)vol;
    }
}
