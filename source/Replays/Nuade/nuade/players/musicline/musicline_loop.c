// SPDX-License-Identifier: MIT
// Musicline loop-detection state hash table.

#include "musicline_internal.h"
#include <stdlib.h>

void ml_loop_seen_clear(MlPlayer* player) {
    if (player->seen_states != nullptr && player->seen_cap > 0) {
        memset(player->seen_states, 0, sizeof(MlSeenState) * player->seen_cap);
    }
    player->seen_count = 0;
}

static bool seen_states_find_or_insert(MlPlayer* player, u64 hash) {
    if (player->seen_cap == 0) {
        const u32 init_cap = 1024;
        player->seen_states = (MlSeenState*)calloc(init_cap, sizeof(MlSeenState));
        if (player->seen_states == nullptr) {
            return false;
        }
        player->seen_cap = init_cap;
    } else if ((player->seen_count + 1) * 4 >= player->seen_cap * 3) {
        const u32 new_cap = player->seen_cap * 2;
        MlSeenState* new_tbl = (MlSeenState*)calloc(new_cap, sizeof(MlSeenState));
        if (new_tbl != nullptr) {
            for (u32 i = 0; i < player->seen_cap; i++) {
                if (!player->seen_states[i].used) {
                    continue;
                }
                u32 idx = (u32)(player->seen_states[i].hash & (new_cap - 1));
                while (new_tbl[idx].used) {
                    idx = (idx + 1) & (new_cap - 1);
                }
                new_tbl[idx] = player->seen_states[i];
            }
            free(player->seen_states);
            player->seen_states = new_tbl;
            player->seen_cap = new_cap;
        } else {
            return false;
        }
    }

    const u32 mask = player->seen_cap - 1;
    u32 idx = (u32)(hash & mask);
    while (player->seen_states[idx].used) {
        if (player->seen_states[idx].hash == hash) {
            return true;
        }
        idx = (idx + 1) & mask;
    }

    player->seen_states[idx].hash = hash;
    player->seen_states[idx].used = true;
    player->seen_count++;
    return false;
}

void ml_loop_check_state(MlPlayer* player) {
    if (player->loop_detected) {
        return;
    }

    enum { BYTES_PER_CH = 7 };
    u8 state[ML_MAX_CHANNELS * BYTES_PER_CH];
    for (i32 i = 0; i < player->chan_num && i < ML_MAX_CHANNELS; i++) {
        const MlChannel* chan = player->channel_buf[i];
        state[i * BYTES_PER_CH + 0] = chan->tune_pos;
        state[i * BYTES_PER_CH + 1] = chan->part_pos;
        state[i * BYTES_PER_CH + 2] = chan->tune_jump_count;
        state[i * BYTES_PER_CH + 3] = chan->part_jmp_cnt;
        state[i * BYTES_PER_CH + 4] = chan->spd_cnt;
        state[i * BYTES_PER_CH + 5] = chan->tune_wait;
        state[i * BYTES_PER_CH + 6] = chan->part_grv;
    }
    for (i32 i = player->chan_num; i < ML_MAX_CHANNELS; i++) {
        for (i32 j = 0; j < BYTES_PER_CH; j++) {
            state[i * BYTES_PER_CH + j] = 0;
        }
    }

    u64 hash = 14695981039346656037ULL;
    for (i32 i = 0; i < ML_MAX_CHANNELS * BYTES_PER_CH; i++) {
        hash ^= state[i];
        hash *= 1099511628211ULL;
    }

    if (seen_states_find_or_insert(player, hash)) {
        player->loop_detected = true;
    }
}
