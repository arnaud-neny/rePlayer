// SPDX-License-Identifier: MIT
// Art of Noise (AON4 / AON8) as a nuade tick player.

#include <nuade/player.h>

#include "nuade_base.h"
#include "nuade_tracker.h"
#include <nuade/players/artofnoise.h>
#include <stdio.h>

static NuadeProbe artofnoise_probe(const uint8_t* data, size_t size, const char* filename) {
    (void)filename;
    return aon_probe(data, size) ? NuadeProbe_Supported : NuadeProbe_Unsupported;
}

static NuadePlayerOpenResult artofnoise_open(const NuadeSongSource* source) {
    NuadePlayerOpenResult result = { 0 };
    AonPlayer* player = aon_create(source->data, source->size);
    if (player == nullptr) {
        result.error.status = NuadeStatus_InvalidData;
        snprintf(result.error.message, sizeof(result.error.message), "not a valid Art of Noise module");
        return result;
    }
    aon_set_hq_mode(player, source->hq_mode);
    result.user_data = player;
    result.info = (NuadeSongInfo) {
        .voice_count = aon_channel_count(player),
        .subsong_count = 1,
        .default_subsong = 0,
        .timebase_hz = AON_TIMEBASE_HZ,
    };
    return result;
}

static void artofnoise_close(void* user_data) {
    aon_destroy((AonPlayer*)user_data);
}

static bool artofnoise_start(void* user_data, uint32_t subsong, uint32_t sample_rate, NuadeVoices* voices) {
    (void)sample_rate;
    return subsong == 0 && aon_start((AonPlayer*)user_data, voices);
}

static NuadeTickResult artofnoise_tick(void* user_data, NuadeVoices* voices) {
    const AonTickResult tick = aon_tick((AonPlayer*)user_data, voices);
    uint32_t flags = NuadeTick_None;
    if (tick.looped) {
        flags |= NuadeTick_Looped;
    }
    if (tick.ended) {
        flags |= NuadeTick_Ended;
    }
    return (NuadeTickResult) { .length = tick.length, .flags = flags };
}

static void artofnoise_metadata(void* user_data, const NuadeMetadataSink* sink) {
    const AonPlayer* player = (const AonPlayer*)user_data;
    sink->set_tag(sink->ctx, NUADE_META_FORMAT,
                  aon_channel_count(player) == 8 ? "Art of Noise (8ch)" : "Art of Noise (4ch)");
    const char* title = aon_title(player);
    if (title != nullptr && title[0] != '\0') {
        sink->set_tag(sink->ctx, NUADE_META_TITLE, title);
    }
    const char* author = aon_author(player);
    if (author != nullptr && author[0] != '\0') {
        sink->set_tag(sink->ctx, NUADE_META_ARTIST, author);
    }
    const char* remarks = aon_remarks(player);
    if (remarks != nullptr && remarks[0] != '\0') {
        sink->set_tag(sink->ctx, NUADE_META_MESSAGE, remarks);
    }
    const uint32_t count = aon_instrument_count(player);
    for (uint32_t i = 0; i < count; i++) {
        const char* name = aon_instrument_name(player, i);
        sink->add_instrument(sink->ctx, i, name != nullptr ? name : "");
    }
}

static NuadePositionResult artofnoise_position(void* user_data) {
    const AonPosition p = aon_position((const AonPlayer*)user_data);
    return (NuadePositionResult) { .valid = true,
                                   .position = { .mode = NuadeScroll_Rows,
                                                 .order = p.order,
                                                 .pattern = p.pattern,
                                                 .row = p.row,
                                                 .rows = AON_ROWS_PER_PATTERN,
                                                 .tick = p.tick,
                                                 .speed = p.speed,
                                                 .tempo = p.tempo } };
}

static uint32_t artofnoise_voice_info(void* user_data, NuadeVoiceInfo* out, uint32_t cap) {
    const AonPlayer* player = (const AonPlayer*)user_data;
    const AonPosition p = aon_position(player);
    const uint32_t count = aon_channel_count(player);
    const uint32_t n = cap < count ? cap : count;
    for (uint32_t i = 0; i < n; i++) {
        const AonVoiceState v = aon_voice_state(player, i);
        out[i] = (NuadeVoiceInfo) { .note = v.note, .instrument = v.instrument, .order = p.order, .row = p.row };
    }
    return n;
}

static NuadeTrackerInfoResult artofnoise_tracker_info(void* user_data, const NuadePosition* at) {
    const AonPlayer* player = (const AonPlayer*)user_data;
    if (at == nullptr || aon_order_pattern(player, at->order) < 0) {
        return (NuadeTrackerInfoResult) { 0 };
    }
    // Period table row 0 starts at 3424 (C--1, two octaves below ProTracker C-1 = 856).
    return (NuadeTrackerInfoResult) { .valid = true,
                                      .info = { .channels = aon_channel_count(player),
                                                .rows = AON_ROWS_PER_PATTERN,
                                                .column_count = 5,
                                                .columns = { { "note", NuadeColumn_Note, 3, -1 },
                                                             { "ins", NuadeColumn_Hex, 2, 0 },
                                                             { "arp", NuadeColumn_Hex, 1, 0 },
                                                             { "fx", NuadeColumn_Hex, 2, 0 },
                                                             { "arg", NuadeColumn_Hex, 2, 0 } } } };
}

static NuadePatternCell artofnoise_cell(const void* ctx, uint32_t order, uint32_t channel, uint32_t row) {
    const AonPlayer* player = (const AonPlayer*)ctx;
    NuadePatternCell cell = nuade_cell_empty();
    const int32_t pat = aon_order_pattern(player, order);
    if (pat < 0) {
        return cell;
    }
    const AonCell c = aon_pattern_cell(player, (uint32_t)pat, row, channel);
    if (c.note > 0 && c.note <= 60) {
        cell.value[0] = (int32_t)c.note - 1;
    }
    if (c.instrument != 0) {
        cell.value[1] = c.instrument;
    }
    if (c.arpeggio != 0) {
        cell.value[2] = c.arpeggio;
    }
    if (c.effect != 0 || c.effect_arg != 0) {
        cell.value[3] = c.effect;
        cell.value[4] = c.effect_arg;
    }
    return cell;
}

static uint32_t artofnoise_tracker_cells(void* user_data, const NuadePosition* at, uint32_t channel, int32_t row_lo,
                                         int32_t row_hi, NuadePatternCell* out, uint32_t cap) {
    const AonPlayer* player = (const AonPlayer*)user_data;
    if (at == nullptr || aon_order_pattern(player, at->order) < 0) {
        return 0;
    }
    return nuade_tracker_fill(at, aon_channel_count(player), AON_ROWS_PER_PATTERN, channel, row_lo, row_hi, out, cap,
                              artofnoise_cell, player);
}

static bool artofnoise_set_hq_mode(void* user_data, bool enabled) {
    aon_set_hq_mode((AonPlayer*)user_data, enabled);
    return true;
}

static uint32_t artofnoise_sample_count(void* user_data) {
    return aon_instrument_count((const AonPlayer*)user_data);
}

static bool artofnoise_sample_get(void* user_data, uint32_t n, NuadeExportSample* out) {
    AonSamplePcm pcm;
    if (!aon_sample_pcm((const AonPlayer*)user_data, n, &pcm)) {
        return false;
    }
    *out = (NuadeExportSample) { .index = n,
                                 .name = pcm.name != nullptr && pcm.name[0] != '\0' ? pcm.name : nullptr,
                                 .data = pcm.data,
                                 .frames = pcm.frames,
                                 .bits = 8,
                                 .loop_start = pcm.loop_start,
                                 .loop_frames = pcm.loop_frames };
    return true;
}

const NuadePlayer nuade_player_artofnoise = {
    .api_version = NUADE_PLAYER_API_VERSION,
    .id = "artofnoise",
    .name = "Art of Noise",
    .version = "1",
    .extensions = "aon,aon4,aon8",
    .probe = artofnoise_probe,
    .open = artofnoise_open,
    .close = artofnoise_close,
    .start = artofnoise_start,
    .tick = artofnoise_tick,
    .metadata = artofnoise_metadata,
    .position = artofnoise_position,
    .voice_info = artofnoise_voice_info,
    .tracker_info = artofnoise_tracker_info,
    .tracker_cells = artofnoise_tracker_cells,
    .set_hq_mode = artofnoise_set_hq_mode,
    .sample_count = artofnoise_sample_count,
    .sample_get = artofnoise_sample_get,
};

AonPlayer* aon_from_nuade(NuadeSong* song) {
    if (nuade_player(song) != &nuade_player_artofnoise) {
        return nullptr;
    }
    return (AonPlayer*)nuade_player_data(song);
}
