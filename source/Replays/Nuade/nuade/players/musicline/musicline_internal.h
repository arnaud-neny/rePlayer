// SPDX-License-Identifier: MIT
// Musicline player: internal structures, constants, tables, and declarations.

#pragma once

#include <math.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "nuade_base.h"
#include <nuade/players/musicline.h>

#define ML_MAX_INSTRUMENTS 256
#define ML_MAX_TUNES 256
#define ML_EMPTY_PART_INDEX 1024
#define ML_MAX_PARTS (ML_EMPTY_PART_INDEX + 1)
#define ML_PART_SIZE 128
#define ML_MAX_FX_CHANGES_PER_LINE ML_MAX_FX
#define ML_INST_SLOTS 4
#define ML_MAX_INTERNAL_TICK 1200
#define ML_SOFT_MIX_MAX 4096
#define ML_DEFAULT_SURROUND_BUFF_SAMPLES 4096
#define ML_PI 3.1415926535897932384626433832795f

// Binary format offsets (TUNE / PART / SMPL / INST)

#define ML_TUNE_TITLE 0
#define ML_TUNE_TEMPO 32
#define ML_TUNE_SPEED 34
#define ML_TUNE_GROOVE 35
#define ML_TUNE_VOLUME 36
#define ML_TUNE_PLAYMODE 38
#define ML_TUNE_CHANNELS 39
#define ML_TUNE_CH1_PTR 40
#define ML_TUNE_LOADSIZE (ML_TUNE_CH1_PTR - ML_TUNE_TITLE)

#define ML_SMPL_TITLE 0
#define ML_SMPL_TYPE 33
#define ML_SMPL_POINTER 34
#define ML_SMPL_LENGTH 38
#define ML_SMPL_REP_POINTER 40
#define ML_SMPL_REP_LENGTH 44
#define ML_SMPL_FINE_TUNE 46
#define ML_SMPL_SEMI_TONE 48
#define ML_SMPL_SAMPLE_DATA 50
#define ML_SMPL_SIZEOF (ML_SMPL_SAMPLE_DATA - ML_SMPL_TITLE)

#define ML_INST_TITLE 0
#define ML_INST_SMPL_NUMBER 32
#define ML_INST_SMPL_TYPE 33
#define ML_INST_SMPL_LENGTH 38
#define ML_INST_SMPL_REP_LENGTH 44
#define ML_INST_FINE_TUNE 46
#define ML_INST_SEMI_TONE 48
#define ML_INST_SMPL_START 50
#define ML_INST_SMPL_END 52
#define ML_INST_SMPL_REP_START 54
#define ML_INST_SMPL_REP_LEN 56
#define ML_INST_VOLUME 58
#define ML_INST_TRANSPOSE 60
#define ML_INST_SLIDE_SPEED 61
#define ML_INST_EFFECTS1 62
#define ML_INST_EFFECTS2 63

#define ML_INST_ENV_ATT_LEN 64
#define ML_INST_ENV_DEC_LEN 66
#define ML_INST_ENV_SUS_LEN 68
#define ML_INST_ENV_REL_LEN 70
#define ML_INST_ENV_ATT_SPD 72
#define ML_INST_ENV_DEC_SPD 74
#define ML_INST_ENV_SUS_SPD 76
#define ML_INST_ENV_REL_SPD 78
#define ML_INST_ENV_ATT_VOL 80
#define ML_INST_ENV_DEC_VOL 82
#define ML_INST_ENV_SUS_VOL 84
#define ML_INST_ENV_REL_VOL 86

#define ML_INST_VIB_DIR 88
#define ML_INST_VIB_WAVE_NUM 89
#define ML_INST_VIB_SPEED 90
#define ML_INST_VIB_DELAY 92
#define ML_INST_VIB_ATK_SPD 94
#define ML_INST_VIB_ATTACK 96
#define ML_INST_VIB_DEPTH 98

#define ML_INST_TRE_DIR 100
#define ML_INST_TRE_WAVE_NUM 101
#define ML_INST_TRE_SPEED 102
#define ML_INST_TRE_DELAY 104
#define ML_INST_TRE_ATK_SPD 106
#define ML_INST_TRE_ATTACK 108
#define ML_INST_TRE_DEPTH 110

#define ML_INST_ARP_TABLE 112
#define ML_INST_ARP_SPEED 114
#define ML_INST_ARP_GROOVE 115

#define ML_INST_ENV_TRA_PHA_FIL_BITS 116
#define ML_INST_TRA_WAVE_NUMS 117
#define ML_INST_TRA_START 122
#define ML_INST_TRA_REPEAT 124
#define ML_INST_TRA_REP_END 126
#define ML_INST_TRA_SPEED 128
#define ML_INST_TRA_TURNS 130
#define ML_INST_TRA_DELAY 132

#define ML_INST_PHA_START 134
#define ML_INST_PHA_REPEAT 136
#define ML_INST_PHA_REP_END 138
#define ML_INST_PHA_SPEED 140
#define ML_INST_PHA_TURNS 142
#define ML_INST_PHA_DELAY 144
#define ML_INST_PHA_TYPE 146

#define ML_INST_MIX_RES_LOO_BITS 148
#define ML_INST_MIX_WAVE_NUM 149
#define ML_INST_MIX_START 150
#define ML_INST_MIX_REPEAT 152
#define ML_INST_MIX_REP_END 154
#define ML_INST_MIX_SPEED 156
#define ML_INST_MIX_TURNS 158
#define ML_INST_MIX_DELAY 160

#define ML_INST_RES_START 162
#define ML_INST_RES_REPEAT 164
#define ML_INST_RES_REP_END 166
#define ML_INST_RES_SPEED 168
#define ML_INST_RES_TURNS 170
#define ML_INST_RES_DELAY 172
#define ML_INST_MIX_RES_FIL_BOOST 174
#define ML_INST_RES_AMP 175

#define ML_INST_FIL_START 176
#define ML_INST_FIL_REPEAT 178
#define ML_INST_FIL_REP_END 180
#define ML_INST_FIL_SPEED 182
#define ML_INST_FIL_TURNS 184
#define ML_INST_FIL_DELAY 186
#define ML_INST_FIL_TYPE 189

#define ML_INST_LOO_START 190
#define ML_INST_LOO_REPEAT 192
#define ML_INST_LOO_REP_END 194
#define ML_INST_LOO_LENGTH 196
#define ML_INST_LOO_LP_STEP 198
#define ML_INST_LOO_WAIT 200
#define ML_INST_LOO_DELAY 202
#define ML_INST_LOO_TURNS 204

#define ML_INST_SIZEOF 206

// Instrument effect bit positions

#define ML_BIT_ADSR_HOLD_SUSTAIN 0
#define ML_BIT_TRANSFORM_INIT 1
#define ML_BIT_TRANSFORM_STEP 2
#define ML_BIT_PHASE_INIT 3
#define ML_BIT_PHASE_STEP 4
#define ML_BIT_PHASE_FILL 5
#define ML_BIT_MIX_INIT 0
#define ML_BIT_MIX_STEP 1
#define ML_BIT_MIX_BUFF 2
#define ML_BIT_MIX_COUNTER 3
#define ML_BIT_RESONANCE_INIT 4
#define ML_BIT_RESONANCE_STEP 5
#define ML_BIT_FILTER_INIT 6
#define ML_BIT_FILTER_STEP 7
#define ML_BIT_LOOP_INIT 6
#define ML_BIT_LOOP_STEP 7

typedef enum MlInstEffect {
    MlInstEffect_Adsr = 0,
    MlInstEffect_Vibrato,
    MlInstEffect_Tremolo,
    MlInstEffect_Arpeggio,
    MlInstEffect_Loop,
    MlInstEffect_LoopStop,
    MlInstEffect_HoldSustain,
    MlInstEffect_WsLoop,
    MlInstEffect_Transform,
    MlInstEffect_Phase,
    MlInstEffect_Mix,
    MlInstEffect_Resonance,
    MlInstEffect_Filter,
    MlInstEffect_Count,
} MlInstEffect;

typedef enum MlFxCmd {
    // Pitch
    MlFx_SlideUp = 0x01,
    MlFx_SlideDown = 0x02,
    MlFx_Portamento = 0x03,
    MlFx_InitInstrumentPortamento = 0x04,
    MlFx_PitchUp = 0x05,
    MlFx_PitchDown = 0x06,
    MlFx_VibratoSpeed = 0x07,
    MlFx_VibratoUp = 0x08,
    MlFx_VibratoDown = 0x09,
    MlFx_VibratoWave = 0x0A,
    MlFx_SetFinetune = 0x0B,

    // Instrument volume
    MlFx_Volume = 0x10,
    MlFx_VolumeSlideUp = 0x11,
    MlFx_VolumeSlideDown = 0x12,
    MlFx_VolumeSlideToVolSet = 0x13,
    MlFx_VolumeSlideToVol = 0x14,
    MlFx_VolumeAdd = 0x15,
    MlFx_VolumeSub = 0x16,
    MlFx_TremoloSpeed = 0x17,
    MlFx_TremoloUp = 0x18,
    MlFx_TremoloDown = 0x19,
    MlFx_TremoloWave = 0x1A,
    MlFx_SetSurround = 0x1E,
    MlFx_SpecialVolume = 0x1F,

    // Channel volume
    MlFx_ChannelVol = 0x20,
    MlFx_ChannelVolSlideUp = 0x21,
    MlFx_ChannelVolSlideDown = 0x22,
    MlFx_ChannelVolSlideToVolSet = 0x23,
    MlFx_ChannelVolSlideToVol = 0x24,
    MlFx_ChannelVolAdd = 0x25,
    MlFx_ChannelVolSub = 0x26,
    MlFx_AllChannelVol = 0x27,

    // Master volume
    MlFx_MasterVol = 0x30,
    MlFx_MasterVolSlideUp = 0x31,
    MlFx_MasterVolSlideDown = 0x32,
    MlFx_MasterVolSlideToVolSet = 0x33,
    MlFx_MasterVolSlideToVol = 0x34,
    MlFx_MasterVolAdd = 0x35,
    MlFx_MasterVolSub = 0x36,

    // Other
    MlFx_SpeedPart = 0x40,
    MlFx_GroovePart = 0x41,
    MlFx_SpeedAll = 0x42,
    MlFx_GrooveAll = 0x43,
    MlFx_ArpeggioList = 0x44,
    MlFx_ArpeggioListOneStep = 0x45,
    MlFx_HoldSustain = 0x46,
    MlFx_Filter = 0x47,
    MlFx_SampleOffset = 0x48,
    MlFx_RestartNoVolume = 0x49,
    MlFx_WaveSample = 0x4A,
    MlFx_InitInstrument = 0x4B,
    MlFx_NumPoly = 0x4F,

    MlFx_ReverbOn = 0x50,
    MlFx_ReverbAmp = 0x51,
    MlFx_ReverbSize = 0x52,

    MlFx_EchoOn = 0x58,
    MlFx_EchoAmp = 0x59,

    MlFx_Pan = 0x60,
    MlFx_PanAdd = 0x61,
    MlFx_PanSize = 0x62,

    MlFx_Chord = 0x70,

    MlFx_SetResoCounter = 0x80,
    MlFx_SetResoAmp = 0x81,
    MlFx_SetFiltCounter = 0x88,

    // Protracker pitch / volume
    MlFx_PtSlideUp = 0xE1,
    MlFx_PtSlideDown = 0xE2,
    MlFx_PtPortamento = 0xE3,
    MlFx_PtFineSlideUp = 0xE4,
    MlFx_PtFineSlideDown = 0xE5,
    MlFx_PtVolSlideUp = 0xE6,
    MlFx_PtVolSlideDown = 0xE7,
    MlFx_PtTremolo = 0xE8,
    MlFx_PtTremoloWave = 0xE9,
    MlFx_PtVibrato = 0xEA,
    MlFx_PtVibratoWave = 0xEB,
} MlFxCmd;

// Big-endian readers

static inline u8 ml_get_be_u8(const u8* p) {
    return p[0];
}

static inline u16 ml_get_be_u16(const u8* p) {
    return (u16)(((u16)p[0] << 8) | (u16)p[1]);
}

static inline u32 ml_get_be_u32(const u8* p) {
    return ((u32)p[0] << 24) | ((u32)p[1] << 16) | ((u32)p[2] << 8) | (u32)p[3];
}

// Fixed-point wrapping helpers for FilterPlay and ResonancePlay (float 1.0 == 16384)

#define ML_ASM_WORD_MAX 2.0f
#define ML_ASM_BYTE_MAX 1.0f

static inline f32 ml_wrap_asm_range(f32 value, f32 limit) {
    if (value >= -limit && value < limit) {
        return value;
    }

    const f32 span = limit * 2.0f;
    f32 wrapped = fmodf(value + limit, span);
    if (wrapped < 0.0f) {
        wrapped += span;
    }
    return wrapped - limit;
}

static inline f32 ml_wrap_asm_word(f32 value) {
    return ml_wrap_asm_range(value, ML_ASM_WORD_MAX);
}

static inline f32 ml_wrap_asm_byte(f32 value) {
    return ml_wrap_asm_range(value, ML_ASM_BYTE_MAX);
}

static inline bool ml_fits_asm_word(f32 value) {
    return value >= -ML_ASM_WORD_MAX && value < ML_ASM_WORD_MAX;
}

static inline f32 ml_save_asm_byte_state(f32 value) {
    i32 byte = (i32)floorf(value * 128.0f) & 0xff;
    if (byte >= 128) {
        byte -= 256;
    }
    return (f32)byte / 128.0f;
}

// Global tables (initialized once by ml_tables_init)

#define ML_PAL_PITCH_PAD 32
#define ML_PAL_PITCH_ENTRIES 1952

extern u8 ml_sizer_table_256[128 * 255];
extern u16 ml_sizer_offset_256[255];
extern u8 ml_sizer_table_128[64 * 127];
extern u16 ml_sizer_offset_128[127];
extern u8 ml_sizer_table_64[32 * 63];
extern u16 ml_sizer_offset_64[63];
extern u8 ml_sizer_table_32[16 * 31];
extern u16 ml_sizer_offset_32[31];
extern u8 ml_sizer_table_16[8 * 15];
extern u16 ml_sizer_offset_16[15];

extern const i8 ml_sine[128];
extern const i8 ml_down_ramp[128];
extern const i8 ml_saw_tooth[128];
extern const i8 ml_square[128];
extern const u16 ml_pal_pitch_table_padded[ML_PAL_PITCH_PAD + ML_PAL_PITCH_ENTRIES];
extern const u8 ml_pt_vibrato_table[32];
extern const u16 ml_resonance_list[256];
extern const u16 ml_res_amp_list[256];
extern const u16 ml_res_filter_list[256];
extern const u16 ml_filter_list[256];
extern f32 ml_zero_sample[2];
extern f32 ml_vec_sinus[65536];

static inline u16 ml_pal_pitch(i16 note) {
    return ml_pal_pitch_table_padded[note + ML_PAL_PITCH_PAD];
}

void ml_tables_init(void);

// Module data structs

typedef struct {
    u16 fx;
} MlChnlLine;

// Unpack a channel line word into its fields (matches the little-endian bitfield layout of chli:
// hi:5 in bits 0..4, iscom:1 in bit 5, command:2 in bits 6..7, data:8 in bits 8..15).
static inline u8 ml_chli_hi(u16 fx) {
    return (u8)(fx & 0x1f);
}

static inline u8 ml_chli_iscom(u16 fx) {
    return (u8)((fx >> 5) & 0x01);
}

static inline u8 ml_chli_command(u16 fx) {
    return (u8)((fx >> 6) & 0x03);
}

static inline u8 ml_chli_data(u16 fx) {
    return (u8)((fx >> 8) & 0xff);
}

typedef struct {
    MlChnlLine data[ML_MAX_ORDERS];
} MlChnl;

typedef struct {
    i8 title[32];
    u16 tempo;
    u8 speed;
    u8 groove;
    u16 volume;
    u8 play_mode;
    u8 channels;
    MlChnl* ch_ptrs[ML_MAX_CHANNELS];
} MlTune;

typedef struct {
    u8 note;
    u8 inst;
    u16 fx[ML_MAX_FX_CHANGES_PER_LINE];
} MlPartLine;

typedef struct {
    MlPartLine data[ML_PART_SIZE];
} MlPart;

typedef struct {
    u8 note;
    u8 smpl;
    u16 fx[2];
} MlArpgLine;

typedef struct {
    MlArpgLine data[128];
} MlArpg;

typedef struct {
    i8 title[32];
    u8 number;
    u8 type;
    u8 octave_slices;
    f32* f_pointer;
    u16 length;
    f32* f_rep_pointer;
    u16 rep_length;
    i16 fine_tune;
    i16 semi_tone;
    u32 data_len;
    f32* f_data;
} MlSmpl;

typedef struct {
    u16 att_len;
    u16 dec_len;
    u16 sus_len;
    u16 rel_len;
    i16 att_spd;
    i16 dec_spd;
    i16 sus_spd;
    i16 rel_spd;
    u16 att_vol;
    u16 dec_vol;
    u16 sus_vol;
    u16 rel_vol;
} MlEnv;

typedef struct {
    u8 dir;
    u8 wave_num;
    u16 speed;
    u16 delay;
    u16 atk_spd;
    u16 attack;
    u16 depth;
} MlLfo;

typedef MlLfo MlVib;
typedef MlLfo MlTre;

typedef struct {
    u16 table;
    u8 speed;
    u8 groove;
} MlArp;

typedef struct {
    u8 env_tra_pha_fil_bits;
    u8 wave_nums[5];
    u16 start;
    u16 repeat;
    u16 rep_end;
    u16 speed;
    u16 turns;
    u16 delay;
} MlTra;

typedef struct {
    u16 start;
    u16 repeat;
    u16 rep_end;
    u16 speed;
    u16 turns;
    u16 delay;
    u16 type;
} MlPha;

typedef struct {
    u8 res_loo_bits;
    u8 wave_num;
    u16 start;
    u16 repeat;
    u16 rep_end;
    u16 speed;
    u16 turns;
    u16 delay;
} MlMix;

typedef struct {
    u16 start;
    u16 repeat;
    u16 rep_end;
    u16 speed;
    u16 turns;
    u16 delay;
    u8 mix_res_fil_boost;
    u8 amp;
} MlRes;

typedef struct {
    u16 start;
    u16 repeat;
    u16 rep_end;
    u16 speed;
    u16 turns;
    u16 delay;
    u8 type;
} MlFil;

typedef struct {
    u16 start;
    u16 repeat;
    u16 rep_end;
    u16 length;
    u16 lp_step;
    u16 wait;
    u16 delay;
    u16 turns;
} MlLoo;

typedef struct {
    MlSmpl smpl;
    i8 title[32];
    u16 smpl_start;
    u16 smpl_rep_start;
    u16 volume;
    u8 transpose;
    u8 slide_speed;
    bool effects[32];

    MlEnv env;
    MlVib vib;
    MlTre tre;
    MlArp arp;
    MlTra tra;
    MlPha pha;
    MlMix mix;
    MlRes res;
    MlFil fil;
    MlLoo loo;
} MlInst;

typedef struct {
    u16 counter;
    i16 speed;
    u16 repeat;
    u16 repeat_end;
    i16 turns;
    u16 delay;
    u16 step;
    u16 save_counter;
} MlCounter;

// SFX / mixer voice

typedef struct {
    u32 song_speed;
    f32 old_pan_l;
    f32 old_pan_r;
    i32 type;
    f32 add_pos;
    bool is_new;
    i32 sample;

    f32* data;
    f32* mix_buf;
    bool owns_mix_buf;
    i32 mix_buf_samples;
    i32 mix_buf_channels;

    f32 volume;
    f32 old_volume;
    u16 volume_int;
    f32 pan;
    bool pan_up;
    f32 pan_size;
    u32 pos;
    f32 pitch;
    u16 period;
    i32 loop_start;
    u32 loop_len;
    bool looping;
    u32 size;

    bool mix;
    bool new_note;
    bool rev;
    bool old_rev;
    f32* echo;
    bool owns_echo;
    u32 echo_len;
    u32 old_echo_len;
    u32 echo_pos;

    f32 echo_amp;
    f32 rev_amp;
    u32 rev_size;
    bool inited;
    i32 octave;
    f32 surround;
    i32 surround_delay;
    f32 old_surround_l;
    f32 old_surround_r;
    f32* surround_buf;
    i32 surround_buf_samples;
    bool owns_surround_buf;
    f32 stereo_sep;
    i32 sample_rate;
    i32 echo_max_samples;
} MlSfx;

// Playback instrument slot

typedef struct {
    u8 part_note;
    u8 part_inst;
    u16 part_effects[5];
    u8 arp;
    u8 arp_pos;
    u8 arp_tab;
    u8 arp_wait;
    u8 arpg_note;
    u8 arp_vol_sld;
    u8 arp_pch_sld;
    u8 arp_pch_sld_type;
    i16 arp_note;
    MlInst* inst_ptr;
    MlSmpl* ws_ptr;
    u16 volume1;
    u16 volume2;
    u16 volume3;
    f32* ws_rep_ptr_org;
    f32* ws_pointer;
    u16 ws_length;
    f32* ws_rep_pointer;
    u16 ws_rep_length;

    i16 note;
    i16 old_note;
    u16 period1;
    u16 period2;

    u16 chord_period1;
    u16 chord_period2;
    u16 chord_period3;

    u16 vu_period;
    u16 vu_volume;
    f32* vu_ws_pointer;
    u32 vu_ws_length;
    f32* vu_ws_rep_pointer;
    u32 vu_ws_rep_length;

    i16 transpose;
    i16 semi_tone;
    i16 fine_tune;

    u8 smp_ofs;
    u8 smpl_ofs;
    u8 old_inst;
    u8 restart;

    u8 vol_add;
    u8 vol_sld;
    u8 mvol_sld;
    u16 vol_set;
    i16 vol_add_num;
    i16 mvol_add_num;
    u16 vol_sld_spd;
    u16 mvol_sld_spd;

    u16 vol_sld_vol;
    u16 mvol_sld_vol;
    i16 vol_sld_to_vol;
    i16 mvol_sld_to_vol;
    u8 vol_sld_type;
    u8 mvol_sld_type;
    u8 vol_sld_to_vol_off;
    u8 mvol_sld_to_vol_off;

    u8 vol;

    u8 inst_pch_sld;
    u8 mix_res_fil_boost;

    i8 transpose_num;
    u8 pch_sld;
    u8 pch_sld_type;
    u16 pch_sld_spd;
    i16 pch_sld_note;
    i16 pch_sld_to_note;
    i16 pch_add;
    u16 arp_vol_sld_spd;
    u16 arp_pch_sld_spd;
    i16 arp_pch_sld_to_note;
    i16 arp_pch_sld_note;

    u8 pt_pch_sld;
    u8 pt_pch_sld_type;
    u16 pt_pch_sld_spd;
    u16 pt_pch_sld_spd2;
    i16 pt_pch_sld_note;
    i16 pt_pch_sld_to_note;
    i16 pt_pch_add;

    bool effects[32];
    u8 effects_par1;
    u8 effects_par2;
    i16 adsr_volume;
    MlEnv adsr_data;
    u8 play;
    bool play_bit0_was_set;
    u8 wave_or_sample;
    u8 pha_init;
    u8 fil_init;
    u8 tra_init;

    u8 vib;
    u8 vib_dir;
    u8 vib_wave_num;
    u8 part_vib_wave_num;
    u16 vib_count;
    u16 vib_cmd_speed;
    u16 vib_cmd_depth;
    u16 vib_cmd_delay;
    u16 vib_atk_speed;
    u16 vib_atk_length;
    u16 vib_depth;
    i16 vib_note;

    u8 pt_tre_pos;
    u8 pt_tre_cmd;
    u8 pt_tre_wave;
    u8 pt_vib_pos;
    u8 pt_vib_cmd;
    u8 pt_vib_wave;
    i16 pt_vib_note;

    u8 tre;
    u8 tre_dir;
    u8 tre_wave_num;
    u8 part_tre_wave_num;
    u16 tre_count;
    u16 tre_cmd_speed;
    u16 tre_cmd_depth;
    u16 tre_cmd_delay;
    u16 tre_atk_speed;
    u16 tre_atk_length;
    u16 tre_depth;

    f32 fil_last_sample;
    f32 res_last_sample;
    u8 fil_last_init;
    u8 res_last_init;
    u8 res_amp;
    u8 res_init;
    u16 pha_type;
    u8 fil_type;
    MlCounter tra_data;
    i16 tra_spd;
    MlCounter pha_data;
    i16 pha_spd;
    MlCounter mix_data;
    i16 mix_spd;
    MlCounter res_data;
    i16 res_spd;
    MlCounter fil_data;
    i16 fil_spd;
    u32 mix_wave_num;
    u32 mix_init;
    u32 tra_ws_ptrs[6];
    u32 loo_init;
    i32 loo_repeat;
    i32 loo_rep_end;
    u32 loo_length;
    i32 loo_step;
    u16 loo_wait;
    u16 loo_wait_counter;
    u16 loo_delay;
    i16 loo_turns;
    u16 loo_counter;
    u16 loo_counter_save;
    u16 loo_ws_counter_max;
    i16 loo_spd;
    f32* loo_ws_pointer;

    f32 tra_wave_buffer[4096];
    f32 pha_wave_buffer[4096];
    f32 mix_wave_buffer[4096];
    f32 res_wave_buffer[4096];
    f32 fil_wave_buffer[4096];
    bool effect_modified_waveform;
    f32 reso_sinus;
    MlSfx* sfx_ptr;
    f32 special_volume;
    f32 pan_add;
    bool auto_pan;

    u8 arp_spd_cnt;
    u8 arpg_grv;
    u8 ws_number;
    u8 ws_number_old;

    MlSfx sfx;
} MlPlayInst;

typedef struct {
    MlChnl* chnl;
    i32 inst_num;
    i32 inst_num_of;
    u8 voice_off;
    u8 channel_off;
    u8 spd;
    u8 grv;
    u8 spd_part;
    u8 grv_part;
    u8 tune_spd;
    u8 tune_grv;
    u8 spd_cnt;
    u8 part_grv;

    u8 tune_pos;
    u8 tune_pos_work;
    u8 part_pos;
    u8 part_pos_work;

    u8 cvol_sld;
    u16 c_volume;
    i16 cvol_add_num;
    u16 cvol_sld_spd;
    u16 cvol_sld_vol;
    i16 cvol_sld_to_vol;
    u8 cvol_sld_type;
    u8 cvol_sld_to_vol_off;

    u8 tune_jump_count;
    u8 part_jmp_cnt;
    u8 play_error;
    u8 tune_wait;
    u16 part_num;
    i8 transpose_num;
    u8 part_note;
    u8 part_inst;
    u16 part_effects[5];

    MlPlayInst instrument[ML_INST_SLOTS];
} MlChannel;

typedef struct {
    u32 pos;
    u16 frac_acc;
    bool ended;
    f32* mix_ws_ptr;
    u32 mix_ws_len;
} MlSoftMixChan;

typedef struct {
    u64 hash;
    bool used;
} MlSeenState;

struct MlPlayer {
    u16 song_num;
    u16 chan_num;

    u16 tune_num;
    u16 arpg_num;
    u16 part_num;
    u16 inst_num;
    u16 smpl_num;
    u32 channel_num;

    MlTune* tune_ptr;

    u8 play_mode;
    u8 channels_on;

    u8 tune_pos;
    u8 play_bits;
    u8 play_tune;

    u8 tune_spd;
    u8 tune_grv;
    u16 tune_tmp;

    u16 master_vol;
    u16 int_mode;
    i32 channel_check;
    i32 channel_pos_check;
    bool play;
    bool led_filter;

    i32 note;
    i32 inst;

    MlTune* tune_list[ML_MAX_TUNES];
    MlPart* part_list[ML_MAX_PARTS];
    MlArpg* arpg_list[256];
    MlInst* inst_list[ML_MAX_INSTRUMENTS];
    MlSmpl* smpl_list[256];

    MlChannel* channel_buf[ML_MAX_CHANNELS];

    f64 samples_per_tick;
    f64 tick_accum;
    u32 current_tick_size;
    u32 read_pos;
    u32 write_pos;

    MlSfx* p_channel[ML_MAX_CHANNELS * 4 * 4];
    MlSfx* p_mix_chord[ML_MAX_CHANNELS];
    MlSfx* p_mix_chan;

    MlSoftMixChan soft_mix_chan[ML_MAX_CHANNELS];
    f32 soft_mix_buf[4][2][ML_SOFT_MIX_MAX];
    f32 voice_soft_buf[ML_MAX_CHANNELS][2][ML_SOFT_MIX_MAX];
    i32 double_buf;

    bool loop_detected;
    bool loop_reported;
    MlSeenState* seen_states;
    u32 seen_cap;
    u32 seen_count;

    char info_title[65];
    char info_author[65];
    char info_date[17];
    char info_duration[17];
    char info_text[5][65];

    i32 output_rate;
    bool hq_mode;

    i32 rb_size;
    i32 max_output_tick;
    f32* ring_buf; // interleaved stereo floats (rb_size * 2)
    f32* temp_buf; // interleaved stereo floats (max_output_tick * 2)
    f32* voice_ring[ML_MAX_CHANNELS]; // mono float ring buffer per channel (rb_size)
    f32* voice_temp[ML_MAX_CHANNELS]; // mono float tick buffer per channel (max_output_tick)
};

// Sfx (musicline_sfx.c)
void ml_sfx_reset_state(MlSfx* sfx);
void ml_sfx_init(MlSfx* sfx, i32 size, bool echo, bool stereo);
void ml_sfx_release_buffers(MlSfx* sfx);
void ml_sfx_reset(MlSfx* sfx);
void ml_sfx_clear(MlSfx* sfx);
void ml_sfx_copy_values(MlSfx* dst, const MlSfx* src);
u32 ml_sfx_wrap_pos(const MlSfx* sfx);
bool ml_sfx_mix(MlSfx* sfx, MlSfx* dst);
bool ml_sfx_store_mix(MlSfx* sfx, MlSfx* dst, i32 size);
bool ml_sfx_normal_mix(MlSfx* sfx, MlSfx* dst, i32 size);
void ml_sfx_surround(MlSfx* sfx, i32 len);
void ml_sfx_set_sample_rate(MlSfx* sfx, i32 rate);
void ml_sfx_set_tick_capacity(MlSfx* sfx, i32 max_tick_frames);
void ml_sfx_set_reverb_len(MlSfx* sfx, u32 len);
void ml_sfx_set_echo_len(MlSfx* sfx, u32 len);

// Channel (musicline_channel.c)
void ml_channel_clear(MlChannel* chan);
void ml_channel_advance_inst_slot(MlChannel* chan);
void ml_channel_play_effects(MlChannel* chan, MlPlayer* player);
void ml_channel_play_voice(MlChannel* chan, MlPlayer* player);
void ml_channel_play_pattern(MlChannel* chan, MlPlayer* player, i32 pattern);
void ml_channel_slide_channel_vol(MlChannel* chan);

static inline MlPlayInst* ml_channel_playing_inst(MlChannel* chan) {
    return &chan->instrument[chan->inst_num];
}

// Arpeggio (musicline_arpeggio.c)
void ml_arp_rts(MlPlayInst* pi, MlPlayer* player, u8 cmd, u8 arg);
void ml_arp_sld_up(MlPlayInst* pi, MlPlayer* player, u8 cmd, u8 arg);
void ml_arp_sld_dwn(MlPlayInst* pi, MlPlayer* player, u8 cmd, u8 arg);
void ml_arp_set_vol(MlPlayInst* pi, MlPlayer* player, u8 cmd, u8 arg);
void ml_arp_sld_vol(MlPlayInst* pi, MlPlayer* player, u8 cmd, u8 arg);
void ml_arp_restart(MlPlayInst* pi, MlPlayer* player, u8 cmd, u8 arg);
void ml_inst_play_arpg(MlPlayInst* pi, MlPlayer* player);

// FX (musicline_fx.c)
void ml_inst_play_fx(MlPlayInst* pi, MlPlayer* player, u8 cmd, u8 arg);

// Instrument (musicline_inst.c)
u32 ml_smpl_delta_depacker(const u8* source, i8 command, f32* dest, u32 size, u32 srclen);
void ml_inst_init(MlPlayInst* pi);
void ml_inst_check(MlPlayInst* pi, MlPlayer* player);
void ml_inst_init_part_fx(MlPlayInst* pi);
void ml_inst_play_part_fx(MlPlayInst* pi, MlPlayer* player);
void ml_inst_play_special_fx(MlPlayInst* pi, MlPlayer* player);
void ml_inst_fix_wave_length(MlPlayInst* pi, const MlSmpl* wave, u16 length, u8 type);
void ml_inst_play(MlPlayInst* pi, MlPlayer* player);
void ml_inst_start(MlPlayInst* pi, MlPlayer* player, MlInst* inst);
void ml_inst_move_loop(MlPlayInst* pi, MlPlayer* player);
void ml_inst_loop_counter(MlPlayInst* pi, MlPlayer* player);
void ml_inst_pan(MlPlayInst* pi, MlPlayer* player);
void ml_inst_slide_note(MlPlayInst* pi, MlPlayer* player);
u16 ml_inst_get_period(MlPlayInst* pi, MlPlayer* player, i16 note);
void ml_inst_slide_arp_note(MlPlayInst* pi, MlPlayer* player);
void ml_inst_slide_vol(MlPlayInst* pi, MlPlayer* player);
void ml_inst_slide_master_vol(MlPlayInst* pi, MlPlayer* player);
void ml_inst_slide_arp_vol(MlPlayInst* pi, MlPlayer* player);
void ml_inst_arpeggio_play(MlPlayInst* pi, MlPlayer* player);
void ml_inst_adsr_play(MlPlayInst* pi, MlPlayer* player);
void ml_inst_tremolo_play(MlPlayInst* pi, MlPlayer* player);
void ml_inst_vibrato_play(MlPlayInst* pi, MlPlayer* player);
void ml_inst_one_way_counter(MlPlayInst* pi, MlPlayer* player, MlCounter* count);
void ml_inst_counter(MlPlayInst* pi, MlPlayer* player, MlCounter* count);
void ml_inst_remove_pitch_effects(MlPlayInst* pi);

// Effects (musicline_effects.c)
void ml_inst_phase_play(MlPlayInst* pi, MlPlayer* player);
void ml_inst_mix_play(MlPlayInst* pi, MlPlayer* player);
void ml_inst_transform_play(MlPlayInst* pi, MlPlayer* player);
void ml_inst_filter_play(MlPlayInst* pi, MlPlayer* player);
void ml_inst_resonance_play(MlPlayInst* pi, MlPlayer* player);

// Render (musicline_render.c)
void ml_inst_sync_mix_chord(MlPlayInst* pi, MlPlayer* player);
void ml_inst_play_effects(MlPlayInst* pi, MlPlayer* player);
void ml_inst_play_dma_and_mix(MlPlayInst* pi, MlPlayer* player);
void ml_inst_loop_vu_pointers(MlPlayInst* pi);
void ml_inst_play_dma(MlPlayInst* pi, MlPlayer* player);
void ml_inst_per_calc(MlPlayInst* pi);

// Loader (musicline_loader.c)
bool ml_load_mod(MlPlayer* player, const u8* mod, u32 len);
void ml_free_mod(MlPlayer* player);

// Loop detection (musicline_loop.c)
void ml_loop_seen_clear(MlPlayer* player);
void ml_loop_check_state(MlPlayer* player);

// Software mixer (musicline_softmix.c)
void ml_soft_mix_resample(MlPlayer* player, i32 ch, bool add);
void ml_soft_mix_finalize(MlPlayer* player, i32 size);

// Queries (musicline_query.c)
i32 ml_module_subsong_index(const MlPlayer* player, u32 subsong);

// Module (musicline_module.c)
void ml_module_end_tune(MlPlayer* player);
bool ml_module_is_song_end(const MlPlayer* player);
void ml_module_update_channel(MlPlayer* player);
void ml_module_set_song_speed(MlPlayer* player, i32 bpm);
bool ml_module_set_output_rate(MlPlayer* player, i32 rate);
