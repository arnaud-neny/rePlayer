// SPDX-License-Identifier: MIT
// Musicline Editor as a nuade self-rendering player.

#include <nuade/player.h>

#include "nuade_base.h"
#include "nuade_tracker.h"
#include <nuade/players/musicline.h>
#include <stdio.h>

static NuadeProbe musicline_probe(const uint8_t* data, size_t size, const char* filename) {
    (void)filename;
    return ml_probe(data, size) ? NuadeProbe_Supported : NuadeProbe_Unsupported;
}

static NuadePlayerOpenResult musicline_open(const NuadeSongSource* source) {
    NuadePlayerOpenResult result = { 0 };
    MlPlayer* player = ml_create(source->data, source->size);
    if (player == nullptr) {
        result.error.status = NuadeStatus_InvalidData;
        snprintf(result.error.message, sizeof(result.error.message), "not a valid Musicline module");
        return result;
    }
    ml_set_hq_mode(player, source->hq_mode);
    result.user_data = player;
    result.info = (NuadeSongInfo) {
        .voice_count = ml_voice_count(player),
        .subsong_count = ml_subsong_count(player),
        .default_subsong = 0,
        .timebase_hz = 0,
    };
    return result;
}

static void musicline_close(void* user_data) {
    ml_destroy((MlPlayer*)user_data);
}

static bool musicline_start(void* user_data, uint32_t subsong, uint32_t sample_rate, NuadeVoices* voices) {
    (void)voices;
    return ml_start((MlPlayer*)user_data, subsong, sample_rate);
}

static NuadeRenderResult musicline_render_raw(void* user_data, float* stereo, float* const* voices, uint32_t frames) {
    const MlRenderResult r = ml_render_ex((MlPlayer*)user_data, stereo, voices, frames);
    uint32_t flags = NuadeRenderFlags_None;
    if (r.looped) {
        flags |= NuadeRenderFlags_Looped;
    }
    if (r.ended) {
        flags |= NuadeRenderFlags_Ended;
    }
    return (NuadeRenderResult) { .frames = r.frames, .flags = flags };
}

static void musicline_metadata(void* user_data, const NuadeMetadataSink* sink) {
    const MlPlayer* player = (const MlPlayer*)user_data;
    sink->set_tag(sink->ctx, NUADE_META_FORMAT, "Musicline Editor");
    const char* title = ml_info_title(player);
    if (title != nullptr && title[0] != '\0') {
        sink->set_tag(sink->ctx, NUADE_META_TITLE, title);
    }
    const char* author = ml_info_author(player);
    if (author != nullptr && author[0] != '\0') {
        sink->set_tag(sink->ctx, NUADE_META_ARTIST, author);
    }
}

static NuadePositionResult musicline_position(void* user_data) {
    const MlPlayer* player = (const MlPlayer*)user_data;
    if (ml_active_channels(player) == 0) {
        return (NuadePositionResult) { 0 };
    }
    const MlPosition p = ml_position(player);
    return (NuadePositionResult) { .valid = true,
                                   .position = { .mode = NuadeScroll_Rows,
                                                 .order = p.order,
                                                 .pattern = p.pattern,
                                                 .row = p.row,
                                                 .rows = p.rows,
                                                 .tick = p.tick,
                                                 .speed = p.speed,
                                                 .tempo = p.tempo } };
}

static uint32_t musicline_voice_info(void* user_data, NuadeVoiceInfo* out, uint32_t cap) {
    const MlPlayer* player = (const MlPlayer*)user_data;
    const uint32_t voices = ml_voice_count(player);
    const uint32_t n = cap < voices ? cap : voices;
    for (uint32_t i = 0; i < n; i++) {
        const MlVoiceState v = ml_voice_state(player, i);
        out[i] = (NuadeVoiceInfo) { .note = v.note, .instrument = v.instrument, .order = v.order, .row = v.row };
    }
    return n;
}

static uint32_t musicline_order_rows(const MlPlayer* player, const NuadePosition* at) {
    return at != nullptr ? ml_order_rows(player, at->order) : 0;
}

static NuadeTrackerInfoResult musicline_tracker_info(void* user_data, const NuadePosition* at) {
    const MlPlayer* player = (const MlPlayer*)user_data;
    const uint32_t rows = musicline_order_rows(player, at);
    if (rows == 0) {
        return (NuadeTrackerInfoResult) { 0 };
    }
    return (NuadeTrackerInfoResult) { .valid = true,
                                      .info = { .channels = ml_active_channels(player),
                                                .rows = rows,
                                                .column_count = 2 + ML_MAX_FX,
                                                .columns = { { "note", NuadeColumn_Note, 3, -1 },
                                                             { "ins", NuadeColumn_Hex, 2, 0 },
                                                             { "fx1", NuadeColumn_Hex, 4, 0 },
                                                             { "fx2", NuadeColumn_Hex, 4, 0 },
                                                             { "fx3", NuadeColumn_Hex, 4, 0 },
                                                             { "fx4", NuadeColumn_Hex, 4, 0 },
                                                             { "fx5", NuadeColumn_Hex, 4, 0 } } } };
}

static NuadePatternCell musicline_cell(const void* ctx, uint32_t order, uint32_t channel, uint32_t row) {
    NuadePatternCell cell = nuade_cell_empty();
    const MlCell c = ml_pattern_cell((const MlPlayer*)ctx, order, channel, row);
    if (c.note > 0 && c.note < ML_NOTE_END_OF_PART) {
        cell.value[0] = (int32_t)c.note - 1;
    }
    if (c.inst != 0) {
        cell.value[1] = c.inst;
    }
    for (uint32_t j = 0; j < ML_MAX_FX; j++) {
        if (c.fx[j] != 0) {
            cell.value[2 + j] = c.fx[j];
        }
    }
    return cell;
}

static uint32_t musicline_tracker_cells(void* user_data, const NuadePosition* at, uint32_t channel, int32_t row_lo,
                                          int32_t row_hi, NuadePatternCell* out, uint32_t cap) {
    const MlPlayer* player = (const MlPlayer*)user_data;
    const uint32_t rows = musicline_order_rows(player, at);
    if (rows == 0) {
        return 0;
    }
    return nuade_tracker_fill(at, ml_active_channels(player), rows, channel, row_lo, row_hi, out, cap, musicline_cell,
                              player);
}

static bool musicline_set_hq_mode(void* user_data, bool enabled) {
    ml_set_hq_mode((MlPlayer*)user_data, enabled);
    return true;
}

const NuadePlayer nuade_player_musicline = {
    .api_version = NUADE_PLAYER_API_VERSION,
    .id = "musicline",
    .name = "Musicline Editor",
    .version = "1",
    .extensions = "ml",
    .probe = musicline_probe,
    .open = musicline_open,
    .close = musicline_close,
    .start = musicline_start,
    .render_raw = musicline_render_raw,
    .metadata = musicline_metadata,
    .position = musicline_position,
    .voice_info = musicline_voice_info,
    .tracker_info = musicline_tracker_info,
    .tracker_cells = musicline_tracker_cells,
    .set_hq_mode = musicline_set_hq_mode,
};

MlPlayer* ml_from_nuade(NuadeSong* song) {
    if (nuade_player(song) != &nuade_player_musicline) {
        return nullptr;
    }
    return (MlPlayer*)nuade_player_data(song);
}
