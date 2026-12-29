#include "pretracker_internal.h"

#include <math.h>
#include <string.h>

// Paired octave decimation shift (max PT2_EXTRA_OCTAVES=2) and semitone compensation.
// Note: PreTracker2.exe's note-offset table drops 36 semitones at the top band while still
// capping decimation at 2 octaves; we intentionally cap both at 24 semitones (2 octaves) so
// top-band pitch compensation matches the 2 available decimated octave buffers.
typedef struct {
    u8 shift;
    u8 note_off;
} Pt2OctaveBand;

static const Pt2OctaveBand s_pt2_oct_bands[4] = {
    { 1, 12 }, // band 0: +1 octave
    { 2, 24 }, // band 1: +2 octaves
    { 2, 24 }, // band 2+: clamped to 2 decimated octaves (24 semitones)
    { 2, 24 },
};

// ============================================================================
// Shared Small Helpers
// ============================================================================

static inline u32 v2_wave_base(const PlayerState* player, u16 wave_idx) {
    return (u32)(player->wave_sample_table[wave_idx] - player->sample_buffer_ptr);
}

// Validate a wave's loop [loop_start, loop_end) scaled by octave shift against the octave's size.
// Returns true and writes bounded [out_start, out_len) if a valid >= 2 sample loop exists;
// returns false for empty/degenerate loops (caller should disable looping with loop_offset = 0xFFFF).
static inline bool v2_resolve_loop_window(const WaveInfoV2* wi, u8 shift,
                                          u16* out_start, u16* out_len) {
    u32 oct_size = (u32)wi->chipram >> shift;
    u32 start = (u32)wi->loop_start >> shift;
    u32 end = (u32)wi->loop_end >> shift;
    if (end > oct_size)
        end = oct_size;
    if (oct_size < 2 || start >= oct_size || end <= start || (end - start) < 2)
        return false;
    *out_start = (u16)start;
    *out_len = (u16)(end - start);
    return true;
}

static inline u16 v2_wave_oneshot_len(const WaveInfoV2* wi, u16 start_off) {
    if (wi->chipram < 2)
        return 0;
    if (start_off > wi->chipram - 2)
        return 2;
    return (u16)(wi->chipram - start_off);
}

static inline u32 v2_octave_offset(u16 chipram, u8 shift) {
    u32 offset = 0;
    u32 step = chipram;
    for (u8 k = 0; k < shift; k++) {
        offset += step;
        step >>= 1;
    }
    return offset;
}

static inline void v2_adsr_restart(Pt2ChannelState* v2) {
    v2->adsr_phase = ADSR_PHASE_ATTACK;
    v2->adsr_level = 0.0f;
}

// Decode Axy / 8xy volume slide parameter into signed 16-bit delta
// Matches PreTracker2.exe (0x43b5be, 0x43b6e5, 0x43b19c): nonzero low nibble ramps down.
static inline i16 v2_decode_vol_slide(u8 data) {
    if (data == 0)
        return 0;
    return (data & 0x0F) ? (i16)(-(i16)data) : (i16)(data >> 4);
}

// ============================================================================
// Helper: Vibrato (matches FUN_0043adcf & FUN_0043ae06)
// ============================================================================

static void v2_init_vibrato(Pt2ChannelState* v2, u8 delay_idx, u8 depth_idx, u8 speed_idx) {
    v2->vib_pos = 0;
    v2->vib_delay = (u16)(s_vib_delay_table[delay_idx & 0x0F] + 1);
    v2->vib_depth = (i16)s_vib_depth_table[depth_idx & 0x0F];
    v2->vib_speed = (i16)s_vib_speed_table[speed_idx & 0x0F];
}

static i16 v2_step_vibrato(Pt2ChannelState* v2) {
    if (v2->vib_delay != 0) {
        v2->vib_delay--;
        if (v2->vib_delay != 0)
            return 0;
        v2->vib_speed = (i16)((v2->vib_depth * v2->vib_speed) >> 4);
    }

    i16 depth = v2->vib_depth;
    i16 speed = v2->vib_speed;
    i16 pos = (i16)(v2->vib_pos + speed);
    if (pos > depth) {
        speed = (i16)(-speed);
        pos = depth;
        v2->vib_speed = speed;
    }
    if (pos < -depth) {
        speed = (i16)(-speed);
        pos = (i16)(-depth);
        v2->vib_speed = speed;
    }
    v2->vib_pos = pos;
    return (i16)(pos >> 3);
}

// ============================================================================
// Helper: Floating-point ADSR (matches FUN_0043ac5d)
// ============================================================================

static u16 v2_step_adsr(Pt2ChannelState* v2) {
    switch (v2->adsr_phase) {
        case ADSR_PHASE_ATTACK: {
            f32 inc = 1.0f / ((f32)v2->adsr_attack * 0.5f + 1.0f);
            v2->adsr_level += inc;
            if (v2->adsr_level >= 1.0f) {
                v2->adsr_level = 1.0f;
                v2->adsr_phase = (v2->adsr_sustain == 64) ? ADSR_PHASE_SUSTAIN : ADSR_PHASE_DECAY;
            }
            break;
        }
        case ADSR_PHASE_DECAY: {
            f32 mult = (f32)pow((f64)((f32)v2->adsr_decay * 0.99f / 255.0f), 0.25);
            f32 sus_level = (f32)v2->adsr_sustain * (1.0f / 64.0f);
            v2->adsr_level *= mult;
            if (v2->adsr_level <= sus_level) {
                v2->adsr_level = sus_level;
                v2->adsr_phase = ADSR_PHASE_SUSTAIN;
            }
            break;
        }
        case ADSR_PHASE_RELEASE: {
            f32 mult = (f32)pow((f64)((f32)v2->adsr_release * 0.99f / 255.0f), 0.25);
            v2->adsr_level *= mult;
            break;
        }
        case ADSR_PHASE_SUSTAIN:
        default:
            break;
    }

    i32 vol = (i32)(v2->adsr_level * 64.0f);
    if (vol < 0)
        vol = 0;
    if (vol > MAX_VOLUME)
        vol = MAX_VOLUME;
    return (u16)vol;
}

// ============================================================================
// Helper: Software Delay (matches FUN_0043b7da, b82b, b935, b98f, c4cb)
// ============================================================================

static void v2_sw_delay_finish_playback(Pt2ChannelState* v2) {
    if (v2->sw_delay_playing < 0 || !v2->sw_delay_slots)
        return;
    Pt2SwDelaySlot* slot = &v2->sw_delay_slots[v2->sw_delay_playing];
    slot->vol_scale *= slot->feedback;
    if (slot->vol_scale >= (1.0f / 64.0f)) {
        slot->play_pos = 0;
    } else {
        slot->active = 0;
    }
    v2->sw_delay_playing = -1;
}

static void v2_sw_delay_alloc_slot(Pt2ChannelState* v2, const InstrumentInfoV2* inst) {
    if (!v2->sw_delay_slots)
        return;

    int chosen = 0;
    if (v2->sw_delay_count < PT2_SW_DELAY_SLOTS) {
        bool found_free = false;
        for (int i = 0; i < v2->sw_delay_count; i++) {
            if (v2->sw_delay_slots[i].active == 0) {
                chosen = i;
                found_free = true;
                break;
            }
        }
        if (!found_free) {
            chosen = v2->sw_delay_count++;
        }
    } else {
        f32 min_vol = 1e30f;
        for (int i = 0; i < PT2_SW_DELAY_SLOTS; i++) {
            if (i != (int)v2->sw_delay_playing && v2->sw_delay_slots[i].vol_scale < min_vol) {
                min_vol = v2->sw_delay_slots[i].vol_scale;
                chosen = i;
            }
        }
    }

    Pt2SwDelaySlot* slot = &v2->sw_delay_slots[chosen];
    slot->active = 0;
    slot->recording = 0;
    slot->zero_vol_count = 0;
    slot->rec_len = 0;
    slot->rec_pos = 0;
    slot->play_pos = 0;

    if (inst != NULL && inst->delay_steps != 0 && inst->delay_volume != 0) {
        u8 dvol = inst->delay_volume > 63 ? 63 : inst->delay_volume;
        u8 dfb = inst->delay_feedback > 15 ? 15 : inst->delay_feedback;
        slot->vol_scale = (f32)dvol / 63.0f;
        slot->feedback = (f32)dfb / 15.0f;
        slot->tick_mode = inst->delay_flags & 1;
        slot->delay_total = inst->delay_steps;
        slot->delay_countdown = inst->delay_steps;
        slot->active = 1;
        slot->recording = 1;
    }
}

static void v2_sw_delay_on_note_trigger(Pt2ChannelState* v2, const InstrumentInfoV2* inst) {
    v2->note_off_countdown = 0;
    if (v2->sw_delay_playing >= 0 && v2->sw_delay_slots) {
        v2->sw_delay_slots[v2->sw_delay_playing].play_pos = 0;
        v2->sw_delay_playing = -1;
    }
    if (v2->sw_delay_slots) {
        for (int i = 0; i < v2->sw_delay_count; i++) {
            v2->sw_delay_slots[i].recording = 0;
        }
    }
    v2_sw_delay_alloc_slot(v2, inst);
}

static void v2_sw_delay_step(const SongState* song, PerChannelData* pcd, const u8* cell_data, u8 tick_mode) {
    Pt2ChannelState* v2 = &pcd->v2;
    if (!v2->sw_delay_slots)
        return;

    u8 note = cell_data ? (cell_data[0] & PITCH_CTRL_NOTE_MASK) : 0;

    // Decrement delay countdowns for matching mode
    for (int i = 0; i < v2->sw_delay_count; i++) {
        Pt2SwDelaySlot* slot = &v2->sw_delay_slots[i];
        if (slot->tick_mode == tick_mode && slot->active != 0 && slot->delay_countdown != 0) {
            slot->delay_countdown--;
        }
    }

    if (tick_mode == 0) {
        if (cell_data != NULL && note != 0 && note != NOTE_OFF_PITCH) {
            // Matches PreTracker2.exe 0x43ba08-0x43ba3b: decode row's instrument, falling back to current
            u8 cell_inst = (u8)(((cell_data[0] >> 3) & 0x10) | (cell_data[1] >> 4));
            const InstrumentInfoV2* target_inst = v2->inst_v2;
            if (cell_inst != 0 && cell_inst <= song->num_instruments) {
                target_inst = &song->inst_infos_v2[cell_inst - 1];
            }
            v2_sw_delay_on_note_trigger(v2, target_inst);
        }
        if (v2->sw_delay_playing >= 0) {
            Pt2SwDelaySlot* ps = &v2->sw_delay_slots[v2->sw_delay_playing];
            if (ps->play_pos >= ps->rec_len) {
                v2_sw_delay_finish_playback(v2);
            }
        }
        if (cell_data != NULL && (cell_data[0] != 0 || cell_data[1] != 0 || cell_data[2] != 0 || cell_data[3] != 0)) {
            goto reload_expired;
        }
    }

    // Try to start a ready software delay slot when none is currently playing
    if (v2->sw_delay_playing < 0) {
        int best = -1;
        f32 best_vol = -1.0f;
        for (int i = 0; i < v2->sw_delay_count; i++) {
            Pt2SwDelaySlot* slot = &v2->sw_delay_slots[i];
            if (slot->tick_mode == tick_mode && slot->active != 0 &&
                slot->delay_countdown == 0 && slot->rec_len != 0) {
                bool can_play = (tick_mode != 0) ||
                                (slot->recording == 0 && v2->adsr_level < slot->vol_scale);
                if (can_play && (best < 0 || slot->vol_scale > best_vol)) {
                    best = i;
                    best_vol = slot->vol_scale;
                }
            }
        }
        if (best >= 0) {
            v2->sw_delay_playing = (i8)best;
            v2->sw_delay_slots[best].play_pos = 0;
            v2->sw_delay_slots[best].delay_countdown = v2->sw_delay_slots[best].delay_total;
            for (int i = 0; i < v2->sw_delay_count; i++) {
                v2->sw_delay_slots[i].recording = 0;
            }
        }
    }

reload_expired:
    for (int i = 0; i < v2->sw_delay_count; i++) {
        Pt2SwDelaySlot* slot = &v2->sw_delay_slots[i];
        if (slot->tick_mode == tick_mode && slot->active != 0 && slot->delay_countdown == 0) {
            slot->delay_countdown = slot->delay_total;
            if (i != (int)v2->sw_delay_playing && slot->recording == 0) {
                slot->vol_scale *= slot->feedback;
                if (slot->vol_scale < (1.0f / 64.0f)) {
                    slot->active = 0;
                }
            }
        }
    }
}

static void v2_sw_delay_process_frame(PerChannelData* pcd) {
    Pt2ChannelState* v2 = &pcd->v2;
    if (!v2->sw_delay_slots)
        return;

    if (v2->sw_delay_playing < 0) {
        // Record current channel output into any active recording slots
        for (int i = 0; i < v2->sw_delay_count; i++) {
            Pt2SwDelaySlot* slot = &v2->sw_delay_slots[i];
            if (slot->recording == 0)
                continue;
            if (slot->rec_pos < PT2_SW_DELAY_FRAMES) {
                Pt2DelayFrame* df = &slot->frames[slot->rec_pos];
                df->period = pcd->out.period;
                df->length = pcd->out.length;
                df->loop_offset = pcd->out.loop_offset;
                df->sam_ptr_offset = pcd->out.sam_ptr_offset;
                df->volume = pcd->out.volume;
                slot->rec_pos++;
                slot->rec_len = slot->rec_pos;
                if (pcd->out.volume == 0) {
                    slot->zero_vol_count++;
                    if (slot->zero_vol_count > 1) {
                        slot->recording = 0;
                    }
                } else {
                    slot->zero_vol_count = 0;
                }
            } else {
                slot->recording = 0;
            }
        }
    } else {
        Pt2SwDelaySlot* slot = &v2->sw_delay_slots[v2->sw_delay_playing];
        if (slot->play_pos >= slot->rec_len) {
            v2_sw_delay_finish_playback(v2);
        }
        if (v2->sw_delay_playing >= 0) {
            Pt2DelayFrame* df = &slot->frames[slot->play_pos];
            f32 scaled_f = (f32)df->volume * slot->vol_scale;
            if (!(scaled_f > 0.0f))
                scaled_f = 0.0f;
            if (scaled_f > (f32)MAX_VOLUME)
                scaled_f = (f32)MAX_VOLUME;
            pcd->out.period = df->period;
            pcd->out.sam_ptr_offset = df->sam_ptr_offset;
            pcd->out.length = df->length;
            pcd->out.loop_offset = df->loop_offset;
            pcd->out.trigger = (slot->play_pos == 0) ? 1 : 0;
            pcd->out.volume = (u8)(i32)scaled_f;
            slot->play_pos++;
        }
    }
}

// ============================================================================
// Subloop & Wave Activation (matches FUN_0043bf15, c272, c2d6)
// ============================================================================

static void v2_advance_subloop(Pt2ChannelState* v2) {
    const WaveInfoV2* wi = v2->wave_v2;
    if (!wi)
        return;

    if (v2->subloop_wait > 1) {
        v2->subloop_wait--;
        return;
    }

    u8 wait_val = wi->subloop_wait;
    v2->subloop_wait = wait_val;

    if (v2->subloop_dir <= 0) {
        i32 next_pos = v2->subloop_pos - (i32)wi->subloop_step;
        i32 limit = (i32)wi->loop_start;
        if (limit - next_pos < 0) {
            v2->subloop_pos = next_pos;
            return;
        }
        v2->subloop_pos = limit;
        v2->subloop_dir = 1;
        if (limit == next_pos && wait_val > 0) {
            v2->subloop_wait = (u16)(wait_val - 1);
        }
    } else {
        i32 next_pos = v2->subloop_pos + (i32)wi->subloop_step;
        i32 limit = (i32)wi->loop_end;
        if (next_pos > limit) {
            limit = (i32)wi->chipram;
        }
        i32 space = limit - (next_pos + (i32)wi->subloop_len);
        if (space > 0) {
            v2->subloop_pos = next_pos;
            return;
        }
        v2->subloop_pos = next_pos + space;
        if (v2->subloop_pos < 0)
            v2->subloop_pos = 0;
        v2->subloop_dir = -1;
        if (space == 0 && wait_val > 0) {
            v2->subloop_wait = (u16)(wait_val - 1);
        }
    }
}

static void v2_trigger_oneshot_or_loop(PlayerState* player, PerChannelData* pcd,
                                       const WaveInfoV2* wi, u16 start_off, u16 wave_idx, bool is_loop) {
    u32 base = v2_wave_base(player, wave_idx);
    u16 chipram = wi->chipram;
    if (chipram < 2)
        chipram = 2;
    if (start_off > chipram - 2)
        start_off = (u16)(chipram - 2);

    pcd->out.trigger = 1;
    pcd->out.sam_ptr_offset = base + start_off;
    u16 lstart, llen;
    if (!is_loop || !v2_resolve_loop_window(wi, 0, &lstart, &llen)) {
        pcd->out.length = v2_wave_oneshot_len(wi, start_off);
        pcd->out.loop_offset = 0xFFFF;
    } else {
        u16 end = wi->loop_end > start_off ? wi->loop_end : chipram;
        if (end > chipram)
            end = chipram;
        i32 len = (i32)end - (i32)start_off;
        if (len < 2)
            len = 2;
        if ((u32)start_off + (u32)len > chipram)
            len = (i32)(chipram - start_off);
        pcd->out.length = (u16)len;
        pcd->out.loop_offset = 0;
    }
}

static void v2_select_wave(PlayerState* player, PerChannelData* pcd, int wave_idx, bool sync) {
    SongState* song = player->my_song;
    Pt2ChannelState* v2 = &pcd->v2;

    int final_wave = wave_idx + (int)v2->add_wave_once + (int)v2->add_wave_override;
    if (v2->add_wave_override != 0) {
        v2->add_wave_override_cnt++;
    }
    if (final_wave < 0)
        final_wave = 0;
    if (final_wave >= song->num_waves)
        final_wave = song->num_waves - 1;
    if (final_wave < 0)
        return;

    pcd->inst_wave_num = (u16)final_wave;
    v2->add_wave_once = 0;
    const WaveInfoV2* wi = &song->waveinfo_v2[final_wave];
    v2->wave_v2 = wi;

    if (wi->subloop_len == 0 || wi->loop_mode != PT2_LOOP_SUBLOOP) {
        u16 start_off = wi->loop_offset;
        if (pcd->wave_offset != 0) {
            start_off = (u16)pcd->wave_offset << 7;
            if (start_off > wi->chipram)
                start_off = wi->chipram;
        }
        v2_trigger_oneshot_or_loop(player, pcd, wi, start_off, (u16)final_wave,
                                   wi->loop_mode == PT2_LOOP_LOOP);
        v2->subloop_wait = 2;
    } else {
        pcd->out.loop_offset = 0;
        pcd->out.trigger = 1;
        pcd->out.sam_ptr_offset = v2_wave_base(player, (u16)final_wave);
    }

    if (wi->loop_mode == PT2_LOOP_SUBLOOP) {
        if (!sync) {
            if (v2->subloop_pos > (i32)wi->chipram) {
                v2->subloop_dir = 1;
            }
            v2->subloop_wait = 0;
            // Intentionally allow signed negative pre-step so the same-tick v2_advance_subloop
            // restores position 0 when subloop_pos < subloop_step (matches 0x43c3e2).
            v2->subloop_pos -= (i32)wi->subloop_step;
        } else {
            v2->subloop_wait = (u16)wi->subloop_wait + 1;
            v2->subloop_pos = (i32)wi->loop_offset;
            v2->subloop_dir = 1;
        }
        if (v2->subloop_pos + (i32)wi->subloop_len > (i32)wi->chipram) {
            v2->subloop_wait = 0;
            v2_advance_subloop(v2);
        }
    }
}

// ============================================================================
// Instrument Loading & Reset (matches FUN_0043b2b5 & FUN_0043b22e)
// ============================================================================

static void v2_reset_channel_for_inst(SongState* song, PerChannelData* pcd, u8 inst_num) {
    if (inst_num == 0 || inst_num > song->num_instruments)
        return;

    Pt2ChannelState* v2 = &pcd->v2;
    const InstrumentInfoV2* new_inst = &song->inst_infos_v2[inst_num - 1];
    if (v2->inst_v2 != new_inst && v2->add_wave_override_cnt != 0) {
        v2->add_wave_override = 0;
        v2->add_wave_override_cnt = 0;
    }

    pcd->inst_pitch_pinned = 0;
    v2->vib_override = 0;
    v2->inst_vol_slide = 0;
    v2->pat_vol_slide = 0;
    pcd->pat_portamento_dest = 0;
    pcd->pat_pitch_slide = 0;
    pcd->pat_2nd_inst_num4 = 0;
    pcd->pat_2nd_inst_delay = 0;
    pcd->wave_offset = 0;
    pcd->track_delay_offset = 0xFF;
    pcd->inst_wave_num = 0xFF;
    pcd->inst_sel_arp_note = 0;
    pcd->inst_curr_port_pitch = 0;
    pcd->inst_note_pitch = 0;
    pcd->inst_pitch_slide = 0;
    pcd->pat_vol = MAX_VOLUME;
    pcd->loaded_inst_vol = MAX_VOLUME;
    pcd->inst_vol = MAX_VOLUME;
    pcd->inst_pitch = 0x10;
    pcd->inst_step_pos = 0;
    pcd->inst_speed_stop = 1;
    pcd->inst_line_ticks = 0;
    v2->inst_v2 = new_inst;
    pcd->inst_num4 = inst_num;
    pcd->new_inst_num = inst_num;
}

static void v2_apply_new_inst(SongState* song, PerChannelData* pcd, u8 inst_num) {
    if (inst_num == 0 || inst_num > song->num_instruments)
        return;

    Pt2ChannelState* v2 = &pcd->v2;
    const InstrumentInfoV2* inst = &song->inst_infos_v2[inst_num - 1];

    pcd->loaded_inst_vol = (u8)pcd->inst_vol;
    v2->inst_vol_default = inst->volume;
    pcd->inst_num4 = inst_num;
    v2->inst_v2 = inst;
    v2->arp_countdown = 0;
    v2->arp_speed = inst->arp_speed;
    v2_adsr_restart(v2);
    v2->adsr_attack = inst->adsr_attack;
    v2->adsr_decay = inst->adsr_decay;
    v2->adsr_sustain = inst->adsr_sustain;
    v2->adsr_release = inst->adsr_release;

    if (!v2->vib_override) {
        v2_init_vibrato(v2, inst->vibrato_delay, inst->vibrato_depth, inst->vibrato_speed);
    }
}

// ============================================================================
// Pattern Processing (matches FUN_0043b704, b371, b7bd, bc5e)
// ============================================================================

static void v2_update_line_ticks_from_speed(PlayerState* player, u8 raw_speed) {
    u8 ticks = raw_speed;
    if (raw_speed > MAX_SPEED) {
        ticks = (player->pat_curr_row & 1) ? (raw_speed & 0x0F) : (raw_speed >> 4);
        if (ticks == 0)
            ticks = 1;
    }
    player->pat_line_ticks = ticks;
}

static void v2_advance_pending_pattern(SongState* song, PerChannelData* pcd) {
    Pt2ChannelState* v2 = &pcd->v2;

    if (v2->note_off_countdown > 0) {
        v2->note_off_countdown--;
        if (v2->note_off_countdown <= 0) {
            v2->adsr_phase = ADSR_PHASE_RELEASE;
        }
    }

    if (pcd->pat_2nd_inst_num4 != 0) {
        if (pcd->pat_2nd_inst_delay == 0) {
            i16 saved_port = pcd->inst_curr_port_pitch;
            v2_reset_channel_for_inst(song, pcd, pcd->pat_2nd_inst_num4);
            pcd->pat_2nd_inst_num4 = 0;
            pcd->inst_curr_port_pitch = saved_port;
        } else {
            pcd->pat_2nd_inst_delay--;
        }
    }

    if (pcd->pat_portamento_dest != 0) {
        i16 curr = pcd->inst_curr_port_pitch;
        i16 dest = pcd->pat_portamento_dest;
        i16 speed = (i16)(u16)pcd->pat_portamento_speed;
        if (curr < dest) {
            curr = (i16)(curr + speed);
            if (curr > dest) {
                curr = dest;
                pcd->pat_portamento_dest = 0;
            }
        } else {
            curr = (i16)(curr - speed);
            if (curr < dest) {
                curr = dest;
                pcd->pat_portamento_dest = 0;
            }
        }
        pcd->inst_curr_port_pitch = curr;
    }

    if (v2->pat_vol_slide != 0) {
        i32 vol = (i32)pcd->pat_vol + (i32)v2->pat_vol_slide;
        if (vol < 0)
            vol = 0;
        if (vol > MAX_VOLUME)
            vol = MAX_VOLUME;
        pcd->pat_vol = (u8)vol;
    }
}

static void v2_apply_pattern_cmd(PlayerState* player, PerChannelData* pcd, u8 cmd, u8 data) {
    Pt2ChannelState* v2 = &pcd->v2;

    switch (cmd) {
        case PAT_CMD_SLIDE_UP:
            pcd->pat_pitch_slide = (i16)data;
            v2->last_pitch_slide = (i16)data;
            break;
        case PAT_CMD_SLIDE_DOWN:
            pcd->pat_pitch_slide = (i16)(-(i16)data);
            v2->last_pitch_slide = (i16)(-(i16)data);
            break;
        case PAT_CMD_SET_VIBRATO:
            v2_init_vibrato(v2, 0, data & 0x0F, data >> 4);
            v2->vib_override = 1;
            break;
        case PAT_CMD_TRACK_DELAY: {
            if (pcd->channel_num >= NUM_CHANNELS - 1)
                break;
            PerChannelData* next_pcd = &player->channeldata[pcd->channel_num + 1];
            for (int i = 0; i < MAX_TRACK_DELAY; i++) {
                next_pcd->track_delay_buffer[i].volume = 0;
            }
            if (data == 0) {
                pcd->track_delay_steps = 0xFF;
            } else {
                pcd->track_delay_steps = (u8)((data & 0x0F) * 2);
                pcd->track_delay_vol16 = data >> 4;
            }
            break;
        }
        case PAT_CMD_VOL_SLIDE_REPEAT:
            if (data != 0) {
                v2->pat_vol_slide = v2_decode_vol_slide(data);
            }
            if (v2->last_pitch_slide != 0) {
                pcd->pat_pitch_slide = v2->last_pitch_slide;
            }
            break;
        case PAT_CMD_SET_WAVE_OFFSET:
            pcd->wave_offset = data;
            break;
        case PAT_CMD_VOLUME_RAMP:
            if (data != 0) {
                v2->pat_vol_slide = v2_decode_vol_slide(data);
            }
            break;
        case PAT_CMD_POSITION_JUMP:
            player->next_pat_pos = data;
            break;
        case PAT_CMD_SET_VOLUME:
            pcd->pat_vol = data > MAX_VOLUME ? MAX_VOLUME : data;
            break;
        case PAT_CMD_PATTERN_BREAK:
            player->next_pat_row = data;
            break;
        case PAT_CMD_SET_SPEED: {
            u8 raw_cadence = (player->pat_curr_row & 1) ? player->pat_speed_odd : player->pat_speed_even;
            u8 prev_cadence = raw_cadence != 0 ? raw_cadence : 1;
            player->raw_speed_v2 = data;
            if (data == 0) {
                // Preserve pre-stop cadence in pat_speed_even/odd so post-F00 step-synced
                // software delay echoes continue at the song's last row cadence.
                player->pat_speed_even = prev_cadence;
                player->pat_speed_odd = prev_cadence;
                player->pat_line_ticks = 0;
                player->pat_stopped = 0;
                player->songend_detected = 1;
                for (int c = 0; c < NUM_CHANNELS; c++) {
                    player->channeldata[c].v2.sw_delay_step_timer = prev_cadence;
                }
            } else {
                if (data <= MAX_SPEED) {
                    player->pat_speed_even = data;
                    player->pat_speed_odd = data;
                } else {
                    player->pat_speed_even = (data >> 4) ? (data >> 4) : 1;
                    player->pat_speed_odd = (data & 0x0F) ? (data & 0x0F) : 1;
                }
                v2_update_line_ticks_from_speed(player, data);
                player->pat_stopped = 1;
            }
            break;
        }
        default:
            break;
    }
}

static void v2_apply_pattern_row(PlayerState* player, PerChannelData* pcd,
                                 const u8* cell, i8 pitch_shift) {
    SongState* song = player->my_song;
    Pt2ChannelState* v2 = &pcd->v2;

    u8 note = cell[0] & PITCH_CTRL_NOTE_MASK;
    u8 inst = (u8)(((cell[0] >> 3) & 0x10) | (cell[1] >> 4));
    bool has_arp = (cell[0] & PITCH_CTRL_HAS_ARP) != 0;
    u8 cmd = cell[1] & 0x0F;
    u8 data = cell[2];
    bool note_off_flag = (cell[3] & 1) != 0;

    if (inst != 0 && note == 0) {
        pcd->pat_vol = pcd->loaded_inst_vol;
        if (inst <= song->num_instruments && v2->inst_v2 == &song->inst_infos_v2[inst - 1]) {
            v2_adsr_restart(v2);
        }
    }

    v2->vib_override = 0;
    if (has_arp) {
        if (cmd != 0 || data != 0) {
            pcd->arp_notes[0] = cmd;
            pcd->arp_notes[1] = data >> 4;
            pcd->arp_notes[2] = data & 0x0F;
        }
        cmd = 0xFF;
    }

    u8 second_inst = 0;
    u8 trigger_inst = inst;

    if (cmd == PAT_CMD_PLAY_2ND_INST && data != 0) {
        trigger_inst = data & 0x0F;
        second_inst = inst;
        if (note == 0) {
            note = 1;
        }
    } else if (cmd == PAT_CMD_ADD_WAVE) {
        if (data != 0) {
            v2->add_wave_once = data;
        }
    } else if (cmd == PAT_CMD_ADD_WAVE_OVERRIDE) {
        v2->add_wave_override = data;
        if (data == 0) {
            v2->add_wave_override_cnt = 0;
        }
    }

    if (note == NOTE_OFF_PITCH) {
        v2->adsr_phase = ADSR_PHASE_RELEASE;
    } else if (note != 0) {
        if (trigger_inst != 0 && cmd != PAT_CMD_TONE_PORTAMENTO) {
            v2_reset_channel_for_inst(song, pcd, trigger_inst);
        }
        i16 target_pitch = (i16)(((i32)note + (i32)pitch_shift) * 16);
        if (!has_arp) {
            memset(pcd->arp_notes, 0, sizeof(pcd->arp_notes));
        }
        if (cmd == PAT_CMD_TONE_PORTAMENTO) {
            pcd->pat_portamento_dest = (i16)(target_pitch + 0x10);
            pcd->inst_curr_port_pitch = (i16)(pcd->inst_curr_port_pitch + pcd->inst_pitch);
            pcd->inst_pitch = 0;
            if (data != 0) {
                pcd->pat_portamento_speed = data;
            }
        } else {
            pcd->inst_curr_port_pitch = target_pitch;
            pcd->inst_pitch = 0x10;
            pcd->pat_portamento_dest = 0;
        }
    }

    if (note_off_flag) {
        v2->note_off_countdown = 1;
    }

    if (second_inst != 0) {
        pcd->pat_2nd_inst_num4 = second_inst;
        pcd->pat_2nd_inst_delay = data >> 4;
    }

    v2->pat_vol_slide = 0;
    pcd->pat_pitch_slide = 0;

    if (!has_arp) {
        v2_apply_pattern_cmd(player, pcd, cmd, data);
    }
}

static const u8* v2_get_cell_ptr(const SongState* song, const PlayerState* player, int ch, i8* pitch_shift) {
    if (song->curr_pat_pos >= song->pat_pos_len)
        return NULL;
    const u8* pos_ptr = song->pos_data_adr + ((u32)song->curr_pat_pos * 4 + (u32)ch) * 2;
    u8 pat_num = pos_ptr[0];
    if (pitch_shift)
        *pitch_shift = (i8)pos_ptr[1];
    if (pat_num == 0 || pat_num > song->num_patterns || player->pat_curr_row >= song->num_steps)
        return NULL;
    const u8* pat_base = song->pattern_table[pat_num - 1];
    if (!pat_base)
        return NULL;
    return pat_base + (u32)player->pat_curr_row * 4;
}

static void v2_advance_song_position(PlayerState* player) {
    SongState* song = player->my_song;

    if (!player->pat_stopped || player->pat_line_ticks == 0)
        return;

    player->pat_line_ticks--;
    if (player->pat_line_ticks != 0)
        return;

    for (int ch = 0; ch < NUM_CHANNELS; ch++) {
        player->channeldata[ch].note_delay = 0;
    }

    bool advance_row = true;
    u16 pat_pos = song->curr_pat_pos;
    u8 num_steps = song->num_steps;

    if (player->next_pat_row != 0xFF) {
        u8 target_row = player->next_pat_row;
        if (num_steps > 0 && target_row >= num_steps)
            target_row = (u8)(num_steps - 1);
        player->pat_curr_row = target_row;
        pat_pos++;
        player->next_pat_row = 0xFF;
        advance_row = false;
    }

    if (player->next_pat_pos != 0xFF) {
        u8 new_pos = player->next_pat_pos;
        if (new_pos <= pat_pos)
            player->songend_detected = 1;
        pat_pos = new_pos;
        player->pat_curr_row = 0;
        player->next_pat_pos = 0xFF;
        advance_row = false;
    }

    if (advance_row) {
        if (player->pat_curr_row + 1 < num_steps) {
            player->pat_curr_row++;
        } else {
            player->pat_curr_row = 0;
            pat_pos++;
        }
    }

    if (pat_pos >= song->pat_pos_len) {
        pat_pos = song->pat_restart_pos;
        player->songend_detected = 1;
    }
    song->curr_pat_pos = pat_pos;

    v2_update_line_ticks_from_speed(player, player->raw_speed_v2);
}

static void v2_process_patterns(PlayerState* player) {
    SongState* song = player->my_song;

    for (int ch = 0; ch < NUM_CHANNELS; ch++) {
        PerChannelData* pcd = &player->channeldata[ch];
        i8 pitch_shift = 0;
        const u8* cell = v2_get_cell_ptr(song, player, ch, &pitch_shift);

        // Tick-synced software delay update
        v2_sw_delay_step(song, pcd, cell, 1);

        v2_advance_pending_pattern(song, pcd);

        i8 nd = (i8)pcd->note_delay;
        bool delayed_skip = false;
        if (nd >= 0) {
            bool read_now = true;
            if (nd > 0) {
                nd--;
                if (nd > 0) {
                    pcd->note_delay = (u8)nd;
                    read_now = false;
                } else {
                    pcd->note_delay = 0xFF;
                }
            }
            if (read_now && cell != NULL) {
                // Step-synced software delay update (resolves row instrument from cell)
                v2_sw_delay_step(song, pcd, cell, 0);

                // Check EAx / EDx extended commands (only when not an arpeggio row)
                bool has_arp = (cell[0] & PITCH_CTRL_HAS_ARP) != 0;
                u8 cmd = cell[1] & 0x0F;
                if (!has_arp && cmd == PAT_CMD_EXTENDED && pcd->note_delay == 0) {
                    u8 ext = cell[2] >> 4;
                    u8 val = cell[2] & 0x0F;
                    if (ext == PAT_EXT_NOTE_DELAY && val > 0 && player->raw_speed_v2 != 0) {
                        pcd->note_delay = val;
                        delayed_skip = true;
                    } else if (ext == PAT_EXT_NOTE_OFF_DELAY) {
                        pcd->note_off_delay = val;
                    }
                }
                if (!delayed_skip) {
                    pcd->note_delay = 0xFF;
                    v2_apply_pattern_row(player, pcd, cell, pitch_shift);
                }
            }
        }

        if (pcd->track_delay_steps != 0) {
            ch++; // shadow channel is driven by track delay
        }
    }

    v2_advance_song_position(player);
}

// ============================================================================
// Instrument Pattern Processing (matches FUN_0043aecd & FUN_0043c40c)
// ============================================================================

static u8 v2_apply_inst_cmd(PlayerState* player, PerChannelData* pcd,
                            u8 cmd, u8 data, u8 cur_step, int* first_stitch, u8 cont) {
    Pt2ChannelState* v2 = &pcd->v2;

    switch (cmd) {
        case INST_CMD_SELECT_WAVE:
        case INST_CMD_SELECT_WAVE_NOSYNC:
        case INST_CMD_SELECT_WAVE_RESTART: {
            bool force_restart = (cmd == INST_CMD_SELECT_WAVE_RESTART);
            bool sync = (cmd != INST_CMD_SELECT_WAVE_NOSYNC);
            if (data >= 1 && data <= MAX_WAVES && (force_restart || (u16)(data - 1) != pcd->inst_wave_num)) {
                v2_select_wave(player, pcd, data - 1, sync);
            }
            break;
        }
        case INST_CMD_SLIDE_UP:
            pcd->inst_pitch_slide = (i16)data;
            break;
        case INST_CMD_SLIDE_DOWN:
            pcd->inst_pitch_slide = (i16)(-(i16)data);
            break;
        case INST_CMD_ADSR:
            if (data == ADSR_CMD_RELEASE) {
                v2->adsr_phase = ADSR_PHASE_RELEASE;
            } else if (data == ADSR_CMD_RESTART) {
                v2_adsr_restart(v2);
            }
            break;
        case INST_CMD_VOLUME_SLIDE:
            v2->inst_vol_slide = v2_decode_vol_slide(data);
            break;
        case INST_CMD_JUMP_TO_STEP:
            if (data < cur_step && (*first_stitch == -1 || data < *first_stitch)) {
                *first_stitch = -1;
                pcd->inst_step_pos = (u8)(data - 1);
                cont = 1;
            }
            break;
        case INST_CMD_SET_VOLUME:
            pcd->inst_vol = data > MAX_VOLUME ? MAX_VOLUME : data;
            break;
        case INST_CMD_USE_PAT_ARP: {
            u8 hi = data >> 4;
            u8 idx = data & 3;
            if (hi == 0) {
                if (idx == 0) {
                    pcd->inst_sel_arp_note = 0;
                } else {
                    u8 arp = pcd->arp_notes[idx - 1];
                    if (arp != 0) {
                        pcd->inst_sel_arp_note = arp;
                    } else {
                        cont = 1;
                    }
                }
            } else if (hi == 1) {
                pcd->inst_sel_arp_note = (idx == 0) ? 0 : pcd->arp_notes[idx - 1];
            }
            break;
        }
        case INST_CMD_SET_SPEED:
            pcd->inst_speed_stop = (data == 0) ? 0xFF : data;
            break;
        default:
            break;
    }

    return cont;
}

static void v2_process_inst_steps(PlayerState* player, PerChannelData* pcd) {
    SongState* song = player->my_song;
    Pt2ChannelState* v2 = &pcd->v2;
    const InstrumentInfoV2* inst = v2->inst_v2;
    if (!inst)
        return;

    i16 pitch = (i16)(pcd->inst_pitch + pcd->inst_pitch_slide + pcd->pat_pitch_slide);
    if (pitch > 0x240)
        pitch = 0x240;
    pcd->inst_pitch = pitch;

    i32 ivol = (i32)pcd->inst_vol + (i32)v2->inst_vol_slide;
    if (ivol < 0)
        ivol = 0;
    if (ivol > MAX_VOLUME)
        ivol = MAX_VOLUME;
    pcd->inst_vol = (i16)ivol;

    if (pcd->inst_line_ticks == 0) {
        pcd->inst_pitch_slide = 0;
        v2->inst_vol_slide = 0;

        int first_stitch = -1;
        u8 prev_stitched = 0;
        u8 max_steps = inst->pattern_steps;
        const u8* pat_base = (pcd->inst_num4 > 0 && pcd->inst_num4 <= song->num_instruments)
                                 ? song->inst_patterns_table[pcd->inst_num4 - 1]
                                 : NULL;

        bool hit_end = true;
        int guard = 0;
        while (pat_base != NULL && pcd->inst_step_pos < max_steps && guard++ < 64) {
            u8 cur_step = pcd->inst_step_pos;
            const u8* sp = pat_base + (u32)cur_step * 4;
            u8 b0 = sp[0];
            u8 stitched = (b0 >> 7) & 1;
            u8 cmd = sp[1] & 0x0F;
            u8 data = sp[2];

            if (stitched && first_stitch == -1) {
                first_stitch = cur_step;
            }
            if (!prev_stitched && (b0 & 0x3F) != 0) {
                pcd->inst_note_pitch = (i16)(((u16)(b0 & 0x3F) - 1) << 4);
                pcd->inst_pitch_pinned = (b0 >> 6) & 1;
            }

            u8 cont = v2_apply_inst_cmd(player, pcd, cmd, data, cur_step, &first_stitch, stitched);

            pcd->inst_step_pos++;
            if (!cont) {
                hit_end = false;
                break;
            }
            prev_stitched = stitched;
        }

        if (hit_end) {
            pcd->inst_line_ticks = (u8)(0xFF + pcd->inst_speed_stop);
        } else {
            pcd->inst_line_ticks = pcd->inst_speed_stop;
        }
    }

    // Auto-select default instrument wave if none selected yet
    if (pcd->inst_wave_num == 0xFF && inst->wave >= 1 && inst->wave <= song->num_waves) {
        v2_select_wave(player, pcd, inst->wave - 1, true);
    }

    if (pcd->inst_line_ticks != 0xFF) {
        pcd->inst_line_ticks--;
    }
}

static void v2_update_auto_arp(PerChannelData* pcd) {
    Pt2ChannelState* v2 = &pcd->v2;

    if (v2->inst_v2 != NULL && v2->inst_v2->has_manual_arp)
        return;

    if (v2->arp_countdown == 0) {
        for (int tries = 0; tries < 4; tries++) {
            v2->arp_countdown = v2->arp_speed;
            u8 cur = v2->arp_cursor;
            if (cur == 0) {
                pcd->inst_sel_arp_note = 0;
                v2->arp_cursor = 1;
                return;
            }
            u8 arp = pcd->arp_notes[cur - 1];
            v2->arp_cursor = (cur + 1) & 3;
            if (arp != 0) {
                pcd->inst_sel_arp_note = arp;
                return;
            }
        }
    } else {
        v2->arp_countdown--;
    }
}

// ============================================================================
// Pitch & Extra Octaves (based on FUN_0043c003, with bounded 2-octave safety)
// ============================================================================

static void v2_reset_playback_window(PerChannelData* pcd, const WaveInfoV2* wi, u32 wave_base,
                                     u8 shift, u16 loop_trigger_len) {
    u32 oct_start = wave_base + v2_octave_offset(wi->chipram, shift);
    u32 oct_size = (u32)wi->chipram >> shift;
    pcd->out.sam_ptr_offset = oct_start;
    if (wi->loop_mode == PT2_LOOP_LOOP) {
        u16 lstart, llen;
        if (v2_resolve_loop_window(wi, shift, &lstart, &llen)) {
            pcd->out.length = llen;
            pcd->out.loop_offset = lstart;
            pcd->v2.last_trigger_len = loop_trigger_len;
        } else {
            pcd->out.length = oct_size >= 2 ? (u16)oct_size : 0;
            pcd->out.loop_offset = 0xFFFF;
        }
    } else {
        u16 off = wi->loop_offset >> shift;
        if (oct_size < 2) {
            pcd->out.length = 0;
        } else {
            if (off > oct_size - 2)
                off = (u16)(oct_size - 2);
            pcd->out.length = (u16)(oct_size - off);
        }
        pcd->out.loop_offset = 0xFFFF;
    }
}

static void v2_process_pitch(PlayerState* player, PerChannelData* pcd, i16 pitch) {
    Pt2ChannelState* v2 = &pcd->v2;
    const WaveInfoV2* wi = v2->wave_v2;
    if (!wi || pcd->inst_wave_num >= MAX_WAVES)
        return;

    u16 wave_idx = pcd->inst_wave_num;
    u32 wave_base = v2_wave_base(player, wave_idx);
    i16 final_pitch;

    if (pitch < 0x220) {
        final_pitch = pitch < 0 ? 0 : pitch;
        if (wi->loop_mode != PT2_LOOP_SUBLOOP) {
            if ((u32)(pcd->out.sam_ptr_offset - wave_base) >= (u32)wi->chipram) {
                v2_reset_playback_window(pcd, wi, wave_base, 0, 0xFFFF);
            }
        }
    } else {
        int oct_needed = (pitch - 0x21F) / 0xC0 + 1;
        int base_sub = (oct_needed < 3) ? 0x21F : 0x241;
        u32 idx = (u32)((pitch - base_sub) >> 4) & 0xFF;
        u32 band_idx = idx / NOTES_IN_OCTAVE;
        if (band_idx >= sizeof(s_pt2_oct_bands) / sizeof(s_pt2_oct_bands[0]))
            band_idx = sizeof(s_pt2_oct_bands) / sizeof(s_pt2_oct_bands[0]) - 1;
        Pt2OctaveBand band = s_pt2_oct_bands[band_idx];
        u8 shift = band.shift;

        u16 chipram = wi->chipram;
        u32 oct_off = v2_octave_offset(chipram, shift);

        if (pcd->out.loop_offset < 0xFFFF && wi->loop_mode == PT2_LOOP_SUBLOOP) {
            pcd->out.loop_offset >>= shift;
            pcd->out.length >>= shift;
            pcd->out.sam_ptr_offset += oct_off;
        } else {
            u32 oct_start = wave_base + oct_off;
            u32 oct_size = (u32)chipram >> shift;
            if (pcd->out.sam_ptr_offset < oct_start || pcd->out.sam_ptr_offset > oct_start + oct_size / 2) {
                if (wi->loop_mode == PT2_LOOP_ONESHOT && pcd->out.trigger &&
                    pcd->out.sam_ptr_offset >= wave_base &&
                    pcd->out.sam_ptr_offset < wave_base + chipram) {
                    // Intentionally preserve Play Offset / 9xx scaled into the selected octave
                    // (PreTracker2.exe resets upper-octave one-shots to offset 0), bounded strictly
                    // within [oct_start, oct_start + oct_size] so it never crosses into the next wave.
                    u32 eff_off = pcd->out.sam_ptr_offset - wave_base;
                    u32 scaled_off = eff_off >> shift;
                    u32 scaled_len = (u32)pcd->out.length >> shift;
                    if (oct_size < 2) {
                        scaled_off = 0;
                        scaled_len = 0;
                    } else {
                        if (scaled_off > oct_size - 2)
                            scaled_off = oct_size - 2;
                        u32 max_len = oct_size - scaled_off;
                        if (scaled_len > max_len)
                            scaled_len = max_len;
                        if (scaled_len < 2)
                            scaled_len = 2;
                    }
                    pcd->out.sam_ptr_offset = oct_start + scaled_off;
                    pcd->out.length = (u16)scaled_len;
                } else {
                    v2_reset_playback_window(pcd, wi, wave_base, shift, 0);
                }
            }
        }

        final_pitch = (i16)(pitch - (i16)((u16)band.note_off << 4));
        if (final_pitch > 0x231)
            final_pitch = 0x231;
        if (final_pitch < 0)
            final_pitch = 0;
    }

    if (pcd->out.trigger && pcd->out.loop_offset != 0xFFFF) {
        pcd->out.sam_ptr_offset += pcd->out.loop_offset;
        pcd->out.loop_offset = 0;
    }

    if (v2->last_trigger_len != 0xFFFF && v2->last_trigger_len != pcd->out.length) {
        pcd->out.trigger = 1;
        v2->last_trigger_len = pcd->out.length;
    }

    u16 pidx = (u16)final_pitch;
    if (pidx >= 16 * NOTES_IN_OCTAVE * 3)
        pidx = 16 * NOTES_IN_OCTAVE * 3 - 1;
    pcd->out.period = player->period_table[pidx];
}

// ============================================================================
// Track Delay (5xy, matches FUN_0043bf9a + FUN_0043c617 lines 2592-2615)
// ============================================================================

static bool v2_process_track_delay(PlayerState* player, int* ch_idx) {
    int ch = *ch_idx;
    PerChannelData* pcd = &player->channeldata[ch];
    if (pcd->track_delay_steps == 0 || ch >= NUM_CHANNELS - 1)
        return false;

    PerChannelData* next = &player->channeldata[ch + 1];

    if (pcd->track_delay_steps == 0xFF) {
        pcd->track_delay_steps = 0;
        next->pat_vol = 0;
        next->track_delay_steps = 0;
        next->track_delay_offset = 0xFF;
        next->out.volume = 0;
    } else {
        u8 prev_steps = next->track_delay_steps;
        next->track_delay_steps = pcd->track_delay_steps;
        u8 off = (next->track_delay_offset + 1) & (MAX_TRACK_DELAY - 1);
        next->track_delay_offset = off;

        OutputChannelData* dst = &next->track_delay_buffer[off];
        *dst = pcd->out;
        dst->volume = (u8)(((u16)pcd->track_delay_vol16 * (u16)dst->volume) >> 4);
        if (prev_steps == 0) {
            dst->trigger = 1;
        }
    }

    i8 diff = (i8)next->track_delay_offset - (i8)next->track_delay_steps;
    u8 read_off = (u8)(diff < 0 ? diff + MAX_TRACK_DELAY : diff) & (MAX_TRACK_DELAY - 1);

    next->out = next->track_delay_buffer[read_off];
    next->track_delay_buffer[read_off].volume = 0;

    if (ch == 2)
        return true;

    (*ch_idx)++;
    return false;
}

// ============================================================================
// Per-Tick Channel Update (matches FUN_0043c617)
// ============================================================================

static void v2_update_channels(PlayerState* player) {
    SongState* song = player->my_song;

    for (int ch = 0; ch < NUM_CHANNELS; ch++) {
        PerChannelData* pcd = &player->channeldata[ch];
        Pt2ChannelState* v2 = &pcd->v2;

        v2_process_inst_steps(player, pcd);
        v2_update_auto_arp(pcd);

        if (pcd->new_inst_num != 0) {
            v2_apply_new_inst(song, pcd, pcd->new_inst_num);
            pcd->new_inst_num = 0;
        }

        u16 adsr_vol = v2_step_adsr(v2);

        if (pcd->note_off_delay != 0) {
            pcd->note_off_delay--;
            if (pcd->note_off_delay == 0) {
                v2->adsr_level = 0.0f;
                v2->adsr_phase = ADSR_PHASE_RELEASE;
            }
        }

        u32 vol = (((u32)pcd->inst_vol * (u32)adsr_vol) >> 6);
        vol = ((vol * (u32)pcd->pat_vol) >> 6);
        vol = ((vol * (u32)v2->inst_vol_default) >> 6);
        if (vol > MAX_VOLUME)
            vol = MAX_VOLUME;
        pcd->out.volume = (u8)vol;

        // Wave offset / Loop / Subloop updates
        const WaveInfoV2* wi = v2->wave_v2;
        if (wi != NULL && pcd->inst_wave_num < MAX_WAVES) {
            u32 wave_base = v2_wave_base(player, pcd->inst_wave_num);
            if (wi->loop_mode == PT2_LOOP_ONESHOT) {
                if (pcd->wave_offset != 0 && wi->allow_9xx) {
                    v2_trigger_oneshot_or_loop(player, pcd, wi, (u16)pcd->wave_offset << 7,
                                               pcd->inst_wave_num, false);
                    pcd->wave_offset = 0;
                }
            } else {
                if (pcd->wave_offset != 0 && wi->allow_9xx && wi->loop_mode == PT2_LOOP_SUBLOOP) {
                    v2->subloop_pos = (i32)((u16)pcd->wave_offset << 7);
                    pcd->wave_offset = 0;
                    if (v2->subloop_dir <= 0) {
                        v2->subloop_pos += (i32)wi->subloop_step;
                    } else {
                        v2->subloop_pos -= (i32)wi->subloop_step;
                    }
                    v2->subloop_wait = 1;
                }

                if (wi->loop_mode == PT2_LOOP_LOOP) {
                    if (v2->subloop_wait != 0) {
                        v2->subloop_wait--;
                        if (v2->subloop_wait == 0) {
                            u16 lstart, llen;
                            if (v2_resolve_loop_window(wi, 0, &lstart, &llen)) {
                                pcd->out.length = llen;
                                pcd->out.loop_offset = lstart;
                                pcd->out.sam_ptr_offset = wave_base;
                            } else {
                                pcd->out.loop_offset = 0xFFFF;
                            }
                        }
                    }
                } else { // PT2_LOOP_SUBLOOP
                    v2_advance_subloop(v2);
                    i32 pos = v2->subloop_pos;
                    if (pos < 0)
                        pos = 0;
                    if (pos > (i32)wi->chipram)
                        pos = (i32)wi->chipram;
                    pcd->out.length = wi->subloop_len;
                    pcd->out.loop_offset = (u16)pos;
                    pcd->out.sam_ptr_offset = wave_base;
                }
            }
        }

        // Pitch calculation (matches 0x43c7e2..0x43c820)
        i16 base_pitch = pcd->inst_pitch_pinned
                             ? 0x10
                             : (i16)((pcd->inst_sel_arp_note << 4) + pcd->inst_curr_port_pitch);
        i16 vib = v2_step_vibrato(v2);
        i16 total_pitch = (i16)(pcd->inst_note_pitch + pcd->inst_pitch + base_pitch - 0x20 + vib);
        v2_process_pitch(player, pcd, total_pitch);

        // Software delay recording / playback
        v2_sw_delay_process_frame(pcd);

        // Track delay (5xy)
        if (v2_process_track_delay(player, &ch))
            break;
    }
}

// ============================================================================
// Public v2.0 Subsystem Entry Points
// ============================================================================

static void v2_init_channel_state(PerChannelData* pcd, const SongState* song, u8 ch) {
    Pt2SwDelaySlot* saved_slots = pcd->v2.sw_delay_slots;
    memset(pcd, 0, sizeof(*pcd));
    pcd->v2.sw_delay_slots = saved_slots;
    if (saved_slots) {
        memset(saved_slots, 0, PT2_SW_DELAY_SLOTS * sizeof(Pt2SwDelaySlot));
    }

    pcd->channel_num = ch;
    pcd->channel_mask = (u8)(1 << ch);
    pcd->pat_vol = MAX_VOLUME;
    pcd->inst_vol = MAX_VOLUME;
    pcd->loaded_inst_vol = MAX_VOLUME;
    pcd->inst_pitch = 0x10;
    pcd->inst_speed_stop = 1;
    pcd->inst_wave_num = 0xFF;
    pcd->track_delay_offset = 0xFF;

    pcd->out.sam_ptr_offset = 0;
    pcd->out.length = 2;
    pcd->out.loop_offset = 0xFFFF;
    pcd->out.period = 0x7B;
    pcd->out.volume = 0;
    pcd->out.trigger = 0;

    pcd->v2.inst_vol_default = MAX_VOLUME;
    pcd->v2.last_trigger_len = 0xFFFF;
    pcd->v2.adsr_phase = ADSR_PHASE_RELEASE;
    pcd->v2.adsr_level = 0.0f;
    pcd->v2.sw_delay_playing = -1;
    pcd->v2.sw_delay_count = 0;
    pcd->v2.subloop_dir = 1;
    pcd->v2.wave_v2 = (song->num_waves > 0) ? &song->waveinfo_v2[0] : NULL;
}

void pretracker_v2_player_init(PlayerState* player, f32* sample_buffer, SongState* song) {
    memset(player, 0, sizeof(PlayerState));
    player->my_song = song;
    player->sample_buffer_ptr = sample_buffer;

    sample_buffer[0] = 0.0f;
    sample_buffer[1] = 0.0f;
    f32* sample = sample_buffer + 2;
    for (int w = 0; w < song->num_waves; w++) {
        player->wave_sample_table[w] = sample;
        sample += song->wavetotal_table[w];
    }

    // Build period table (identical to FUN_0043ad80)
    u16* period = player->period_table;
    for (int note = 0; note < 3 * NOTES_IN_OCTAVE; note++) {
        i32 current = (i32)s_period_table[note] * 65536;
        i32 increment = ((i32)s_period_table[note + 1] - (i32)s_period_table[note]) * 65536;
        increment >>= 4;
        for (int fine = 0; fine < 16; fine++) {
            *period++ = (u16)((u32)current >> 16);
            current += increment;
        }
    }

    for (u8 ch = 0; ch < NUM_CHANNELS; ch++) {
        player->channeldata[ch].v2.sw_delay_slots =
            (Pt2SwDelaySlot*)calloc(PT2_SW_DELAY_SLOTS, sizeof(Pt2SwDelaySlot));
    }

    pretracker_rebuild_pattern_table(song);
    pretracker_v2_player_start(player, song);
}

void pretracker_v2_player_free(PlayerState* player) {
    for (int ch = 0; ch < NUM_CHANNELS; ch++) {
        free(player->channeldata[ch].v2.sw_delay_slots);
        player->channeldata[ch].v2.sw_delay_slots = NULL;
    }
}

void pretracker_v2_player_start(PlayerState* player, SongState* song) {
    song->curr_pat_pos = 0;
    player->pat_curr_row = 0;
    player->next_pat_row = 0xFF;
    player->next_pat_pos = 0xFF;
    player->raw_speed_v2 = 6;
    player->pat_speed_even = 6;
    player->pat_speed_odd = 6;
    player->pat_line_ticks = 6;
    player->pat_stopped = 1;
    player->songend_detected = 0;
    player->trigger_mask = 0;

    for (u8 ch = 0; ch < NUM_CHANNELS; ch++) {
        v2_init_channel_state(&player->channeldata[ch], song, ch);
    }
}

void pretracker_v2_player_tick(PlayerState* player) {
    SongState* song = player->my_song;
    if (player->pat_stopped) {
        v2_process_patterns(player);
    } else {
        u8 step_speed = player->pat_speed_even != 0 ? player->pat_speed_even : 1;
        for (int ch = 0; ch < NUM_CHANNELS; ch++) {
            PerChannelData* pcd = &player->channeldata[ch];
            v2_sw_delay_step(song, pcd, NULL, 1);
            if (pcd->v2.sw_delay_step_timer != 0) {
                pcd->v2.sw_delay_step_timer--;
                if (pcd->v2.sw_delay_step_timer == 0) {
                    pcd->v2.sw_delay_step_timer = step_speed;
                    v2_sw_delay_step(song, pcd, NULL, 0);
                }
            }
        }
    }
    v2_update_channels(player);
}
