// SPDX-License-Identifier: MIT
// Musicline Editor player (Conny Cyréus), ported to C11 from the musicline_playback C++ port.

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <nuade/nuade.h>
#include <nuade/player.h>

#ifdef __cplusplus
extern "C" {
#endif

#define ML_MAX_CHANNELS 8
#define ML_MAX_ORDERS 256
#define ML_NOTE_END_OF_PART 127
#define ML_MAX_FX 5
#define ML_INTERNAL_RATE 28150

typedef struct MlPlayer MlPlayer;

typedef struct MlRenderResult {
    uint32_t frames;
    bool looped;
    bool ended;
} MlRenderResult;

// True when the data starts with the "MLED" Musicline header.
bool ml_probe(const uint8_t* data, size_t size);

// Create a player from module bytes; nullptr when invalid or out of memory.
MlPlayer* ml_create(const uint8_t* data, size_t size);
void ml_destroy(MlPlayer* player);

// (Re)start a playable subsong at the given output sample rate.
bool ml_start(MlPlayer* player, uint32_t subsong, uint32_t sample_rate);

// Enable or disable HQ float waveform DSP (default false = authentic 68k 8-bit integer DSP).
void ml_set_hq_mode(MlPlayer* player, bool enabled);
bool ml_hq_mode(const MlPlayer* player);

// Render interleaved stereo float samples.
MlRenderResult ml_render(MlPlayer* player, float* stereo, uint32_t frames);

// Render interleaved stereo float samples and optional per-voice mono buffers (left + right contribution).
MlRenderResult ml_render_ex(MlPlayer* player, float* stereo, float* const* voices, uint32_t frames);

typedef struct MlPosition {
    uint32_t order;   // channel 0 order index
    uint32_t pattern; // channel 0 part index
    uint32_t row;     // channel 0 row within part
    uint32_t rows;    // max row count across active channels at order (1..128), 0 if unavailable
    uint32_t tick;    // elapsed tick within the current row
    uint32_t speed;   // ticks per row on channel 0
    uint32_t tempo;   // song tempo (BPM)
} MlPosition;

typedef struct MlVoiceState {
    int32_t note;       // semitones from C--1 (octave_shift -1), -1 if none
    int32_t instrument; // 1-based instrument number, -1 if none
    uint32_t order;     // channel's own order index
    uint32_t row;       // channel's own row within part
} MlVoiceState;

typedef struct MlCell {
    uint8_t note;           // 0 empty, 1..126 note (C--1 = 1), ML_NOTE_END_OF_PART end of part, 0x80+ jump
    uint8_t inst;           // 0 empty, 1..255 instrument
    uint8_t effect;         // first non-zero effect command byte, 0 if none
    uint8_t param;          // argument byte of that effect
    uint16_t fx[ML_MAX_FX]; // all 5 raw effect slots (command << 8 | param), 0 if empty
} MlCell;

// Current playback position reported from channel 0 (rows matches ml_order_rows for that order).
MlPosition ml_position(const MlPlayer* player);
// Current note, instrument, order, and row for a channel; note/instrument are -1 when unavailable.
MlVoiceState ml_voice_state(const MlPlayer* player, uint32_t channel);
// Active channel count for the started subsong (0 if player is nullptr or not started).
uint32_t ml_active_channels(const MlPlayer* player);
// Max row count across active channels at order (1..128), or 0 for nullptr or order >= ML_MAX_ORDERS.
uint32_t ml_order_rows(const MlPlayer* player, uint32_t order);
// Pattern cell at (order, channel, row); returns an empty cell for out-of-range indices, order commands,
// or rows at/after ML_NOTE_END_OF_PART.
MlCell ml_pattern_cell(const MlPlayer* player, uint32_t order, uint32_t channel, uint32_t row);

uint32_t ml_subsong_count(const MlPlayer* player);
const char* ml_subsong_name(const MlPlayer* player, uint32_t subsong);
uint32_t ml_voice_count(const MlPlayer* player);

const char* ml_info_title(const MlPlayer* player);
const char* ml_info_author(const MlPlayer* player);
const char* ml_info_text(const MlPlayer* player, int index);

// The player's state behind a song it opened; nullptr when the song is another player's.
MlPlayer* ml_from_nuade(NuadeSong* song);

#ifdef __cplusplus
}
#endif
