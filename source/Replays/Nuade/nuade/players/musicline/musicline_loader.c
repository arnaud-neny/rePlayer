// SPDX-License-Identifier: MIT
// Musicline Editor module chunk loader and teardown.

#include "musicline_internal.h"
#include <stdlib.h>

typedef bool (*MlChunkHandler)(MlPlayer* player, const u8** mod, u32* len);

static bool read_chunk_len(const u8** mod, u32* len, u32* out_chunk_len) {
    if (*len < 4) {
        return false;
    }
    *out_chunk_len = ml_get_be_u32(*mod);
    *mod += 4;
    *len -= 4;
    return true;
}

static bool skip_chunk(MlPlayer* player, const u8** mod, u32* len) {
    (void)player;
    u32 chunk_len = 0;
    if (!read_chunk_len(mod, len, &chunk_len) || *len < chunk_len) {
        return false;
    }
    *mod += chunk_len;
    *len -= chunk_len;
    return true;
}

static bool load_modl(MlPlayer* player, const u8** mod, u32* len) {
    if (*len < 4) {
        return false;
    }
    if (memcmp(*mod, "VERS", 4) == 0) {
        return true;
    }
    return skip_chunk(player, mod, len);
}

static MlChnl* alloc_default_chnl(void) {
    MlChnl* chnl = (MlChnl*)calloc(1, sizeof(MlChnl));
    if (chnl == nullptr) {
        return nullptr;
    }
    for (i32 j = 0; j < ML_MAX_ORDERS; j++) {
        chnl->data[j].fx = 0x0010;
    }
    return chnl;
}

static void read_inst_lfo(MlLfo* lfo, const u8* p, u32 off_dir, u32 off_wave, u32 off_speed, u32 off_delay,
                          u32 off_atk_spd, u32 off_attack, u32 off_depth) {
    lfo->dir = ml_get_be_u8(p + off_dir);
    lfo->wave_num = ml_get_be_u8(p + off_wave);
    lfo->speed = ml_get_be_u16(p + off_speed);
    lfo->delay = ml_get_be_u16(p + off_delay);
    lfo->atk_spd = ml_get_be_u16(p + off_atk_spd);
    lfo->attack = ml_get_be_u16(p + off_attack);
    lfo->depth = ml_get_be_u16(p + off_depth);
}

#define READ_FX_RANGE(dst, p, prefix)                                   \
    do {                                                                \
        (dst).start = ml_get_be_u16((p) + prefix##_START);              \
        (dst).repeat = ml_get_be_u16((p) + prefix##_REPEAT);            \
        (dst).rep_end = ml_get_be_u16((p) + prefix##_REP_END);          \
        (dst).speed = ml_get_be_u16((p) + prefix##_SPEED);              \
        (dst).turns = ml_get_be_u16((p) + prefix##_TURNS);              \
        (dst).delay = ml_get_be_u16((p) + prefix##_DELAY);              \
    } while (0)

static bool load_tune(MlPlayer* player, const u8** mod, u32* len) {
    if (*len < 4) {
        return false;
    }
    *mod += 4;
    *len -= 4;

    if (player->tune_num >= ML_MAX_TUNES) {
        return false;
    }
    MlTune* tune = (MlTune*)calloc(1, sizeof(MlTune));
    if (tune == nullptr) {
        return false;
    }
    player->tune_list[player->tune_num] = tune;

    if (*len < ML_TUNE_LOADSIZE) {
        return false;
    }
    memcpy(tune->title, *mod + ML_TUNE_TITLE, 32);
    tune->tempo = ml_get_be_u16(*mod + ML_TUNE_TEMPO);
    tune->speed = ml_get_be_u8(*mod + ML_TUNE_SPEED);
    tune->groove = ml_get_be_u8(*mod + ML_TUNE_GROOVE);
    tune->volume = ml_get_be_u16(*mod + ML_TUNE_VOLUME);
    tune->play_mode = ml_get_be_u8(*mod + ML_TUNE_PLAYMODE);
    tune->channels = ml_get_be_u8(*mod + ML_TUNE_CHANNELS);
    *mod += ML_TUNE_LOADSIZE;
    *len -= ML_TUNE_LOADSIZE;

    if (tune->channels > ML_MAX_CHANNELS) {
        return false;
    }
    const u32 ptrs_bytes = (u32)tune->channels * 4u;
    if (*len < ptrs_bytes) {
        return false;
    }
    const u8* ptr = *mod;
    *mod += ptrs_bytes;
    *len -= ptrs_bytes;

    i32 i;
    for (i = 0; i < tune->channels; i++) {
        const u32 ch_len = ml_get_be_u32(ptr + i * 4);
        if (ch_len == 0) {
            continue;
        }
        MlChnl* chnl = alloc_default_chnl();
        if (chnl == nullptr) {
            return false;
        }
        tune->ch_ptrs[i] = chnl;
        if (*len < ch_len) {
            return false;
        }
        i32 nwords = (i32)(ch_len / 2u);
        if (nwords > ML_MAX_ORDERS) {
            nwords = ML_MAX_ORDERS;
        }
        for (i32 j = 0; j < nwords; j++) {
            chnl->data[j].fx = ml_get_be_u16(*mod + j * 2);
        }
        *mod += ch_len;
        *len -= ch_len;
    }
    for (; i < ML_MAX_CHANNELS; i++) {
        if (tune->ch_ptrs[i] == nullptr) {
            MlChnl* chnl = alloc_default_chnl();
            if (chnl == nullptr) {
                return false;
            }
            tune->ch_ptrs[i] = chnl;
        }
    }
    player->tune_num++;
    return true;
}

static bool load_part(MlPlayer* player, const u8** mod, u32* len) {
    u32 chunk_len = 0;
    if (!read_chunk_len(mod, len, &chunk_len) || chunk_len < 2 || *len < chunk_len) {
        return false;
    }

    const u8* ptr = *mod;
    const u8* end = *mod + *len;
    const u16 partnum = ml_get_be_u16(ptr);
    ptr += 2;
    if (partnum >= ML_EMPTY_PART_INDEX) {
        return false;
    }

    MlPart* part = (MlPart*)calloc(1, sizeof(MlPart));
    if (part == nullptr) {
        return false;
    }
    free(player->part_list[partnum]);
    player->part_list[partnum] = part;

    for (i32 i = 0; i < ML_PART_SIZE; i++) {
        if (ptr >= end) {
            return false;
        }
        const u8 partpak = ml_get_be_u8(ptr++);
        if ((partpak & 0x80) != 0) {
            break;
        }
        if ((partpak & (1 << 0)) != 0) {
            if ((size_t)(end - ptr) < 2) {
                return false;
            }
            part->data[i].note = ml_get_be_u8(ptr + 0);
            part->data[i].inst = ml_get_be_u8(ptr + 1);
            if (part->data[i].note == 61) {
                part->data[i].note = ML_NOTE_END_OF_PART;
            }
            ptr += 2;
        }
        for (i32 j = 0; j < ML_MAX_FX_CHANGES_PER_LINE; j++) {
            if ((partpak & (2 << j)) != 0) {
                if ((size_t)(end - ptr) < 2) {
                    return false;
                }
                part->data[i].fx[j] = ml_get_be_u16(ptr);
                ptr += 2;
            }
        }
    }

    // Some ML files have incorrect PART chunk lengths; advance by consumed bytes.
    const u32 actual_len = (u32)(ptr - *mod);
    *mod += actual_len;
    *len -= actual_len;
    player->part_num++;
    return true;
}

static bool load_arpg(MlPlayer* player, const u8** mod, u32* len) {
    u32 chunk_len = 0;
    if (!read_chunk_len(mod, len, &chunk_len) || *len < chunk_len || chunk_len < 2) {
        return false;
    }

    const u8* ptr = *mod;
    const u16 arpnum = ml_get_be_u16(ptr);
    ptr += 2;
    if (arpnum >= 256) {
        return false;
    }

    MlArpg* arpg = (MlArpg*)calloc(1, sizeof(MlArpg));
    if (arpg == nullptr) {
        return false;
    }
    free(player->arpg_list[arpnum]);
    player->arpg_list[arpnum] = arpg;

    i32 arpentries = (i32)((chunk_len - 2) / 6);
    if (arpentries > 128) {
        arpentries = 128;
    }
    for (i32 i = 0; i < arpentries; i++) {
        arpg->data[i].note = ml_get_be_u8(ptr + 0);
        arpg->data[i].smpl = ml_get_be_u8(ptr + 1);
        ptr += 2;
        for (i32 j = 0; j < 2; j++) {
            arpg->data[i].fx[j] = ml_get_be_u16(ptr);
            ptr += 2;
        }
    }

    *mod += chunk_len;
    *len -= chunk_len;
    player->arpg_num++;
    return true;
}

static bool load_inst(MlPlayer* player, const u8** mod, u32* len) {
    u32 chunk_len = 0;
    if (!read_chunk_len(mod, len, &chunk_len)) {
        return false;
    }

    if (player->inst_num + 1 >= ML_MAX_INSTRUMENTS) {
        return false;
    }
    MlInst* inst = (MlInst*)calloc(1, sizeof(MlInst));
    if (inst == nullptr) {
        return false;
    }
    player->inst_list[player->inst_num + 1] = inst;

    if (*len < ML_INST_SIZEOF || *len < chunk_len) {
        return false;
    }

    const u8* p = *mod;
    memcpy(inst->title, p + ML_INST_TITLE, 32);
    inst->smpl.number = ml_get_be_u8(p + ML_INST_SMPL_NUMBER);
    inst->smpl.type = ml_get_be_u8(p + ML_INST_SMPL_TYPE);
    inst->smpl.length = ml_get_be_u16(p + ML_INST_SMPL_LENGTH);
    inst->smpl.rep_length = ml_get_be_u16(p + ML_INST_SMPL_REP_LENGTH);
    inst->smpl.fine_tune = (i16)ml_get_be_u16(p + ML_INST_FINE_TUNE);
    inst->smpl.semi_tone = (i16)ml_get_be_u16(p + ML_INST_SEMI_TONE);
    inst->smpl_start = ml_get_be_u16(p + ML_INST_SMPL_START);
    inst->smpl_rep_start = ml_get_be_u16(p + ML_INST_SMPL_REP_START);
    inst->volume = ml_get_be_u16(p + ML_INST_VOLUME);
    inst->transpose = ml_get_be_u8(p + ML_INST_TRANSPOSE);
    inst->slide_speed = ml_get_be_u8(p + ML_INST_SLIDE_SPEED);

    u8 bits = ml_get_be_u8(p + ML_INST_EFFECTS1);
    for (i32 i = 0; i < MlInstEffect_Transform; i++) {
        inst->effects[i] = (bits & 1) != 0;
        bits >>= 1;
    }
    bits = ml_get_be_u8(p + ML_INST_EFFECTS2);
    for (i32 i = MlInstEffect_Transform; i <= MlInstEffect_Filter; i++) {
        inst->effects[i] = (bits & 1) != 0;
        bits >>= 1;
    }

    inst->env.att_len = ml_get_be_u16(p + ML_INST_ENV_ATT_LEN);
    inst->env.dec_len = ml_get_be_u16(p + ML_INST_ENV_DEC_LEN);
    inst->env.sus_len = ml_get_be_u16(p + ML_INST_ENV_SUS_LEN);
    inst->env.rel_len = ml_get_be_u16(p + ML_INST_ENV_REL_LEN);
    inst->env.att_spd = (i16)ml_get_be_u16(p + ML_INST_ENV_ATT_SPD);
    inst->env.dec_spd = (i16)ml_get_be_u16(p + ML_INST_ENV_DEC_SPD);
    inst->env.sus_spd = (i16)ml_get_be_u16(p + ML_INST_ENV_SUS_SPD);
    inst->env.rel_spd = (i16)ml_get_be_u16(p + ML_INST_ENV_REL_SPD);
    inst->env.att_vol = ml_get_be_u16(p + ML_INST_ENV_ATT_VOL);
    inst->env.dec_vol = ml_get_be_u16(p + ML_INST_ENV_DEC_VOL);
    inst->env.sus_vol = ml_get_be_u16(p + ML_INST_ENV_SUS_VOL);
    inst->env.rel_vol = ml_get_be_u16(p + ML_INST_ENV_REL_VOL);

    read_inst_lfo(&inst->vib, p, ML_INST_VIB_DIR, ML_INST_VIB_WAVE_NUM, ML_INST_VIB_SPEED, ML_INST_VIB_DELAY,
                  ML_INST_VIB_ATK_SPD, ML_INST_VIB_ATTACK, ML_INST_VIB_DEPTH);
    read_inst_lfo(&inst->tre, p, ML_INST_TRE_DIR, ML_INST_TRE_WAVE_NUM, ML_INST_TRE_SPEED, ML_INST_TRE_DELAY,
                  ML_INST_TRE_ATK_SPD, ML_INST_TRE_ATTACK, ML_INST_TRE_DEPTH);

    inst->arp.table = ml_get_be_u16(p + ML_INST_ARP_TABLE);
    inst->arp.speed = ml_get_be_u8(p + ML_INST_ARP_SPEED);
    inst->arp.groove = ml_get_be_u8(p + ML_INST_ARP_GROOVE);

    inst->tra.env_tra_pha_fil_bits = ml_get_be_u8(p + ML_INST_ENV_TRA_PHA_FIL_BITS);
    memcpy(inst->tra.wave_nums, p + ML_INST_TRA_WAVE_NUMS, 5);
    READ_FX_RANGE(inst->tra, p, ML_INST_TRA);

    READ_FX_RANGE(inst->pha, p, ML_INST_PHA);
    inst->pha.type = ml_get_be_u16(p + ML_INST_PHA_TYPE);

    inst->mix.res_loo_bits = ml_get_be_u8(p + ML_INST_MIX_RES_LOO_BITS);
    inst->mix.wave_num = ml_get_be_u8(p + ML_INST_MIX_WAVE_NUM);
    READ_FX_RANGE(inst->mix, p, ML_INST_MIX);

    READ_FX_RANGE(inst->res, p, ML_INST_RES);
    inst->res.mix_res_fil_boost = ml_get_be_u8(p + ML_INST_MIX_RES_FIL_BOOST);
    inst->res.amp = ml_get_be_u8(p + ML_INST_RES_AMP);

    READ_FX_RANGE(inst->fil, p, ML_INST_FIL);
    inst->fil.type = ml_get_be_u8(p + ML_INST_FIL_TYPE);

    inst->loo.start = ml_get_be_u16(p + ML_INST_LOO_START);
    inst->loo.repeat = ml_get_be_u16(p + ML_INST_LOO_REPEAT);
    inst->loo.rep_end = ml_get_be_u16(p + ML_INST_LOO_REP_END);
    inst->loo.length = ml_get_be_u16(p + ML_INST_LOO_LENGTH);
    inst->loo.lp_step = ml_get_be_u16(p + ML_INST_LOO_LP_STEP);
    inst->loo.wait = ml_get_be_u16(p + ML_INST_LOO_WAIT);
    inst->loo.delay = ml_get_be_u16(p + ML_INST_LOO_DELAY);
    inst->loo.turns = ml_get_be_u16(p + ML_INST_LOO_TURNS);

    *mod += chunk_len;
    *len -= chunk_len;
    player->inst_num++;
    return true;
}

static bool load_smpl(MlPlayer* player, const u8** mod, u32* len) {
    u32 chunk_len = 0;
    if (!read_chunk_len(mod, len, &chunk_len) || *len < 6) {
        return false;
    }
    const u32 origlen = ml_get_be_u32(*mod + 0);
    const i8 cmdbyte = (i8)ml_get_be_u8(*mod + 4);
    *mod += 6;
    *len -= 6;

    if (player->smpl_num + 1 >= 256 || *len < ML_SMPL_SIZEOF || chunk_len < ML_SMPL_SIZEOF) {
        return false;
    }
    MlSmpl* smpl = (MlSmpl*)calloc(1, sizeof(MlSmpl));
    if (smpl == nullptr) {
        return false;
    }
    player->smpl_list[player->smpl_num + 1] = smpl;

    const u8* ptr = *mod;
    memcpy(smpl->title, ptr + ML_SMPL_TITLE, 32);
    smpl->number = (u8)(player->smpl_num + 1);
    smpl->type = ml_get_be_u8(ptr + ML_SMPL_TYPE);
    smpl->length = ml_get_be_u16(ptr + ML_SMPL_LENGTH);
    smpl->rep_length = ml_get_be_u16(ptr + ML_SMPL_REP_LENGTH);
    smpl->fine_tune = (i16)ml_get_be_u16(ptr + ML_SMPL_FINE_TUNE);
    smpl->semi_tone = (i16)ml_get_be_u16(ptr + ML_SMPL_SEMI_TONE);
    *mod += ML_SMPL_SIZEOF;
    *len -= ML_SMPL_SIZEOF;

    u32 samplen = origlen;
    if (origlen == 256) {
        samplen += 240;
    }

    f32* p_samp = (f32*)calloc(samplen > 0 ? samplen : 1, sizeof(f32));
    if (p_samp == nullptr) {
        return false;
    }
    smpl->f_data = p_samp;
    smpl->f_pointer = p_samp;
    smpl->data_len = samplen > 0 ? samplen : 1;

    const u32 smpl_ptr = ml_get_be_u32(ptr + ML_SMPL_POINTER);
    const u32 rep_ptr = ml_get_be_u32(ptr + ML_SMPL_REP_POINTER);
    u32 rep_offset = 0;
    if (rep_ptr >= smpl_ptr && (rep_ptr - smpl_ptr) < smpl->data_len) {
        rep_offset = rep_ptr - smpl_ptr;
    }
    smpl->f_rep_pointer = p_samp + rep_offset;
    if (((u32)smpl->length << 1) > smpl->data_len) {
        smpl->length = (u16)(smpl->data_len >> 1);
    }
    if (rep_offset + ((u32)smpl->rep_length << 1) > smpl->data_len) {
        smpl->rep_length = (u16)((smpl->data_len - rep_offset) >> 1);
    }

    const u32 packlen = chunk_len - ML_SMPL_SIZEOF;
    const u32 available = (*len < packlen) ? *len : packlen;

    if (origlen == packlen) {
        for (u32 i = 0; i < available; i++) {
            p_samp[i] = (f32)(i8)(*mod)[i] / 128.0f;
        }
    } else {
        ml_smpl_delta_depacker(*mod, cmdbyte, p_samp, origlen, available);
    }

    *mod += available;
    *len -= available;

    if (origlen == 256) {
        for (i32 i = 0; i < 256; i++) {
            if (p_samp[i] == -1.0f) {
                p_samp[i] = -127.0f / 128.0f;
            }
        }
        for (i32 i = 0; i < 240; i++) {
            p_samp[256 + i] = p_samp[i * 2];
        }
        smpl->octave_slices = 1;
    }

    player->smpl_num++;
    return true;
}

static bool load_info(MlPlayer* player, const u8** mod, u32* len) {
    u32 info_len = 0;
    if (!read_chunk_len(mod, len, &info_len) || *len < info_len) {
        return false;
    }

    const u8* info_ptr = *mod;
    u32 info_remain = info_len;

    struct {
        char* dst;
        i32 max_len;
    } fields[] = {
        { player->info_title, 64 },    { player->info_author, 64 },  { player->info_date, 16 },
        { player->info_duration, 16 }, { player->info_text[0], 64 }, { player->info_text[1], 64 },
        { player->info_text[2], 64 },  { player->info_text[3], 64 }, { player->info_text[4], 64 },
    };

    for (size_t f = 0; f < sizeof(fields) / sizeof(fields[0]); f++) {
        i32 copied = 0;
        bool found_null = false;
        while (info_remain > 0 && copied < fields[f].max_len) {
            const u8 c = *info_ptr++;
            info_remain--;
            if (c == 0) {
                found_null = true;
                break;
            }
            fields[f].dst[copied++] = (char)c;
        }
        fields[f].dst[copied] = '\0';
        if (!found_null) {
            while (info_remain > 0) {
                const u8 c = *info_ptr++;
                info_remain--;
                if (c == 0) {
                    break;
                }
            }
        }
    }

    *mod += info_len;
    *len -= info_len;
    return true;
}

static const struct {
    u32 id;
    MlChunkHandler handler;
} k_chunk_loaders[] = {
    { 0x4D4F444C, load_modl },  // MODL
    { 0x56455253, skip_chunk }, // VERS
    { 0x54554E45, load_tune },  // TUNE
    { 0x50415254, load_part },  // PART
    { 0x41525047, load_arpg },  // ARPG
    { 0x494E5354, load_inst },  // INST
    { 0x534D504C, load_smpl },  // SMPL
    { 0x494E464F, load_info },  // INFO
};

static MlChunkHandler find_chunk_loader(u32 id) {
    for (size_t i = 0; i < sizeof(k_chunk_loaders) / sizeof(k_chunk_loaders[0]); i++) {
        if (k_chunk_loaders[i].id == id) {
            return k_chunk_loaders[i].handler;
        }
    }
    return nullptr;
}

void ml_free_mod(MlPlayer* player) {
    for (i32 i = 0; i < ML_MAX_TUNES; i++) {
        MlTune* tune = player->tune_list[i];
        if (tune != nullptr) {
            for (i32 j = 0; j < ML_MAX_CHANNELS; j++) {
                free(tune->ch_ptrs[j]);
            }
            free(tune);
            player->tune_list[i] = nullptr;
        }
    }

    for (i32 i = 0; i < ML_EMPTY_PART_INDEX; i++) {
        free(player->part_list[i]);
        player->part_list[i] = nullptr;
    }

    for (i32 i = 0; i < 256; i++) {
        free(player->arpg_list[i]);
        player->arpg_list[i] = nullptr;
    }

    for (i32 i = 0; i < ML_MAX_INSTRUMENTS; i++) {
        free(player->inst_list[i]);
        player->inst_list[i] = nullptr;
    }

    for (i32 i = 0; i < 256; i++) {
        MlSmpl* smpl = player->smpl_list[i];
        if (smpl != nullptr) {
            free(smpl->f_data);
            free(smpl);
            player->smpl_list[i] = nullptr;
        }
    }

    player->tune_num = 0;
    player->part_num = 0;
    player->arpg_num = 0;
    player->inst_num = 0;
    player->smpl_num = 0;
    player->tune_ptr = nullptr;
    player->chan_num = 0;
    for (i32 i = 0; i < ML_MAX_CHANNELS; i++) {
        player->channel_buf[i]->chnl = nullptr;
    }
}

bool ml_load_mod(MlPlayer* player, const u8* mod, u32 len) {
    if (mod == nullptr || len < 4 || memcmp(mod, "MLED", 4) != 0) {
        return false;
    }

    mod += 4;
    len -= 4;

    while (len >= 4) {
        MlChunkHandler handler = nullptr;
        while (len >= 4) {
            handler = find_chunk_loader(ml_get_be_u32(mod));
            if (handler != nullptr) {
                break;
            }
            mod++;
            len--;
        }
        if (handler == nullptr) {
            break;
        }
        mod += 4;
        len -= 4;
        if (!handler(player, &mod, &len)) {
            return false;
        }
    }

    if (player->tune_num == 0) {
        return false;
    }

    for (i32 i = 1; i <= player->inst_num; i++) {
        MlInst* inst = player->inst_list[i];
        if (inst == nullptr) {
            continue;
        }
        for (i32 j = 1; j <= player->smpl_num; j++) {
            MlSmpl* smpl = player->smpl_list[j];
            if (smpl != nullptr && inst->smpl.number == smpl->number) {
                const u32 start_off = (u32)inst->smpl_start << 1;
                const u32 rep_off = (u32)inst->smpl_rep_start << 1;
                inst->smpl.f_pointer = (start_off < smpl->data_len) ? (smpl->f_pointer + start_off) : smpl->f_pointer;
                inst->smpl.f_rep_pointer = (rep_off < smpl->data_len) ? (smpl->f_pointer + rep_off) : smpl->f_pointer;
                const u32 eff_start = (start_off < smpl->data_len) ? start_off : 0;
                if (eff_start + ((u32)inst->smpl.length << 1) > smpl->data_len) {
                    inst->smpl.length = (u16)((smpl->data_len - eff_start) >> 1);
                }
                const u32 eff_rep = (rep_off < smpl->data_len) ? rep_off : 0;
                if (eff_rep + ((u32)inst->smpl.rep_length << 1) > smpl->data_len) {
                    inst->smpl.rep_length = (u16)((smpl->data_len - eff_rep) >> 1);
                }
                inst->smpl.octave_slices = (smpl->octave_slices && inst->smpl_start == 0) ? 1 : 0;
            }
        }
    }

    for (i32 i = 0; i < ML_EMPTY_PART_INDEX; i++) {
        if (player->part_list[i] == nullptr) {
            player->part_list[i] = (MlPart*)calloc(1, sizeof(MlPart));
        }
    }

    return true;
}
