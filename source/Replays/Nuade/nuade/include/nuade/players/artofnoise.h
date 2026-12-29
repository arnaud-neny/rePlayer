// SPDX-License-Identifier: MIT
// Art of Noise (AON4 / AON8) replayer public API.

#pragma once

#include <nuade/nuade.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define AON_MAX_CHANNELS 8
#define AON_ROWS_PER_PATTERN 64
#define AON_MAX_ARPEGGIOS 16
#define AON_ARPEGGIO_LENGTH 4
#define AON_TIMEBASE_HZ 709379u

typedef struct AonPlayer AonPlayer;

typedef struct AonPosition {
    uint32_t order;
    uint32_t pattern;
    uint32_t row;
    uint32_t tick;
    uint32_t speed;
    uint32_t tempo;
} AonPosition;

typedef struct AonVoiceState {
    int32_t note;       // 0..59 (C--1..B-3), -1 if none
    int32_t instrument; // 0-based instrument index, -1 if none
    uint8_t volume;     // 0..64
    uint8_t synth_vol;  // 0..127
    uint8_t track_vol;  // 0..64
    uint16_t period;
    uint8_t effect;
    uint8_t effect_arg;
} AonVoiceState;

typedef struct AonCell {
    uint8_t note;       // 0 = none, 1..60 = chromatic note
    uint8_t instrument; // 0 = none, 1..63
    uint8_t arpeggio;   // 0..15
    uint8_t effect;     // 0..33
    uint8_t effect_arg;
} AonCell;

typedef struct AonSamplePcm {
    const char* name;
    const int8_t* data;
    uint32_t frames;
    uint32_t loop_start;
    uint32_t loop_frames;
} AonSamplePcm;

typedef struct AonTickResult {
    uint32_t length; // in AON_TIMEBASE_HZ (709379 Hz PAL CIA) units
    bool looped;
    bool ended;
} AonTickResult;

bool aon_probe(const uint8_t* data, size_t size);
AonPlayer* aon_create(const uint8_t* data, size_t size);
void aon_destroy(AonPlayer* player);

void aon_set_hq_mode(AonPlayer* player, bool enabled);
bool aon_hq_mode(const AonPlayer* player);

bool aon_start(AonPlayer* player, NuadeVoices* voices);
AonTickResult aon_tick(AonPlayer* player, NuadeVoices* voices);

uint32_t aon_channel_count(const AonPlayer* player);
uint32_t aon_order_count(const AonPlayer* player);
uint32_t aon_pattern_count(const AonPlayer* player);
uint32_t aon_instrument_count(const AonPlayer* player);
int32_t aon_order_pattern(const AonPlayer* player, uint32_t order);

const char* aon_title(const AonPlayer* player);
const char* aon_author(const AonPlayer* player);
const char* aon_remarks(const AonPlayer* player);
const char* aon_instrument_name(const AonPlayer* player, uint32_t index);

AonPosition aon_position(const AonPlayer* player);
AonVoiceState aon_voice_state(const AonPlayer* player, uint32_t channel);
AonCell aon_pattern_cell(const AonPlayer* player, uint32_t pattern, uint32_t row, uint32_t channel);
bool aon_sample_pcm(const AonPlayer* player, uint32_t index, AonSamplePcm* out);

AonPlayer* aon_from_nuade(NuadeSong* song);

#ifdef __cplusplus
}
#endif
