// SPDX-License-Identifier: MIT
// Musicline playback engine, ring-buffer lifecycle, and public C API.

#include "musicline_internal.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

static u32 clamp_tick_size(u32 frames, i32 max_output_tick) {
    if (max_output_tick > 0 && frames > (u32)max_output_tick) {
        return (u32)max_output_tick;
    }
    return frames;
}

void ml_module_end_tune(MlPlayer* player) {
    player->int_mode = 0;
}

bool ml_module_is_song_end(const MlPlayer* player) {
    for (i32 i = 0; i < player->chan_num; i++) {
        if ((player->channels_on & (1 << i)) == 0) {
            continue;
        }
        if (player->channel_buf[i]->voice_off == 0) {
            return false;
        }
    }
    return true;
}

void ml_module_set_song_speed(MlPlayer* player, i32 bpm) {
    // NTSC CIA timing (715909 Hz / 14318 = 50.0006 Hz, matching Musicline's Mline116.asm timer table).
    const f64 output_rate = (f64)player->output_rate;
    if (bpm > 0) {
        const i32 timer_value_1 = 1789773;
        const f64 timer_value_3 = 715909.0;
        const i32 cia_timer_latch = timer_value_1 / bpm;
        const f64 ticks_per_sec = timer_value_3 / (f64)cia_timer_latch;
        player->samples_per_tick = output_rate / ticks_per_sec;
        if (player->current_tick_size == 0) {
            player->current_tick_size = clamp_tick_size((u32)player->samples_per_tick, player->max_output_tick);
        }
    }
}

bool ml_module_set_output_rate(MlPlayer* player, i32 rate) {
    if (rate <= 0) {
        rate = ML_INTERNAL_RATE;
    }
    if (rate == player->output_rate && player->ring_buf != nullptr && player->temp_buf != nullptr) {
        memset(player->ring_buf, 0, (size_t)player->rb_size * 2 * sizeof(f32));
        memset(player->temp_buf, 0, (size_t)player->max_output_tick * 2 * sizeof(f32));
        for (i32 i = 0; i < ML_MAX_CHANNELS; i++) {
            if (player->voice_ring[i] != nullptr) {
                memset(player->voice_ring[i], 0, (size_t)player->rb_size * sizeof(f32));
            }
            if (player->voice_temp[i] != nullptr) {
                memset(player->voice_temp[i], 0, (size_t)player->max_output_tick * sizeof(f32));
            }
        }
        player->read_pos = 0;
        player->write_pos = 0;
        ml_module_set_song_speed(player, player->tune_tmp);
        return true;
    }

    const i32 max_output_tick = (i32)ceil((f64)ML_MAX_INTERNAL_TICK * (f64)rate / (f64)ML_INTERNAL_RATE) + 16;
    const i32 rb_size = max_output_tick * 3;

    f32* ring_buf = (f32*)calloc((size_t)rb_size * 2, sizeof(f32));
    f32* temp_buf = (f32*)calloc((size_t)max_output_tick * 2, sizeof(f32));
    f32* voice_ring[ML_MAX_CHANNELS] = { 0 };
    f32* voice_temp[ML_MAX_CHANNELS] = { 0 };
    bool ok = ring_buf != nullptr && temp_buf != nullptr;
    for (i32 i = 0; ok && i < ML_MAX_CHANNELS; i++) {
        voice_ring[i] = (f32*)calloc((size_t)rb_size, sizeof(f32));
        voice_temp[i] = (f32*)calloc((size_t)max_output_tick, sizeof(f32));
        if (voice_ring[i] == nullptr || voice_temp[i] == nullptr) {
            ok = false;
        }
    }
    if (!ok) {
        free(ring_buf);
        free(temp_buf);
        for (i32 i = 0; i < ML_MAX_CHANNELS; i++) {
            free(voice_ring[i]);
            free(voice_temp[i]);
        }
        return false;
    }

    free(player->ring_buf);
    free(player->temp_buf);
    player->ring_buf = ring_buf;
    player->temp_buf = temp_buf;
    for (i32 i = 0; i < ML_MAX_CHANNELS; i++) {
        free(player->voice_ring[i]);
        free(player->voice_temp[i]);
        player->voice_ring[i] = voice_ring[i];
        player->voice_temp[i] = voice_temp[i];
    }

    player->output_rate = rate;
    player->max_output_tick = max_output_tick;
    player->rb_size = rb_size;

    for (i32 i = 0; i < ML_MAX_CHANNELS; i++) {
        player->p_mix_chord[i]->pitch = (f32)rate;
        ml_sfx_set_sample_rate(player->p_mix_chord[i], rate);
        ml_sfx_set_tick_capacity(player->p_mix_chord[i], player->max_output_tick);
    }
    ml_sfx_set_sample_rate(player->p_mix_chan, rate);
    ml_sfx_set_tick_capacity(player->p_mix_chan, player->max_output_tick);

    player->read_pos = 0;
    player->write_pos = 0;
    ml_module_set_song_speed(player, player->tune_tmp);
    return true;
}

static void set_vu_loop_start(MlSfx* sfx, const MlPlayInst* pi) {
    if (pi->vu_ws_rep_length <= 2) {
        sfx->loop_start = -1;
    } else {
        sfx->loop_start = (i32)(pi->vu_ws_rep_pointer - pi->vu_ws_pointer);
    }
}

void ml_module_update_channel(MlPlayer* player) {
    const i32 size = (i32)player->current_tick_size;
    MlChannel* chan = player->channel_buf[player->channel_num];
    const i32 i = (i32)player->channel_num * 16 + chan->inst_num * 4;
    const i32 j = (i32)player->channel_num;

    player->p_mix_chord[j]->volume /= 16.0f;
    player->p_channel[i]->volume /= 16.0f;

    MlPlayInst* pi = ml_channel_playing_inst(chan);

    if (pi->part_inst != 0 && pi->part_inst != player->p_channel[i]->sample) {
        player->p_channel[i]->sample = pi->part_inst;
    }
    if (player->p_channel[i]->sample > 0) {
        player->p_channel[i]->size = pi->vu_ws_length;
        player->p_channel[i]->loop_len = pi->vu_ws_rep_length;
        set_vu_loop_start(player->p_channel[i], pi);
        player->p_channel[i]->data = pi->vu_ws_pointer;
    }

    const bool play_bit_set = pi->play_bit0_was_set;
    const bool new_note = player->p_mix_chord[j]->new_note;

    if (new_note || play_bit_set) {
        if (new_note) {
            player->p_mix_chord[j]->mix = true;
            player->p_mix_chord[j]->new_note = false;
            player->p_channel[i]->mix = true;
        }
        player->p_channel[i]->add_pos = 0.0f;

        bool full_dma_restart = false;
        if (play_bit_set) {
            full_dma_restart = (pi->wave_or_sample == 0) || (pi->ws_number != pi->ws_number_old);
            pi->ws_number_old = pi->ws_number;

            if (player->play_mode != 0) {
                MlSoftMixChan* sm = &player->soft_mix_chan[player->channel_num];
                sm->pos = 0;
                sm->frac_acc = 0;
                sm->ended = false;
                sm->mix_ws_ptr = pi->ws_pointer;
                sm->mix_ws_len = (u32)pi->ws_length << 1;
            } else {
                player->p_channel[i]->pos = 0;
                player->p_channel[i]->add_pos = 0.0f;
                player->p_channel[i]->looping = false;

                if (full_dma_restart) {
                    set_vu_loop_start(player->p_channel[i], pi);
                } else {
                    player->p_channel[i]->loop_start = 0;
                    player->p_channel[i]->loop_len = player->p_channel[i]->size;
                }
            }
        }

        player->p_mix_chord[j]->old_volume = player->p_mix_chord[j]->volume;
        player->p_channel[i]->old_volume = player->p_channel[i]->volume;

        for (i32 k = 1; k <= 3; k++) {
            const f32 pit = player->p_channel[i + k]->pitch;
            ml_sfx_copy_values(player->p_channel[i + k], player->p_channel[i]);
            player->p_channel[i + k]->pitch = pit;
        }
    }

    if (player->play_mode != 0) {
        ml_soft_mix_resample(player, (i32)player->channel_num, player->channel_num >= 4);
        return;
    }

    player->p_mix_chord[j]->pos = 0;
    player->p_mix_chord[j]->add_pos = 0.0f;
    player->p_mix_chord[j]->pitch = (f32)player->output_rate;

    ml_sfx_store_mix(player->p_channel[i], player->p_mix_chord[j], size);
    for (i32 k = 1; k <= 3; k++) {
        if (player->p_channel[i + k]->pitch != 1.0f) {
            ml_sfx_normal_mix(player->p_channel[i + k], player->p_mix_chord[j], size);
        }
    }
}

static void clear_mix_buff(MlPlayer* player) {
    if (player->p_mix_chan->mix_buf == nullptr) {
        return;
    }
    i32 samples = (i32)player->current_tick_size * 2;
    assert(samples <= player->p_mix_chan->mix_buf_samples && "master mix buffer too small for this tick");
    if (samples > player->p_mix_chan->mix_buf_samples) {
        samples = player->p_mix_chan->mix_buf_samples;
    }
    if (samples > 0) {
        memset(player->p_mix_chan->mix_buf, 0, sizeof(f32) * (size_t)samples);
    }
    const i32 vlen = (i32)player->current_tick_size < player->max_output_tick ? (i32)player->current_tick_size
                                                                              : player->max_output_tick;
    if (vlen > 0) {
        for (i32 ch = 0; ch < ML_MAX_CHANNELS; ch++) {
            if (player->voice_temp[ch] != nullptr) {
                memset(player->voice_temp[ch], 0, sizeof(f32) * (size_t)vlen);
            }
        }
    }
}

static void play_tune(MlPlayer* player) {
    for (i32 i = 0; i < player->chan_num; i++) {
        player->channel_num = (u32)i;
        ml_channel_play_voice(player->channel_buf[i], player);
    }
}

static void play_dma_pass(MlPlayer* player, i32 i) {
    player->channel_num = (u32)i;
    MlChannel* chan = player->channel_buf[i];
    i32 numof = 1;
    if (numof < chan->inst_num_of) {
        numof = chan->inst_num_of;
    }
    const i32 saved_inst = chan->inst_num;
    for (i32 j = 0; j < numof; j++) {
        chan->inst_num = j;
        ml_inst_play_dma_and_mix(&chan->instrument[j], player);
    }
    chan->inst_num = saved_inst;
}

static void play_song_effects(MlPlayer* player) {
    if (player->play_mode != 0) {
        player->double_buf ^= 1;
        for (i32 p = 0; p < 4; p++) {
            memset(player->soft_mix_buf[p][player->double_buf], 0, sizeof(player->soft_mix_buf[p][player->double_buf]));
        }
        for (i32 ch = 0; ch < ML_MAX_CHANNELS; ch++) {
            memset(player->voice_soft_buf[ch][player->double_buf], 0,
                   sizeof(player->voice_soft_buf[ch][player->double_buf]));
        }
    }

    for (i32 i = 0; i < player->chan_num; i++) {
        player->channel_num = (u32)i;
        ml_channel_play_effects(player->channel_buf[i], player);
    }

    for (i32 i = 0; i < player->chan_num; i++) {
        play_dma_pass(player, i);
    }

    if (player->play_mode != 0) {
        const i32 size = (i32)player->current_tick_size;
        ml_soft_mix_finalize(player, size);
        player->p_mix_chan->song_speed = (u32)size;
        for (i32 pair = 0; pair < 4; pair++) {
            player->p_mix_chord[pair]->mix = true;
            ml_sfx_mix(player->p_mix_chord[pair], player->p_mix_chan);
        }
    }
}

static void play_music(MlPlayer* player) {
    if (player->int_mode == 0) {
        return;
    }

    clear_mix_buff(player);

    if (player->play_tune >= 2) {
        player->play_tune--;
        play_song_effects(player);
        return;
    }

    play_tune(player);
    play_song_effects(player);
    ml_loop_check_state(player);
}

static void save_float_data(MlPlayer* player, u32 len) {
    if (player->p_mix_chan->mix_buf == nullptr) {
        return;
    }
    for (u32 i = 0; i < len * 2; i++) {
        // SaveData in C++ scales fval * 16384.0f to s16 [-32768, 32767] -> * 0.5f in [-1, 1] float.
        f32 fval = player->p_mix_chan->mix_buf[i] * 0.5f;
        if (fval > 1.0f) {
            fval = 1.0f;
        } else if (fval < -1.0f) {
            fval = -1.0f;
        }
        player->temp_buf[i] = fval;
    }
}

static bool init_tune(MlPlayer* player, u32 num) {
    if (num >= player->tune_num || player->tune_list[num] == nullptr) {
        return false;
    }

    MlTune* tune = player->tune_list[num];
    player->tune_ptr = tune;
    player->channels_on = 0xff;
    player->tune_pos = 0;
    player->led_filter = true;
    player->play_bits = 0;
    player->play_tune = 2;
    player->master_vol = (u16)(tune->volume << 4);
    player->song_num = (u16)num;
    player->chan_num = tune->channels;
    player->play_mode = tune->play_mode;

    if (player->play_mode == 0 && player->chan_num > 4) {
        player->chan_num = 4;
    }

    player->tune_tmp = tune->tempo;
    ml_module_set_song_speed(player, player->tune_tmp);

    if (player->play_mode != 0) {
        player->double_buf = 0;
        memset(player->soft_mix_buf, 0, sizeof(player->soft_mix_buf));
        memset(player->voice_soft_buf, 0, sizeof(player->voice_soft_buf));
    }

    for (i32 i = 0; i < player->chan_num; i++) {
        MlChannel* chan = player->channel_buf[i];
        ml_channel_clear(chan);
        chan->c_volume = 64 * 16;

        for (i32 j = 0; j < ML_INST_SLOTS; j++) {
            ml_inst_init(&chan->instrument[j]);
            chan->instrument[j].pch_sld_to_note = -1;
            chan->instrument[j].sfx_ptr = player->p_channel[i * 16 + j * 4];
        }

        chan->tune_pos = 0;
        chan->part_pos = 0;
        chan->voice_off = 0;
        chan->channel_off = ((player->channels_on & (1 << i)) == 0) ? 1 : 0;

        player->tune_spd = tune->speed;
        chan->spd = player->tune_spd;
        player->tune_grv = tune->groove;
        chan->grv = player->tune_grv;
        chan->part_grv = (chan->grv == 0) ? 0 : 1;
        chan->spd_cnt = 1;
        chan->chnl = tune->ch_ptrs[i];
    }

    player->loop_detected = false;
    player->loop_reported = false;
    player->tick_accum = 0.0;
    player->read_pos = 0;
    player->write_pos = 0;
    ml_loop_seen_clear(player);

    player->int_mode = 1;
    player->play = false;
    play_tune(player);
    player->play = true;

    return true;
}

// Public API

bool ml_probe(const u8* data, size_t size) {
    return data != nullptr && size >= 4 && memcmp(data, "MLED", 4) == 0;
}

MlPlayer* ml_create(const u8* data, size_t size) {
    if (!ml_probe(data, size)) {
        return nullptr;
    }

    ml_tables_init();

    MlPlayer* player = (MlPlayer*)calloc(1, sizeof(MlPlayer));
    if (player == nullptr) {
        return nullptr;
    }

    for (i32 i = 0; i < ML_MAX_CHANNELS; i++) {
        player->channel_buf[i] = (MlChannel*)calloc(1, sizeof(MlChannel));
        if (player->channel_buf[i] == nullptr) {
            ml_destroy(player);
            return nullptr;
        }
    }

    for (i32 i = 0; i < ML_MAX_CHANNELS * 4 * 4; i++) {
        player->p_channel[i] = (MlSfx*)calloc(1, sizeof(MlSfx));
        if (player->p_channel[i] == nullptr) {
            ml_destroy(player);
            return nullptr;
        }
        ml_sfx_init(player->p_channel[i], 0, false, false);
        player->p_channel[i]->size = 0;
    }

    for (i32 i = 0; i < ML_MAX_CHANNELS; i++) {
        player->p_mix_chord[i] = (MlSfx*)calloc(1, sizeof(MlSfx));
        if (player->p_mix_chord[i] == nullptr) {
            ml_destroy(player);
            return nullptr;
        }
        ml_sfx_init(player->p_mix_chord[i], ML_MAX_INTERNAL_TICK, true, false);
        player->p_mix_chord[i]->volume = 1.0f;
        player->p_mix_chord[i]->old_volume = 1.0f;
        player->p_mix_chord[i]->pitch = (f32)ML_INTERNAL_RATE;
        const i32 ch = i % 4;
        player->p_mix_chord[i]->pan = (ch == 0 || ch == 3) ? 0.0f : 1.0f;
    }

    player->p_mix_chan = (MlSfx*)calloc(1, sizeof(MlSfx));
    if (player->p_mix_chan == nullptr) {
        ml_destroy(player);
        return nullptr;
    }
    ml_sfx_init(player->p_mix_chan, ML_MAX_INTERNAL_TICK, false, true);
    player->p_mix_chan->volume = 1.0f;
    player->p_mix_chan->old_volume = 1.0f;

    player->part_list[ML_EMPTY_PART_INDEX] = (MlPart*)calloc(1, sizeof(MlPart));
    if (player->part_list[ML_EMPTY_PART_INDEX] == nullptr) {
        ml_destroy(player);
        return nullptr;
    }
    player->part_list[ML_EMPTY_PART_INDEX]->data[0].note = 0;
    player->part_list[ML_EMPTY_PART_INDEX]->data[1].note = ML_NOTE_END_OF_PART;

    if (!ml_module_set_output_rate(player, ML_INTERNAL_RATE)) {
        ml_destroy(player);
        return nullptr;
    }

    ml_module_set_song_speed(player, 120);

    if (!ml_load_mod(player, data, (u32)size)) {
        ml_destroy(player);
        return nullptr;
    }

    if (ml_subsong_count(player) == 0) {
        ml_destroy(player);
        return nullptr;
    }

    return player;
}

void ml_destroy(MlPlayer* player) {
    if (player == nullptr) {
        return;
    }

    ml_free_mod(player);
    free(player->part_list[ML_EMPTY_PART_INDEX]);
    player->part_list[ML_EMPTY_PART_INDEX] = nullptr;

    for (i32 i = 0; i < ML_MAX_CHANNELS; i++) {
        if (player->channel_buf[i] != nullptr) {
            for (i32 j = 0; j < ML_INST_SLOTS; j++) {
                ml_sfx_release_buffers(&player->channel_buf[i]->instrument[j].sfx);
            }
            free(player->channel_buf[i]);
        }
    }

    for (i32 i = 0; i < ML_MAX_CHANNELS * 4 * 4; i++) {
        if (player->p_channel[i] != nullptr) {
            ml_sfx_release_buffers(player->p_channel[i]);
            free(player->p_channel[i]);
        }
    }

    for (i32 i = 0; i < ML_MAX_CHANNELS; i++) {
        if (player->p_mix_chord[i] != nullptr) {
            ml_sfx_release_buffers(player->p_mix_chord[i]);
            free(player->p_mix_chord[i]);
        }
    }

    if (player->p_mix_chan != nullptr) {
        ml_sfx_release_buffers(player->p_mix_chan);
        free(player->p_mix_chan);
    }

    free(player->seen_states);
    free(player->ring_buf);
    free(player->temp_buf);
    for (i32 i = 0; i < ML_MAX_CHANNELS; i++) {
        free(player->voice_ring[i]);
        free(player->voice_temp[i]);
    }
    free(player);
}

bool ml_start(MlPlayer* player, u32 subsong, u32 sample_rate) {
    if (player == nullptr) {
        return false;
    }
    const i32 tune_idx = ml_module_subsong_index(player, subsong);
    if (tune_idx < 0) {
        return false;
    }
    if (sample_rate == 0) {
        sample_rate = ML_INTERNAL_RATE;
    }
    if (!ml_module_set_output_rate(player, (i32)sample_rate)) {
        return false;
    }
    return init_tune(player, (u32)tune_idx);
}

void ml_set_hq_mode(MlPlayer* player, bool enabled) {
    if (player != nullptr) {
        player->hq_mode = enabled;
    }
}

bool ml_hq_mode(const MlPlayer* player) {
    return (player != nullptr) ? player->hq_mode : false;
}

MlRenderResult ml_render(MlPlayer* player, f32* stereo, u32 frames) {
    return ml_render_ex(player, stereo, nullptr, frames);
}

static void write_voice_ring(const MlPlayer* player, u32 dst_offset, u32 src_offset, u32 count) {
    for (u32 v = 0; v < ML_MAX_CHANNELS; v++) {
        if (player->voice_ring[v] != nullptr && player->voice_temp[v] != nullptr) {
            memcpy(player->voice_ring[v] + dst_offset, player->voice_temp[v] + src_offset, (size_t)count * sizeof(f32));
        }
    }
}

MlRenderResult ml_render_ex(MlPlayer* player, f32* stereo, f32* const* voices, u32 frames) {
    MlRenderResult result = { 0 };
    if (player == nullptr || stereo == nullptr || frames == 0) {
        return result;
    }

    const u32 voice_count = ml_voice_count(player);
    memset(stereo, 0, (size_t)frames * 2 * sizeof(f32));
    if (voices != nullptr) {
        for (u32 v = 0; v < voice_count; v++) {
            memset(voices[v], 0, (size_t)frames * sizeof(f32));
        }
    }

    u32 w = player->write_pos;
    if (player->read_pos > w) {
        w += (u32)player->rb_size;
    }

    i32 hang_detect = 0;
    while ((w - player->read_pos) < frames) {
        hang_detect++;
        if (hang_detect > 10000) {
            break;
        }
        player->tick_accum += player->samples_per_tick;
        player->current_tick_size = (u32)player->tick_accum;
        player->tick_accum -= player->current_tick_size;
        player->current_tick_size = clamp_tick_size(player->current_tick_size, player->max_output_tick);

        play_music(player);

        ml_module_set_song_speed(player, player->tune_tmp);

        const u32 size = player->current_tick_size;
        player->p_mix_chan->old_volume = player->p_mix_chan->volume;
        ml_sfx_surround(player->p_mix_chan, (i32)size);
        save_float_data(player, size);

        f32* p = player->temp_buf;
        u32 remain = size;
        if ((player->write_pos + remain) >= (u32)player->rb_size) {
            const u32 num = (u32)player->rb_size - player->write_pos;
            memcpy(player->ring_buf + (size_t)player->write_pos * 2, p, (size_t)num * 2 * sizeof(f32));
            write_voice_ring(player, player->write_pos, 0, num);
            player->write_pos = 0;
            p += (size_t)num * 2;
            remain -= num;
            if (remain > 0) {
                memcpy(player->ring_buf, p, (size_t)remain * 2 * sizeof(f32));
                write_voice_ring(player, 0, num, remain);
            }
        } else if (remain > 0) {
            memcpy(player->ring_buf + (size_t)player->write_pos * 2, p, (size_t)remain * 2 * sizeof(f32));
            write_voice_ring(player, player->write_pos, 0, remain);
        }
        player->write_pos += remain;
        w = player->write_pos;
        if (player->read_pos > player->write_pos) {
            w += (u32)player->rb_size;
        }
    }

    for (u32 i = 0; i < frames; i++) {
        if (player->read_pos == (u32)player->rb_size) {
            player->read_pos = 0;
        }
        stereo[i * 2] = player->ring_buf[(size_t)player->read_pos * 2];
        stereo[i * 2 + 1] = player->ring_buf[(size_t)player->read_pos * 2 + 1];
        if (voices != nullptr) {
            const u32 active = (u32)player->chan_num < voice_count ? (u32)player->chan_num : voice_count;
            for (u32 v = 0; v < active; v++) {
                if (player->voice_ring[v] != nullptr) {
                    voices[v][i] = player->voice_ring[v][player->read_pos];
                }
            }
        }
        player->read_pos++;
    }

    result.frames = frames;
    if (player->loop_detected && !player->loop_reported) {
        result.looped = true;
        player->loop_reported = true;
    }
    if (player->int_mode == 0 || ml_module_is_song_end(player)) {
        result.ended = true;
    }
    return result;
}
