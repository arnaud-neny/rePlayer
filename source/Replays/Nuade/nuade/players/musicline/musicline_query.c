// SPDX-License-Identifier: MIT
// Musicline read-only tracker, subsong, and metadata queries.

#include "musicline_internal.h"

i32 ml_module_subsong_index(const MlPlayer* player, u32 subsong) {
    u32 count = 0;
    for (i32 i = 0; i < player->tune_num; i++) {
        if (player->tune_list[i] != nullptr && player->tune_list[i]->channels > 0) {
            if (count == subsong) {
                return i;
            }
            count++;
        }
    }
    return -1;
}

static const MlPart* order_part(const MlPlayer* player, u32 order, u32 channel) {
    if (player == nullptr || player->tune_ptr == nullptr || order >= ML_MAX_ORDERS
        || channel >= (u32)player->chan_num || channel >= ML_MAX_CHANNELS) {
        return nullptr;
    }
    const MlChnl* chnl = player->tune_ptr->ch_ptrs[channel];
    if (chnl == nullptr) {
        return nullptr;
    }
    const u16 fx = chnl->data[order].fx;
    if (ml_chli_iscom(fx) != 0) {
        return nullptr;
    }
    const u16 part_num = (u16)(((u16)ml_chli_command(fx) << 8) | ml_chli_data(fx));
    if (part_num >= ML_MAX_PARTS) {
        return nullptr;
    }
    return player->part_list[part_num];
}

static u32 part_row_count(const MlPart* part) {
    if (part == nullptr) {
        return ML_PART_SIZE;
    }
    for (u32 r = 0; r < ML_PART_SIZE; r++) {
        if (part->data[r].note == ML_NOTE_END_OF_PART) {
            return r > 0 ? r : 1;
        }
    }
    return ML_PART_SIZE;
}

u32 ml_active_channels(const MlPlayer* player) {
    if (player == nullptr) {
        return 0;
    }
    return (u32)player->chan_num;
}

u32 ml_order_rows(const MlPlayer* player, u32 order) {
    if (player == nullptr || player->tune_ptr == nullptr || order >= ML_MAX_ORDERS) {
        return 0;
    }
    u32 max_rows = 0;
    for (i32 ch = 0; ch < player->chan_num && ch < ML_MAX_CHANNELS; ch++) {
        const MlPart* part = order_part(player, order, (u32)ch);
        if (part != nullptr) {
            const u32 rows = part_row_count(part);
            if (rows > max_rows) {
                max_rows = rows;
            }
        }
    }
    return max_rows > 0 ? max_rows : ML_PART_SIZE;
}

MlPosition ml_position(const MlPlayer* player) {
    MlPosition pos = { 0 };
    if (player == nullptr || player->tune_ptr == nullptr || player->chan_num == 0) {
        return pos;
    }
    const MlChannel* chan = player->channel_buf[0];
    if (chan == nullptr) {
        return pos;
    }
    pos.order = chan->tune_pos_work;
    pos.pattern = chan->part_num;
    pos.row = chan->part_pos_work;
    pos.rows = ml_order_rows(player, pos.order);
    pos.speed = chan->spd;
    pos.tick = chan->spd > chan->spd_cnt ? (u32)(chan->spd - chan->spd_cnt) : 0;
    pos.tempo = player->tune_tmp;
    return pos;
}

MlVoiceState ml_voice_state(const MlPlayer* player, u32 channel) {
    MlVoiceState state = { .note = -1, .instrument = -1 };
    if (player == nullptr || channel >= (u32)player->chan_num || channel >= ML_MAX_CHANNELS) {
        return state;
    }
    const MlChannel* chan = player->channel_buf[channel];
    if (chan == nullptr) {
        return state;
    }
    const i32 slot = (chan->inst_num >= 0 && chan->inst_num < ML_INST_SLOTS) ? chan->inst_num : 0;
    const MlPlayInst* pi = &chan->instrument[slot];
    if (pi->old_note > 0 && pi->old_note < ML_NOTE_END_OF_PART) {
        state.note = (i32)pi->old_note - 1;
    }
    if (pi->old_inst > 0) {
        state.instrument = (i32)pi->old_inst;
    }
    state.order = chan->tune_pos_work;
    state.row = chan->part_pos_work;
    return state;
}

MlCell ml_pattern_cell(const MlPlayer* player, u32 order, u32 channel, u32 row) {
    MlCell cell = { 0 };
    if (row >= ML_PART_SIZE) {
        return cell;
    }
    const MlPart* part = order_part(player, order, channel);
    if (part == nullptr) {
        return cell;
    }
    // An end-of-part marker (127) terminates the part immediately, including at row 0.
    for (u32 r = 0; r <= row; r++) {
        if (part->data[r].note == ML_NOTE_END_OF_PART) {
            return cell;
        }
    }
    const MlPartLine* pline = &part->data[row];
    cell.note = pline->note;
    if ((pline->note & 0x80) == 0) {
        cell.inst = pline->inst;
    }
    bool has_primary_fx = false;
    for (i32 j = 0; j < ML_MAX_FX_CHANGES_PER_LINE && j < ML_MAX_FX; j++) {
        cell.fx[j] = pline->fx[j];
        if (!has_primary_fx && pline->fx[j] != 0) {
            cell.effect = (u8)(pline->fx[j] >> 8);
            cell.param = (u8)(pline->fx[j] & 0xff);
            has_primary_fx = true;
        }
    }
    return cell;
}

u32 ml_subsong_count(const MlPlayer* player) {
    if (player == nullptr) {
        return 0;
    }
    u32 count = 0;
    for (i32 i = 0; i < player->tune_num; i++) {
        if (player->tune_list[i] != nullptr && player->tune_list[i]->channels > 0) {
            count++;
        }
    }
    return count;
}

const char* ml_subsong_name(const MlPlayer* player, u32 subsong) {
    if (player == nullptr) {
        return nullptr;
    }
    const i32 idx = ml_module_subsong_index(player, subsong);
    if (idx < 0) {
        return nullptr;
    }
    return (const char*)player->tune_list[idx]->title;
}

u32 ml_voice_count(const MlPlayer* player) {
    if (player == nullptr) {
        return 0;
    }
    u32 max_ch = 0;
    for (i32 i = 0; i < player->tune_num; i++) {
        if (player->tune_list[i] != nullptr && player->tune_list[i]->channels > max_ch) {
            max_ch = player->tune_list[i]->channels;
        }
    }
    return max_ch > 0 ? max_ch : 4;
}

const char* ml_info_title(const MlPlayer* player) {
    return (player != nullptr) ? player->info_title : "";
}

const char* ml_info_author(const MlPlayer* player) {
    return (player != nullptr) ? player->info_author : "";
}

const char* ml_info_text(const MlPlayer* player, int index) {
    if (player == nullptr || index < 0 || index >= 5) {
        return "";
    }
    return player->info_text[index];
}
