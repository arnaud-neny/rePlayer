// SPDX-License-Identifier: MIT
// Medley player as a nuade player.

#include <nuade/player.h>

#include "nuade_base.h"
#include "nuade_tracker.h"
#include <nuade/players/medley.h>
#include <stdio.h>

static NuadeProbe medley_probe(const uint8_t* data, size_t size, const char* filename) {
    (void)filename;
    return mdl_probe(data, size) ? NuadeProbe_Supported : NuadeProbe_Unsupported;
}

static NuadePlayerOpenResult medley_open(const NuadeSongSource* source) {
    NuadePlayerOpenResult result = { 0 };
    MdlPlayer* player = mdl_create(source->data, source->size);
    if (player == nullptr) {
        result.error.status = NuadeStatus_InvalidData;
        snprintf(result.error.message, sizeof(result.error.message), "not a Medley module");
        return result;
    }
    result.user_data = player;
    result.info = (NuadeSongInfo) { .voice_count = MDL_VOICES,
                                    .subsong_count = (uint32_t)mdl_subsong_count(player),
                                    .default_subsong = 0,
                                    .timebase_hz = MDL_TIMEBASE_HZ };
    return result;
}

static void medley_close(void* user_data) {
    mdl_destroy((MdlPlayer*)user_data);
}

static bool medley_start(void* user_data, uint32_t subsong, uint32_t sample_rate, NuadeVoices* voices) {
    (void)sample_rate;
    return mdl_start((MdlPlayer*)user_data, (int)subsong, voices);
}

static NuadeTickResult medley_tick(void* user_data, NuadeVoices* voices) {
    const MdlTickResult tick = mdl_tick((MdlPlayer*)user_data, voices);
    uint32_t flags = NuadeTick_None;
    if (tick.looped) {
        flags |= NuadeTick_Looped;
    }
    if (tick.ended) {
        flags |= NuadeTick_Ended;
    }
    return (NuadeTickResult) { .length = tick.length, .flags = flags };
}

static void medley_metadata(void* user_data, const NuadeMetadataSink* sink) {
    (void)user_data;
    sink->set_tag(sink->ctx, NUADE_META_FORMAT, "Medley");
}

static uint32_t medley_voice_info(void* user_data, NuadeVoiceInfo* out, uint32_t cap) {
    const MdlPlayer* player = (const MdlPlayer*)user_data;
    const uint32_t count = cap < MDL_VOICES ? cap : MDL_VOICES;
    const MdlPosition p = mdl_position(player);
    for (uint32_t i = 0; i < count; i++) {
        const MdlVoiceState state = mdl_voice_state(player, (int)i);
        out[i]
            = (NuadeVoiceInfo) { .note = state.note, .instrument = state.instrument, .order = p.order, .row = p.row };
    }
    return count;
}

static NuadePositionResult medley_position(void* user_data) {
    const MdlPosition p = mdl_position((const MdlPlayer*)user_data);
    if (p.rows == 0) {
        return (NuadePositionResult) { 0 };
    }
    return (NuadePositionResult) { .valid = true,
                                   .position = { .mode = NuadeScroll_Rows,
                                                 .order = p.order,
                                                 .pattern = p.pattern,
                                                 .row = p.row,
                                                 .rows = p.rows,
                                                 .tick = p.tick,
                                                 .speed = MDL_ROW_TICKS } };
}

static NuadeTrackerInfoResult medley_tracker_info(void* user_data, const NuadePosition* at) {
    const uint32_t rows = mdl_order_rows(mdl_score((const MdlPlayer*)user_data), at->order);
    if (rows == 0) {
        return (NuadeTrackerInfoResult) { 0 };
    }
    return (NuadeTrackerInfoResult) { .valid = true,
                                      .info = { .channels = MDL_VOICES,
                                                .rows = rows,
                                                .column_count = 3 + MDL_CELL_EFFECTS,
                                                .columns = { { "note", NuadeColumn_Note, 3, -MDL_CELL_OCTAVES_BELOW },
                                                             { "ins", NuadeColumn_Hex, 2, 0 },
                                                             { "vol", NuadeColumn_Hex, 2, 0 },
                                                             { "fx1", NuadeColumn_Hex, 3, 0 },
                                                             { "fx2", NuadeColumn_Hex, 3, 0 },
                                                             { "fx3", NuadeColumn_Hex, 3, 0 } } } };
}

static NuadePatternCell medley_cell(const void* ctx, uint32_t order, uint32_t channel, uint32_t row) {
    const MdlScore* score = (const MdlScore*)ctx;
    const MdlCell* c = &score->cells[(order * score->pattern_rows + row) * MDL_VOICES + channel];
    NuadePatternCell cell = nuade_cell_empty();
    cell.value[0] = c->note;
    cell.value[1] = c->instrument;
    cell.value[2] = c->volume;
    for (uint32_t i = 0; i < MDL_CELL_EFFECTS; i++) {
        cell.value[3 + i] = c->effect[i];
    }
    return cell;
}

static uint32_t medley_tracker_cells(void* user_data, const NuadePosition* at, uint32_t channel, int32_t row_lo,
                                     int32_t row_hi, NuadePatternCell* out, uint32_t cap) {
    const MdlScore* score = mdl_score((const MdlPlayer*)user_data);
    const uint32_t rows = mdl_order_rows(score, at->order);
    if (rows == 0) {
        return 0;
    }
    return nuade_tracker_fill(at, MDL_VOICES, rows, channel, row_lo, row_hi, out, cap, medley_cell, score);
}

static uint32_t medley_sample_count(void* user_data) {
    return (uint32_t)mdl_sample_count((MdlPlayer*)user_data);
}

static bool medley_sample_get(void* user_data, uint32_t n, NuadeExportSample* out) {
    const int8_t* data;
    uint32_t length, loop_length;
    if (!mdl_sample_pcm((MdlPlayer*)user_data, (int)n, &data, &length, &loop_length)) {
        return false;
    }
    *out = (NuadeExportSample) { .index = n, .data = data, .frames = length, .bits = 8, .loop_frames = loop_length };
    return true;
}

const NuadePlayer nuade_player_medley = {
    .api_version = NUADE_PLAYER_API_VERSION,
    .id = "medley",
    .name = "Medley",
    .version = "1",
    .extensions = "mso",
    .probe = medley_probe,
    .open = medley_open,
    .close = medley_close,
    .start = medley_start,
    .tick = medley_tick,
    .metadata = medley_metadata,
    .position = medley_position,
    .voice_info = medley_voice_info,
    .tracker_info = medley_tracker_info,
    .tracker_cells = medley_tracker_cells,
    .sample_count = medley_sample_count,
    .sample_get = medley_sample_get,
};

MdlPlayer* mdl_from_nuade(NuadeSong* song) {
    if (nuade_player(song) != &nuade_player_medley) {
        return nullptr;
    }
    return (MdlPlayer*)nuade_player_data(song);
}
