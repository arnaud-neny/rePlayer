// SPDX-License-Identifier: MIT
// Musicline arpeggio playback and arpeggio commands.

#include "musicline_internal.h"

void ml_arp_rts(MlPlayInst* pi, MlPlayer* player, u8 cmd, u8 arg) {
    (void)pi;
    (void)player;
    (void)cmd;
    (void)arg;
}

void ml_arp_sld_up(MlPlayInst* pi, MlPlayer* player, u8 cmd, u8 arg) {
    (void)player;
    pi->arp_pch_sld = cmd;
    pi->arp_pch_sld_type = 0;

    if (arg != 0) {
        pi->arp_pch_sld_spd = arg;
        pi->arp_pch_sld_to_note = 59 * 32 + 32;
    }
}

void ml_arp_sld_dwn(MlPlayInst* pi, MlPlayer* player, u8 cmd, u8 arg) {
    (void)player;
    pi->arp_pch_sld = cmd;
    pi->arp_pch_sld_type = 1;

    if (arg != 0) {
        pi->arp_pch_sld_spd = arg;
        pi->arp_pch_sld_to_note = 0;
    }
}

void ml_arp_set_vol(MlPlayInst* pi, MlPlayer* player, u8 cmd, u8 arg) {
    (void)player;
    (void)cmd;
    pi->restart |= (1 << 2);
    pi->volume1 = (u16)(arg << 4);
    pi->volume2 = (u16)(arg << 4);
    pi->volume3 = (u16)(arg << 4);
}

void ml_arp_sld_vol(MlPlayInst* pi, MlPlayer* player, u8 cmd, u8 arg) {
    (void)player;
    pi->arp_vol_sld = cmd;

    if (arg != 0) {
        pi->arp_vol_sld_spd = arg;
    }
}

void ml_arp_restart(MlPlayInst* pi, MlPlayer* player, u8 cmd, u8 arg) {
    (void)player;
    (void)cmd;
    (void)arg;
    pi->restart |= (1 << 1);

    if ((pi->effects_par1 & (1 << ML_BIT_PHASE_INIT)) != 0) {
        pi->pha_init = 0;
    }
    if ((pi->effects_par1 & (1 << ML_BIT_RESONANCE_INIT)) != 0) {
        pi->res_init = 0;
    }
    if ((pi->effects_par1 & (1 << ML_BIT_FILTER_INIT)) != 0) {
        pi->fil_init = 0;
    }
    if ((pi->effects_par1 & (1 << ML_BIT_TRANSFORM_INIT)) != 0) {
        pi->tra_init = 0;
    }
    if ((pi->effects_par1 & (1 << ML_BIT_MIX_INIT)) != 0) {
        pi->mix_init = 0;
    }
    if ((pi->effects_par2 & (1 << ML_BIT_LOOP_INIT)) != 0) {
        pi->loo_init = 0;
    }
}

void ml_inst_play_arpg(MlPlayInst* pi, MlPlayer* player) {
    if (pi->part_note == 0) {
        return;
    }
    MlInst* inst = pi->inst_ptr;
    if (inst == nullptr) {
        return;
    }

    pi->arp_wait = 0;

    if (((pi->arp & (1 << 2)) == 0) && ((pi->arp & (1 << 0)) == 0)) {
        if (inst->effects[MlInstEffect_Arpeggio]) {
            pi->arp |= (1 << 0);
        }
    }

    if (((pi->arp & (1 << 2)) == 0) && ((pi->arp & (1 << 0)) == 0)) {
        return;
    }
    if ((pi->restart == 0) && (pi->part_inst == 0)) {
        return;
    }

    pi->arp |= (1 << 1);

    MlArpg* arpg = ((pi->arp & (1 << 2)) == 0) ? player->arpg_list[inst->arp.table] : player->arpg_list[pi->arp_tab];
    if (arpg == nullptr) {
        return;
    }

    pi->arp_pos = 0;
    pi->arp_wait = 0;
    pi->arp_vol_sld = 0;
    pi->arp_pch_sld = 0;
    pi->arp_pch_sld_note = 0;
    pi->arp_spd_cnt = inst->arp.speed;

    MlArpgLine* aline;
    i8 nte;
    for (;;) {
        const u8 pos = pi->arp_pos;
        pi->arp_pos = (u8)((pi->arp_pos + 1) & 0x7f);
        aline = &arpg->data[pos];
        pi->arpg_note = pi->part_note;
        nte = (i8)aline->note;

        if (nte == 0) {
            pi->arp_wait |= (1 << 0);
            return;
        }
        if (nte == 61) {
            pi->effects[MlInstEffect_Arpeggio] = false;
            return;
        }
        if (nte == 62) {
            continue;
        }
        break;
    }

    const u8 smp = aline->smpl;
    pi->ws_number = (smp == 0) ? inst->smpl.number : smp;

    for (i32 i = 0; i < 2; i++) {
        const u8 cmd = (u8)(aline->fx[i] >> 8);
        const u8 arg = (u8)(aline->fx[i] & 0xff);

        if (cmd < 6) {
            switch (cmd) {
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
    }

    if (nte >= 0) {
        pi->arp |= (1 << 5);
    } else {
        nte = (i8)(nte + 61 + (i8)pi->arpg_note);
    }

    pi->note = (i16)(nte << 5);
    pi->arp_note = (i16)(nte << 5);

    if (smp != 0) {
        MlSmpl* smpl = player->smpl_list[smp];
        if (smpl != nullptr) {
            pi->ws_ptr = smpl;
            pi->arp |= (1 << 3);
        }
    }
}
