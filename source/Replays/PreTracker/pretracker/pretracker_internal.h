#pragma once

#include "pretracker.h"

#include <stdlib.h>

typedef uint8_t u8;
typedef int8_t i8;
typedef uint16_t u16;
typedef int16_t i16;
typedef uint32_t u32;
typedef int32_t i32;
typedef float f32;
typedef double f64;

static inline u16 read_be16(const u8* p) {
    return (u16)((p[0] << 8) | p[1]);
}

static inline u32 read_be32(const u8* p) {
    return ((u32)p[0] << 24) | ((u32)p[1] << 16) | ((u32)p[2] << 8) | p[3];
}

static inline u16 read_le16(const u8* p) {
    return (u16)((u16)p[0] | ((u16)p[1] << 8));
}

static inline i16 read_le16s(const u8* p) {
    return (i16)read_le16(p);
}

static inline u32 read_le32(const u8* p) {
    return (u32)p[0] | ((u32)p[1] << 8) | ((u32)p[2] << 16) | ((u32)p[3] << 24);
}

static inline f32 pretracker_clamp_sample(f32 x) {
    if (x > 127.0f / 128.0f)
        return 127.0f / 128.0f;
    if (x < -1.0f)
        return -1.0f;
    return x;
}

#ifndef nullptr
#define nullptr ((void*)0)
#endif

// Internal type forward declarations (not exposed in public API)
typedef struct SongState SongState;
typedef struct PlayerState PlayerState;
typedef struct MixerState MixerState;

// Constants matching raspberry_casket.asm & PreTracker 2.0
#define MAX_VOLUME 64
#define MAX_SPEED 0x2F
#define MAX_WAVES 24
#define MAX_INSTRUMENTS 32
#define MAX_INSTRUMENTS_V2 64
#define MAX_TRACK_DELAY 32
#define NOTE_OFF_PITCH 0x3D
#define NOTES_IN_OCTAVE 12
#define NUM_CHANNELS 4
#define AMIGA_CLOCK 3546895.0
#define SINC_TAPS 8
#define SINC_PHASES 128

// PreTracker 2.0 constants
#define PT2_VERSION 0x20
#define PT2_WAVE_STRUCT_SIZE 0x412 // 1042 bytes per wave in .prt v2.0
#define PT2_INST_HEADER_SIZE 20    // 20 bytes per instrument header in .prt v2.0
#define PT2_MAX_NODES 17           // 16 synth nodes + 1 Out node
#define PT2_NODE_SIZE 40           // 40 bytes per node in .prt v2.0
#define PT2_EXTRA_OCTAVES 2        // 2 extra octaves (1x + 0.5x + 0.25x = 1.75x)
#define PT2_SW_DELAY_SLOTS 32
#define PT2_SW_DELAY_FRAMES 128

extern const u16 s_log12_table[NOTES_IN_OCTAVE];
extern const u8 s_vib_speed_table[16];
extern const u8 s_vib_depth_table[16];
extern const u8 s_vib_delay_table[16];
extern const u8 s_ramp_up_16[16];
extern const i16 s_fast_roll_off_16[16];
extern const i16 s_roll_off_table[];
extern const i16 s_ramp_up_down_32[32];
extern const u16 s_modulator_ramp_8[8];
extern const u16 s_period_table[3 * NOTES_IN_OCTAVE + 1];
extern const f32 s_blep_table[8][5];
extern const f32 s_sinc_table[SINC_PHASES][SINC_TAPS];

// Amiga base period (samples per waveform cycle at the lowest note)
#define AMIGA_MAX_PERIOD 128
// Sample generation period: AMIGA_MAX_PERIOD = native resolution, 222 = HQ resolution
#define HQ_MAX_PERIOD AMIGA_MAX_PERIOD

// ============================================================================
// PreTracker 1.x structures
// ============================================================================

// WaveInfo (42 bytes, matches wi_* at raspberry_casket.asm:364-402)
typedef struct {
    u16 loop_start;       // $00 wi_loop_start_w
    u16 loop_end;         // $02 wi_loop_end_w
    u16 subloop_len;      // $04 wi_subloop_len_w
    u8 allow_9xx;         // $06 wi_allow_9xx_b
    u8 subloop_wait;      // $07 wi_subloop_wait_b
    u16 subloop_step;     // $08 wi_subloop_step_w
    u16 chipram;          // $0A wi_chipram_w
    u16 loop_offset;      // $0C wi_loop_offset_w
    u8 chord_note1;       // $0E wi_chord_note1_b
    u8 chord_note2;       // $0F wi_chord_note2_b
    u8 chord_note3;       // $10 wi_chord_note3_b
    u8 chord_shift;       // $11 wi_chord_shift_b
    u8 osc_unknown;       // $12 wi_osc_unknown_b (always $00?)
    u8 osc_phase_spd;     // $13 wi_osc_phase_spd_b
    u8 flags;             // $14 wi_flags_b
    u8 osc_phase_min;     // $15 wi_osc_phase_min_b
    u8 osc_phase_max;     // $16 wi_osc_phase_max_b
    u8 osc_basenote;      // $17 wi_osc_basenote_b
    u8 osc_gain;          // $18 wi_osc_gain_b
    u8 sam_len;           // $19 wi_sam_len_b (multiples of 128, zero-based)
    u8 mix_wave;          // $1A wi_mix_wave_b
    u8 vol_attack;        // $1B wi_vol_attack_b
    u8 vol_delay;         // $1C wi_vol_delay_b
    u8 vol_decay;         // $1D wi_vol_decay_b
    u8 vol_sustain;       // $1E wi_vol_sustain_b
    u8 flt_type;          // $1F wi_flt_type_b (1=LP, 2=HP, 3=BP, 4=notch)
    u8 flt_resonance;     // $20 wi_flt_resonance_b
    u8 pitch_ramp;        // $21 wi_pitch_ramp_b
    u8 flt_start;         // $22 wi_flt_start_b
    u8 flt_min;           // $23 wi_flt_min_b
    u8 flt_max;           // $24 wi_flt_max_b
    u8 flt_speed;         // $25 wi_flt_speed_b
    u8 mod_wetness;       // $26 wi_mod_wetness_b
    u8 mod_length;        // $27 wi_mod_length_b
    u8 mod_predelay;      // $28 wi_mod_predelay_b
    u8 mod_density;       // $29 wi_mod_density_b (bits 0-2: density, bits 3-4: unisono, bit 5: post)
} WaveInfo;                // $2A = 42 bytes

// WaveInfo flag bits (v1.x)
#define WI_FLAG_OSC_TYPE_MASK 0x03  // bits 0-1: 00=saw, 01=tri, 10=sqr, 11=noise
#define WI_FLAG_EXTRA_OCTAVES 0x04  // bit 2: needs extra octaves
#define WI_FLAG_BOOST         0x08  // bit 3: volume boost
#define WI_FLAG_PITCH_LINEAR  0x10  // bit 4: linear pitch ramp
#define WI_FLAG_VOL_FAST      0x20  // bit 5: fast volume envelope

// ============================================================================
// PreTracker 2.0 structures
// ============================================================================

typedef enum {
    PT2_LOOP_ONESHOT = 0,
    PT2_LOOP_LOOP    = 1,
    PT2_LOOP_SUBLOOP = 2,
} Pt2LoopMode;

typedef enum {
    PT2_NODE_NONE       = 0x00,
    PT2_NODE_OSC_SAW    = 0x01,
    PT2_NODE_OSC_TRI    = 0x02,
    PT2_NODE_OSC_PULSE  = 0x03,
    PT2_NODE_OSC_SINE   = 0x04,
    PT2_NODE_OSC_NOISE  = 0x05,
    PT2_NODE_MULTIPLY   = 0x06,
    PT2_NODE_ADD        = 0x07,
    PT2_NODE_ADD2       = 0x08,
    PT2_NODE_DISTORTION = 0x09,
    PT2_NODE_FILTER     = 0x0A,
    PT2_NODE_CHORD      = 0x0B,
    PT2_NODE_LOOP       = 0x0C,
    PT2_NODE_GET_WAVE   = 0x0D,
    PT2_NODE_ADSR       = 0x0E,
    PT2_NODE_DELAY      = 0x12,
    PT2_NODE_REVERB     = 0x13,
    PT2_NODE_MIX        = 0x14,
    PT2_NODE_XOR        = 0x15,
    PT2_NODE_BOOST      = 0x16,
    PT2_NODE_OUT        = 0xFF,
} Pt2NodeType;

typedef struct {
    i32 type;
    i8 inputs[3];   // -1 = literal param, 0..16 = source node index
    i16 params[8];  // literal parameters (up to 7 used by Chord)
    u8 flags;       // bit 0: muted/bypassed
} Pt2WaveNode;

typedef struct {
    u16 loop_start;
    u16 loop_end;
    u16 subloop_len;
    u8 allow_9xx;
    u8 subloop_wait;
    u16 subloop_step;
    u16 chipram;      // (sam_len + 1) * 128
    u16 loop_offset;  // play start offset
    u8 loop_mode;     // Pt2LoopMode: 0=oneshot, 1=loop, 2=subloop
    u8 flags;
    u8 sam_len;       // (sam_len + 1) * 128 bytes
    Pt2WaveNode nodes[PT2_MAX_NODES];
} WaveInfoV2;

typedef struct {
    u8 vibrato_delay;  // +0 (0..15)
    u8 vibrato_depth;  // +1 (0..15)
    u8 vibrato_speed;  // +2 (0..15)
    u8 adsr_attack;    // +3 (0..255)
    u8 adsr_decay;     // +4 (0..255)
    u8 adsr_sustain;   // +5 (0..64)
    u8 adsr_release;   // +6 (0..255)
    u8 pattern_steps;  // +7 (usually 32)
    u8 delay_steps;    // +8 (0..63)
    u8 delay_feedback; // +9 (0..15)
    u8 volume;         // +10 (0..64)
    u8 wave;           // +11 (0=none, 1..24)
    u8 arp_speed;      // +12 (0..15)
    u8 delay_volume;   // +13 (0..63)
    u8 delay_flags;    // +14 (bit 0: 0=step-synced, 1=tick-synced)
    bool has_manual_arp; // cached at parse time: true if instrument pattern uses E0x/E1x
} InstrumentInfoV2;

// ============================================================================
// Pattern & Instrument Commands
// ============================================================================

typedef enum {
    PAT_CMD_PLAY_2ND_INST     = 0x00, // 0xx: Play 2nd instrument
    PAT_CMD_SLIDE_UP          = 0x01, // 1xx: Slide up
    PAT_CMD_SLIDE_DOWN        = 0x02, // 2xx: Slide down
    PAT_CMD_TONE_PORTAMENTO   = 0x03, // 3xx: Tone portamento
    PAT_CMD_SET_VIBRATO       = 0x04, // 4xx: Set vibrato
    PAT_CMD_TRACK_DELAY       = 0x05, // 5xy: Track delay
    PAT_CMD_ADD_WAVE          = 0x06, // 6xx: Add wave (PT2)
    PAT_CMD_ADD_WAVE_OVERRIDE = 0x07, // 7xx: Add wave override (PT2)
    PAT_CMD_VOL_SLIDE_REPEAT  = 0x08, // 8xy: Volume slide + slide repeat (PT2)
    PAT_CMD_SET_WAVE_OFFSET   = 0x09, // 9xx: Set wave offset
    PAT_CMD_VOLUME_RAMP       = 0x0A, // Axy: Volume ramp
    PAT_CMD_POSITION_JUMP     = 0x0B, // Bxx: Position jump
    PAT_CMD_SET_VOLUME        = 0x0C, // Cxx: Set volume
    PAT_CMD_PATTERN_BREAK     = 0x0D, // Dxx: Pattern break
    PAT_CMD_EXTENDED          = 0x0E, // Exy: Extended commands
    PAT_CMD_SET_SPEED         = 0x0F, // Fxx: Set speed
} PatternCmd;

// Pattern extended sub-commands (Exy)
typedef enum {
    PAT_EXT_FINE_SLIDE_UP   = 0x01, // E1x: Fine slide up
    PAT_EXT_FINE_SLIDE_DOWN = 0x02, // E2x: Fine slide down
    PAT_EXT_NOTE_OFF_DELAY  = 0x0A, // EAx: Note off in x sub steps
    PAT_EXT_NOTE_DELAY      = 0x0D, // EDx: Note delay in x sub steps
} PatternExtCmd;

// Instrument commands
typedef enum {
    INST_CMD_SELECT_WAVE         = 0x00, // 0xx: Select wave (with sync)
    INST_CMD_SLIDE_UP            = 0x01, // 1xx: Slide up
    INST_CMD_SLIDE_DOWN          = 0x02, // 2xx: Slide down
    INST_CMD_ADSR                = 0x03, // 30x: ADSR control
    INST_CMD_SELECT_WAVE_NOSYNC  = 0x04, // 4xx: Select wave (no sync)
    INST_CMD_SELECT_WAVE_RESTART = 0x05, // 5xx: Select wave & restart (PT2)
    INST_CMD_VOLUME_SLIDE        = 0x0A, // Axy: Volume slide
    INST_CMD_JUMP_TO_STEP        = 0x0B, // Bxx: Jump to step
    INST_CMD_SET_VOLUME          = 0x0C, // Cxx: Set volume
    INST_CMD_USE_PAT_ARP         = 0x0E, // E0x/E1x: Use pattern arpeggio
    INST_CMD_SET_SPEED           = 0x0F, // Fxx: Set speed
} InstrumentCmd;

// ADSR sub-command values (cmd_data for INST_CMD_ADSR)
typedef enum {
    ADSR_CMD_RELEASE = 1, // 301: Trigger release
    ADSR_CMD_RESTART = 2, // 302: Restart attack from 0
} AdsrCmd;

// ADSR phases
typedef enum {
    ADSR_PHASE_ATTACK  = 0,
    ADSR_PHASE_DECAY   = 1,
    ADSR_PHASE_SUSTAIN = 2,
    ADSR_PHASE_RELEASE = 3,
} AdsrPhase;

// Oscillator types (v1.x, bits 0-1 of wi_flags_b)
typedef enum {
    OSC_TYPE_SAWTOOTH = 0,
    OSC_TYPE_TRIANGLE = 1,
    OSC_TYPE_SQUARE   = 2,
    OSC_TYPE_NOISE    = 3,
} OscType;

// Filter types (v1.x)
typedef enum {
    FILTER_NONE     = 0,
    FILTER_LOWPASS  = 1,
    FILTER_HIGHPASS = 2,
    FILTER_BANDPASS = 3,
    FILTER_NOTCH    = 4,
} FilterType;

// Mod density bit field layout (v1.x)
#define MOD_DENSITY_MASK   0x07
#define MOD_UNISONO_SHIFT  3
#define MOD_UNISONO_MASK   0x03
#define MOD_POST_FLAG      0x20

// Pitch control byte bits
#define PITCH_CTRL_INST_HI   0x80 // bit 7: high bit of instrument number
#define PITCH_CTRL_HAS_ARP   0x40 // bit 6: has arpeggio notes
#define PITCH_CTRL_NOTE_MASK 0x3F // bits 0-5: note value

// InstrumentInfo (v1.x, 8 bytes raw from PRT file)
typedef struct {
    u8 vibrato_delay;
    u8 vibrato_depth;
    u8 vibrato_speed;
    u8 adsr_attack;
    u8 adsr_decay;
    u8 adsr_sustain;
    u8 adsr_release;
    u8 pattern_steps;
} InstrumentInfo;

// UnpackedInstrumentInfo (v1.x)
typedef struct {
    i16 vibrato_delay;
    i16 vibrato_depth;
    i16 vibrato_speed;
    u8 adsr_release;
    u8 _pad0;
    i16 adsr_attack;
    i16 adsr_decay;
    i16 adsr_sustain;
    u8 pattern_steps;
    u8 _pad1;
} UnpackedInstrumentInfo;

// Oscillator buffers per note (v1.x)
typedef struct {
    f32 saw_waves[HQ_MAX_PERIOD];
    f32 sqr_waves[HQ_MAX_PERIOD];
    f32 tri_waves[HQ_MAX_PERIOD];
    u16 wave_length;
} OscNoteBuffers;

// SongState (shared between v1.x and v2.0)
struct SongState {
    bool is_v2;                                          // true for PreTracker 2.0 (version 0x20)
    WaveInfo* waveinfo_table[MAX_WAVES];                 // v1.x wave info pointers
    WaveInfoV2 waveinfo_v2[MAX_WAVES];                   // v2.0 unpacked wave info structs
    u8* inst_patterns_table[MAX_INSTRUMENTS_V2];         // instrument pattern pointers (v1: 32, v2: 64)
    u32 wavelength_table[MAX_WAVES];                     // base sample length in frames
    u32 wavetotal_table[MAX_WAVES];                      // total sample length including extra octaves
    u8 wavegen_order_table[MAX_WAVES];                   // v1.x wave generation order
    u8 num_waves;
    u8 num_steps;
    u8 num_patterns;
    u8 num_subsongs;
    u8 num_instruments;
    u8* patterns_ptr;
    u16 curr_pat_pos;
    u16 pat_pos_len;
    u16 pat_restart_pos;
    u8* pos_data_adr;
    WaveInfo* waveinfo_ptr;                              // v1.x raw waveinfo base
    u8* pattern_table[256];
    UnpackedInstrumentInfo inst_infos[MAX_INSTRUMENTS];  // v1.x instrument infos
    InstrumentInfoV2 inst_infos_v2[MAX_INSTRUMENTS_V2];  // v2.0 instrument infos
};

// Output channel data (shared between v1.x, v2.0, and mixer)
typedef struct {
    u32 sam_ptr_offset;   // sample pointer offset into sample_buffer_ptr
    u16 length;           // playback length in samples
    u16 loop_offset;      // loop start offset (0xFFFF = no loop)
    u16 period;           // Amiga Paula period
    u8 volume;            // 0-64
    u8 trigger;           // non-zero on sample retrigger
    u32 unused;
} OutputChannelData;

// PreTracker 2.0 software delay recorded frame
typedef struct {
    u16 period;
    u16 length;
    u16 loop_offset;
    u32 sam_ptr_offset;
    u8 volume;
} Pt2DelayFrame;

// PreTracker 2.0 software delay slot (32 slots per channel)
typedef struct {
    u8 delay_total;     // +0x00: delay steps/ticks
    u8 delay_countdown; // +0x01: countdown until playback
    f32 vol_scale;      // +0x04: current volume scale (starts at delay_volume / 63.0f)
    f32 feedback;       // +0x08: decay multiplier per repeat (delay_feedback / 15.0f)
    u8 active;          // +0x0C: slot in use
    u8 recording;       // +0x0D: currently recording output frames
    u8 zero_vol_count;  // +0x0E: consecutive zero-volume frames (stops recording at 2)
    u8 tick_mode;       // +0x0F: 0=step-synced, 1=tick-synced
    u16 rec_len;        // +0x10: recorded frame count
    u16 rec_pos;        // +0x12: recording write cursor
    u16 play_pos;       // +0x14: playback read cursor
    Pt2DelayFrame frames[PT2_SW_DELAY_FRAMES];
} Pt2SwDelaySlot;

// PreTracker 2.0 per-channel extra state
typedef struct {
    u16 add_wave_once;         // 6xx (reset after wave select)
    u16 add_wave_override;     // 7xx (persists until 700 or new instrument)
    u16 add_wave_override_cnt; // tracks whether 7xx was used by current inst
    i16 last_pitch_slide;      // remembered 1xx/2xx for 8xy
    i16 pat_vol_slide;         // 16-bit signed pattern volume slide (Axy / 8xy)
    i16 inst_vol_slide;        // 16-bit signed instrument volume slide (Axy)
    u16 inst_vol_default;      // inst->volume (0..64)
    u16 arp_speed;             // inst->arp_speed (0..15)
    u16 arp_countdown;         // frames until next auto-arp note
    u8 arp_cursor;             // auto-arp index 0..3
    u8 vib_override;           // set by 4xx so new_inst doesn't reset vibrato
    i32 subloop_pos;           // 32-bit subloop byte offset
    i16 subloop_dir;           // +1 forward, -1 backward
    u16 subloop_wait;          // subloop countdown (also 2-tick loop transition wait)
    u16 last_trigger_len;      // 0xFFFF = don't retrigger on length change
    // Floating-point ADSR state (PT2)
    i32 adsr_phase;            // 0=attack, 1=decay, 2=sustain, 3=release
    u8 adsr_attack;
    u8 adsr_decay;
    u8 adsr_sustain;
    u8 adsr_release;
    f32 adsr_level;            // 0.0f..1.0f
    // Vibrato state (PT2)
    i16 vib_pos;
    i16 vib_depth;
    i16 vib_speed;
    u16 vib_delay;
    // Software delay state (PT2)
    u8 sw_delay_count;
    i8 sw_delay_playing;       // -1 = none, 0..31 = playing slot index
    u8 sw_delay_step_timer;    // countdown for step-synced delay after F00 stop
    // Current wave / instrument pointers
    const WaveInfoV2* wave_v2;
    const InstrumentInfoV2* inst_v2;
    // Note off countdown (set by cell[3] & 1)
    i8 note_off_countdown;
    Pt2SwDelaySlot* sw_delay_slots; // heap-allocated array of PT2_SW_DELAY_SLOTS (only for v2)
} Pt2ChannelState;

// Per-channel data (matches pcd_* for v1.x, plus embedded Pt2ChannelState for v2.0)
typedef struct {
    i16 pat_portamento_dest;
    i16 pat_pitch_slide;
    i8 pat_vol_ramp_speed;
    u8 pat_2nd_inst_num4;
    u8 pat_2nd_inst_delay;
    u8 wave_offset;
    i16 inst_pitch_slide;
    i16 inst_sel_arp_note;
    i16 inst_note_pitch;
    i16 inst_curr_port_pitch;
    u8 inst_line_ticks;
    u8 inst_pitch_pinned;
    i8 inst_vol_slide;
    u8 inst_step_pos;
    u16 inst_wave_num;
    u8 track_delay_offset;
    u8 inst_speed_stop;
    i16 inst_pitch;
    i16 inst_vol;
    u8 loaded_inst_vol;
    u8 pat_vol;
    u8 arp_notes[4];
    u16 last_trigger_pos;
    u8 pat_portamento_speed;
    u8 pat_adsr_rel_delay;
    u8 note_off_delay;
    u8 inst_pattern_steps;
    u8 note_delay;
    u8 track_delay_steps;
    u8 track_delay_vol16;
    u8 track_init_delay;
    u16 inst_num4;
    u16 inst_subloop_wait;
    u16 inst_loop_offset;
    UnpackedInstrumentInfo* inst_info_ptr;
    WaveInfo* waveinfo_ptr;
    u8 channel_mask;
    u8 channel_num;
    u16 adsr_phase;
    u16 adsr_volume;
    u8 adsr_phase_speed;
    u8 inst_ping_pong_dir;
    u16 adsr_pos;
    u16 adsr_vol64;
    u8 new_inst_num;
    u8 _pad0;
    u16 vibrato_pos;
    u16 vibrato_delay;
    u16 vibrato_depth;
    u16 vibrato_speed;
    u8 adsr_release;
    u8 _pad1;
    OutputChannelData out;
    OutputChannelData track_delay_buffer[MAX_TRACK_DELAY];
    Pt2ChannelState v2;
} PerChannelData;

// Per-channel mixer state
typedef struct {
    f64 frac_pos;       // fractional sample position for resampling
    f64 speed;          // advance per output sample = freq / output_rate
    f32* sample_data;   // resolved pointer to sample data
    f32* loop_data;     // loop buffer (set on trigger or non-trigger update, used on wrap)
    u32 sample_length;  // playback length in samples
    u32 loop_length;    // length to use when switching to loop_data on wrap
    u32 loop_offset;    // loop start offset (0xFFFF = no loop)
    bool active;        // channel producing sound
    f32 volume;         // final volume as float 0..1
    f32 pan_left;       // stereo pan gain
    f32 pan_right;      // stereo pan gain
    // BLEP anti-aliasing state
    f32 prev_sample;
    f32 prev_volume;
    f32 blep_buf[8];
    f32 vol_blep_buf[8];
    i32 blep_read_idx;
    i32 blep_count;
    i32 vol_blep_read_idx;
    i32 vol_blep_count;
    f32 sub_accum;
    f32 blep_step;
    f32 blep_wrap;
} MixerChannel;

// PlayerState
struct PlayerState {
    u8 pat_curr_row;
    u8 next_pat_row;
    u8 next_pat_pos;
    u8 pat_speed_even;
    u8 pat_speed_odd;
    u8 pat_line_ticks;
    u8 pat_stopped;
    u8 songend_detected;
    u8 loop_pattern;
    u8 raw_speed_v2;     // PT2 raw speed byte (for shuffle/funk speed)
    u16 trigger_mask;
    SongState* my_song;
    f32* sample_buffer_ptr;
    u32 copperlist_ptr;
    f32* wave_sample_table[MAX_WAVES];
    u16 period_table[16 * NOTES_IN_OCTAVE * 3];
    PerChannelData channeldata[NUM_CHANNELS];
    OscNoteBuffers osc_buffers[NOTES_IN_OCTAVE];
    u32 precalc_sample_size;
    u32 precalc_progress_ptr;
    u16 wg_wave_ord_num;
    f32* wg_curr_sample_ptr;
    f32* wg_curr_samend_ptr;
    u16 wg_curr_sample_len;
    u8 wg_chord_note_num;
    u8 wg_unisono_run;
    u16 wg_chord_flag;
    u8 wg_chord_pitches[4];
    i32 wg_osc_speed;
    f32 wg_flt_taps[4];
};

// Top-level mixer state
struct MixerState {
    MixerChannel channels[NUM_CHANNELS];
    u32 output_rate;
    u32 samples_per_tick;
    u32 samples_until_tick;
    i32 solo_channel;
    f32 stereo_mix;
    u8 interp_mode;
    u32 haas_delay_samples;
    f32 haas_blend;
    f32 haas_buf_l[64];
    f32 haas_buf_r[64];
    u32 haas_write_idx;
    f32* sample_buffer_ptr;
    u32 sample_buffer_size;
};

// Internal subsystem interfaces
bool pretracker_read_name_record(const u8** cursor, const u8* end, char* output, size_t output_size);
u32  pretracker_parse_song(SongState* song, u8* prt_data, u32 prt_size, int subsong);
bool pretracker_apply_subsong(SongState* song, u8* prt_data, u32 prt_size, int subsong);
void pretracker_rebuild_pattern_table(SongState* song);

// v1.x engine
void pretracker_player_init(PlayerState* player, f32* sample_buffer, SongState* song);
void pretracker_wavegen_generate(PlayerState* player);
void pretracker_player_tick(PlayerState* player);
void pretracker_init_channel(PerChannelData* channel, const SongState* song, u8 channel_num);
void pretracker_player_start(PlayerState* player, SongState* song);
bool pretracker_player_is_finished(const PlayerState* player);

// v2.0 engine
void pretracker_v2_player_init(PlayerState* player, f32* sample_buffer, SongState* song);
void pretracker_v2_player_free(PlayerState* player);
void pretracker_v2_wavegen_generate(PlayerState* player, PreWaveQuality quality);
void pretracker_v2_player_start(PlayerState* player, SongState* song);
void pretracker_v2_player_tick(PlayerState* player);

// Mixer (shared by v1.x and v2.0)
void pretracker_mixer_init(MixerState* mixer, u32 output_rate);
void pretracker_mixer_start(MixerState* mixer, const PlayerState* player, const SongState* song);
int  pretracker_mixer_render(PlayerState* player, MixerState* mixer, f32* buffer, int num_frames,
                             f32** scopes, int num_scopes);
int  pretracker_mixer_muted(PlayerState* player, MixerState* mixer, int num_frames); // rePlayer
