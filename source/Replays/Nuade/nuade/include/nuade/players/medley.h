// SPDX-License-Identifier: MIT
// Medley player (Paul van der Valk, "MSO" files), translated from the DeliTracker player "Medley" V0.95 (the UADE
// eagleplayer V0.1 is the same replayer, but it never sets the song's tempo). A song is one file: the "MSOB" mark and
// four tables (songs, tracks, instruments, waves), maybe wrapped in an Amiga object file. A song names its tempo and
// gives each of the four voices a track (a list of notes and commands), an instrument and a volume; an instrument is a
// sample, a looped sample or a waveform synthesised from a wave by adding two reads of it, with an envelope and up to
// four modulators. The player holds the replayer.

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <nuade/nuade.h>
#include <nuade/paula.h>
#include <nuade/voice.h>

#ifdef __cplusplus
extern "C" {
#endif

#define MDL_VOICES 4

// The CIA clock: the timebase of the tick length.
#define MDL_TIMEBASE_HZ 709379
// The shortest player tick, in 1 / MDL_TIMEBASE_HZ seconds: a song that names a shorter one plays at this.
#define MDL_MIN_TICK_LENGTH 0x1000
// The tick until a song sets its own.
#define MDL_DEFAULT_TICK_LENGTH 0x3000

#define MDL_MODULATORS 4
// Calls and loops nest this deep; one more does nothing.
#define MDL_STACK_DEPTH 8
#define MDL_REGIONS 8
#define MDL_VOLUME_STEPS 64

typedef struct MdlPlayer MdlPlayer;

typedef struct MdlTickResult {
    uint32_t length; // until the next tick, in 1 / MDL_TIMEBASE_HZ seconds
    bool looped;     // a voice reached the end of its track: the player calls SongEnd; or, which the player does
                     // not report, every voice finished a pass of the endless loop that is its whole track
    bool ended;      // the song read memory the port does not model: later ticks do nothing
} MdlTickResult;

typedef struct MdlVoiceState {
    int note;       // semitones from C-0 of the last note started, -1 if none; one below C-0 shows in the lowest octave
    int instrument; // the instrument number that note plays, -1 if none
} MdlVoiceState;

// The pattern display. The voices run their own tracks with calls and loops, so it shows one pass of the subsong as it
// plays, cut into patterns of equal length where the voices start their blocks (a called track, a pass of a loop).

// Ticks one row spans. The known songs place their notes on multiples of 6 ticks, bar a few.
#define MDL_ROW_TICKS 6
#define MDL_CELL_EFFECTS 3
// Notes of a cell count from this many octaves below C-0.
#define MDL_CELL_OCTAVES_BELOW 1

// The effects of a cell: the number of the track command in the high byte, its parameter in the low byte.
#define MDL_EFFECT_RANDOM_TRACK 0x400 // the count of tracks to pick from
#define MDL_EFFECT_CALL 0x500         // the track
#define MDL_EFFECT_LOOP 0x600         // the passes (0 = 256)
#define MDL_EFFECT_TRANSPOSE 0x800    // semitones, a signed byte
#define MDL_EFFECT_TIE 0x900          // not a command: the note only changes the pitch of the one before

typedef struct MdlCell {
    int16_t note;                     // NUADE_CELL_EMPTY, NUADE_NOTE_OFF or semitones
    int16_t instrument;               // as MdlVoiceState.instrument, NUADE_CELL_EMPTY without a note
    int16_t volume;                   // the voice volume set here (0-127, 63 = full), else NUADE_CELL_EMPTY
    int16_t effect[MDL_CELL_EFFECTS]; // NUADE_CELL_EMPTY past the last one
    bool block;                       // a block of the track starts here
} MdlCell;

// The most rows of a pattern, and the fewest the search for its length tries.
#define MDL_MAX_PATTERN_ROWS 64
#define MDL_MIN_PATTERN_ROWS 16

typedef struct MdlScore {
    MdlCell* cells; // rows * MDL_VOICES, row by row; null if there is no score
    uint32_t rows;
    uint32_t loop_tick;    // where the song goes on after the last row
    uint32_t pattern_rows; // rows of each pattern; the last one can be shorter
    uint32_t orders;       // patterns in the pass
    uint32_t* patterns;    // the number of the pattern at each order: orders with the same notes share one
    int subsong;
} MdlScore;

typedef struct MdlPosition {
    uint32_t order;
    uint32_t pattern;
    uint32_t row; // within the pattern
    uint32_t rows;
    uint32_t tick; // within the row
} MdlPosition;

typedef enum MdlTable {
    MdlTable_Song = 0,
    MdlTable_Track,
    MdlTable_Instrument,
    MdlTable_Wave,
    MdlTable_Count
} MdlTable;

// The module as the replayer sees its memory. Every read goes through the readers below; a read outside the file sets
// `unmapped`, because the port does not model what Amiga memory holds there.
typedef struct MdlModule {
    uint8_t* bytes; // the file followed by zeros (nuade_paula_padded_copy)
    uint32_t size;
    uint32_t base[MdlTable_Count]; // the first entry of each table; the byte before it holds the highest index
    uint16_t subsong_count;
    bool unmapped;
} MdlModule;

// A song: four voices with a track, an instrument and a volume each, and the settings all of them share.
typedef struct MdlSong {
    uint16_t tick_length;                 // the CIA timer value: the tempo
    uint8_t track[MDL_VOICES];            // track number, 0 = the voice is not used
    uint8_t instrument[MDL_VOICES];       // 0 = default_instrument
    uint8_t default_instrument;           // 0 = instrument 1
    int8_t transpose;                     // added to every note
    uint8_t speed;                        // ticks between two voice updates, minus one
    uint8_t arpeggio;                     // the arpeggio table
    uint8_t arpeggio_speed;               // ticks per arpeggio frame, 0 = off
    uint8_t master_volume;                // 0..63
    uint8_t random_wait_min[MDL_VOICES];  // 0 = the voice plays its track; else it restarts at random
    uint8_t random_wait_mask[MDL_VOICES]; // the random part of the wait, as a mask plus one
    uint8_t voice_volume[MDL_VOICES];     // 0..63
} MdlSong;

typedef enum MdlInstrumentType {
    MdlInstrumentType_Sample = 0,  // the whole wave, looped
    MdlInstrumentType_Looped = 1,  // a window of the wave, moved by a modulator
    MdlInstrumentType_Synth = 2,   // two reads of the wave added into a buffer
    MdlInstrumentType_OneShot = 3, // the whole wave at the note start, then silence
} MdlInstrumentType;

typedef struct MdlModulatorSetup {
    uint8_t kind;       // MdlModulatorKind
    bool gate;          // the output is the full level or nothing
    bool free_running;  // keeps its level at a note start
    bool one_shot;      // stays down after the fall instead of rising again
    bool invert;        // the output is level - value
    uint8_t delay;      // ticks before it moves
    uint8_t top_start;  // 0, or the voice flag (1 or 2) that starts it at the top
    uint8_t half_start; // 0, or the voice flag (1 or 2) that starts it at half level
    uint16_t level;     // the top
    uint16_t rise;      // per update
    uint16_t fall;      // per update
} MdlModulatorSetup;

typedef struct MdlInstrument {
    MdlInstrumentType type; // a value above OneShot acts as OneShot
    uint8_t window;         // Looped: the start of the window
    uint8_t phase;          // Synth: the start of the first read
    int8_t transpose;
    uint8_t wave[MDL_REGIONS]; // the wave of each note range, 0 = the one below
    uint8_t tone;              // Synth: the steps of the two reads, a nibble each
    uint16_t max_level;        // the envelope
    uint16_t sustain_level;
    uint16_t attack;
    uint16_t decay;
    uint16_t release;
    MdlModulatorSetup modulator[MDL_MODULATORS];
} MdlInstrument;

typedef struct MdlWave {
    uint16_t length;  // bytes of data
    uint8_t octave;   // the octave of the data's pitch
    bool second_half; // Looped: the window can be in the second half
    uint32_t data;    // the offset of the first byte
} MdlWave;

typedef struct MdlModulatorState {
    uint16_t value;
    uint8_t delay;
    bool falling;
} MdlModulatorState;

typedef struct MdlVoice {
    NuadePaulaChannel paula;
    bool restart_sound; // the next register write starts the sample again instead of queueing it
    int index;
    int8_t* wave_buffer; // this voice's part of the chip memory
    bool active;
    bool sequence_running;
    uint32_t sequence; // the next byte of the track
    uint32_t restart;  // where the track starts
    uint8_t duration;  // ticks left of the note
    uint8_t divider;   // counts the ticks between two updates
    uint8_t note;
    bool key_on;
    bool retrigger; // the note starts again (a rest or a tied note does not)
    bool new_step;  // a note or rest was read: the pitch is recalculated
    uint8_t note_offset;
    uint8_t instrument_number;
    MdlInstrument instrument;
    uint8_t random_wait_min;
    uint8_t random_wait_mask;
    uint8_t random_wait;
    uint8_t volume_table[MDL_VOLUME_STEPS];
    uint32_t call_stack[MDL_STACK_DEPTH];
    uint8_t call_depth;
    uint32_t loop_start[MDL_STACK_DEPTH];
    uint8_t loop_count[MDL_STACK_DEPTH];
    uint8_t loop_passes[MDL_STACK_DEPTH]; // the count each loop started with
    uint8_t loop_depth;
    bool pass_done; // the endless loop of the track went back to its start since the last song loop
    // The pitch
    uint16_t base_period;
    uint16_t period;
    int16_t detune;
    uint8_t octave; // the note's octave (the note range for a sampled instrument)
    MdlWave wave;
    bool wave_built;
    uint16_t wave_phase;
    uint8_t period_shift;
    uint16_t wave_words;
    // The envelope and modulators
    uint16_t envelope;
    bool decaying;
    uint16_t volume;
    uint16_t window_offset;
    uint16_t phase_offset;
    uint8_t tone_offset;
    MdlModulatorState modulator[MDL_MODULATORS];
    // Display only: the replayer keeps none of these
    int pitch_note;       // the pitch of the last step in semitones from C-0, can be negative
    int shown_note;       // the same of the last note
    int shown_instrument; // that note's instrument
    bool shown_key;       // the last step was a note, not a rest
    bool cell_read;       // `cell` holds a step read in this tick
    MdlCell cell;
} MdlVoice;

struct MdlPlayer {
    MdlModule module;
    uint8_t* chip; // the silence and the wave buffers; AUDxLC of a voice can point here
    MdlSong song;
    bool playing;
    bool song_end; // a voice reached the end of its track in this tick
    bool ended;
    bool stalled; // a track step ran MDL_MAX_STEP_COMMANDS items (a module the proof accepted never does)
    uint16_t tick_count;
    uint16_t random_state;
    uint16_t tick_length;
    int8_t transpose;
    uint8_t speed;
    uint8_t arpeggio;
    uint8_t arpeggio_speed;
    uint8_t arpeggio_counter;
    uint8_t arpeggio_position;
    uint8_t volume_table[MDL_VOLUME_STEPS];
    MdlVoice voices[MDL_VOICES];
    MdlScore score;      // of the subsong that plays
    uint32_t score_tick; // ticks run since the score's first row, the last one included
};

// The eagleplayer's Check2 (the "MSOB" mark) plus what this port needs: the four tables inside the file and a static
// proof that no subsong reads anything outside the file or the memory the port models (see mdl_coverage.c).
bool mdl_probe(const uint8_t* data, size_t size);

// Copies and parses the module; null when `mdl_probe` rejects it.
MdlPlayer* mdl_create(const uint8_t* data, size_t size);
void mdl_destroy(MdlPlayer* player);

int mdl_subsong_count(const MdlPlayer* player);

// (Re)start a subsong (0-based) from its beginning; the player drives `voices` (Paula channel n = voice n).
bool mdl_start(MdlPlayer* player, int subsong, NuadeVoices* voices);

MdlTickResult mdl_tick(MdlPlayer* player, NuadeVoices* voices);

MdlVoiceState mdl_voice_state(const MdlPlayer* player, int voice);

// The score of the subsong mdl_start set (no cells before that), the rows of the pattern at an order (0 past the last
// one), and the place that plays.
const MdlScore* mdl_score(const MdlPlayer* player);
uint32_t mdl_order_rows(const MdlScore* score, uint32_t order);
MdlPosition mdl_position(const MdlPlayer* player);

// The instrument table, numbered as MdlVoiceState.instrument (the table entry minus one). A sample, looped-window or
// one-shot instrument plays 8-bit PCM from its wave (for a note range with no wave of its own, the nearest below);
// the sound is the wave of the lowest note range. A synth instrument builds its sound at run time: false.
// `loop_length` 0: the sound does not repeat as a whole.
int mdl_sample_count(MdlPlayer* player);
bool mdl_sample_pcm(MdlPlayer* player, int n, const int8_t** data, uint32_t* length, uint32_t* loop_length);

// The player's state behind a song it opened; 0 when the song is another player's.
MdlPlayer* mdl_from_nuade(NuadeSong* song);

#ifdef __cplusplus
}
#endif
