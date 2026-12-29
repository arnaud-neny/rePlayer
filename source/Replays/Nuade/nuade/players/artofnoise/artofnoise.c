// SPDX-License-Identifier: MIT
// Art of Noise (AON4 / AON8) replayer, validated against Bastian Spiegel's original 68k assembly
// (ArtofNoise.s / ArtofNoise8.s).

#include <nuade/players/artofnoise.h>

#include "nuade_base.h"
#include "nuade_paula.h"
#include "nuade_paula_channel.h"
#include "nuade_utils.h"
#include <stdlib.h>
#include <string.h>

#define AON_MAX_INSTRUMENTS 128
#define AON_MAX_PATTERNS 256
#define AON_MAX_WAVEFORMS 256
#define AON8_MIX_PERIOD 250u
#define AON8_MIX_HZ (NUADE_PAULA_CLOCK_PAL / (f64)AON8_MIX_PERIOD)
#define AON8_MIX_BUF_MAX 2048u

// Internal sentinel constants matching ArtofNoise.s / ArtofNoise8.s.
#define AON_VIB_OFF 0x21u
#define AON_LOOP_DONE 0xf0u
#define AON_FX_DONE 0xefu

// Period table: 16 fine-tune rows x 60 notes (5 octaves x 12 notes, starting at C--1 = 3424).
// Matches ArtofNoise.s (L_13D0) and ArtofNoise8.s (AON_PERIODS) bit-for-bit.

static const u16 s_period_table[16][60] = {
    // Tuning 0, normal
    {
        3424, 3232, 3048, 2880, 2712, 2560, 2416, 2280, 2152, 2032, 1920, 1812, 1712, 1616, 1524,
        1440, 1356, 1280, 1208, 1140, 1076, 1016, 960,  906,  856,  808,  762,  720,  678,  640,
        604,  570,  538,  508,  480,  453,  428,  404,  381,  360,  339,  320,  302,  285,  269,
        254,  240,  226,  214,  202,  190,  180,  170,  160,  151,  143,  135,  127,  120,  113,
    },
    // Tuning 1
    {
        3400, 3208, 3028, 2860, 2696, 2548, 2404, 2268, 2140, 2020, 1908, 1800, 1700, 1604, 1514,
        1430, 1348, 1274, 1202, 1134, 1070, 1010, 954,  900,  850,  802,  757,  715,  674,  637,
        601,  567,  535,  505,  477,  450,  425,  401,  379,  357,  337,  318,  300,  284,  268,
        253,  239,  225,  213,  201,  189,  179,  169,  159,  150,  142,  134,  126,  119,  113,
    },
    // Tuning 2
    {
        3376, 3184, 3008, 2836, 2680, 2528, 2388, 2252, 2128, 2008, 1896, 1788, 1688, 1592, 1504,
        1418, 1340, 1264, 1194, 1126, 1064, 1004, 948,  894,  844,  796,  752,  709,  670,  632,
        597,  563,  532,  502,  474,  447,  422,  398,  376,  355,  335,  316,  298,  282,  266,
        251,  237,  224,  211,  199,  188,  177,  167,  158,  149,  141,  133,  125,  118,  112,
    },
    // Tuning 3
    {
        3352, 3164, 2984, 2816, 2660, 2512, 2368, 2236, 2112, 1992, 1880, 1776, 1676, 1582, 1492,
        1408, 1330, 1256, 1184, 1118, 1056, 996,  940,  888,  838,  791,  746,  704,  665,  628,
        592,  559,  528,  498,  470,  444,  419,  395,  373,  352,  332,  314,  296,  280,  264,
        249,  235,  222,  209,  198,  187,  176,  166,  157,  148,  140,  132,  125,  118,  111,
    },
    // Tuning 4
    {
        3328, 3140, 2964, 2796, 2640, 2492, 2352, 2220, 2096, 1980, 1868, 1764, 1664, 1570, 1482,
        1398, 1320, 1246, 1176, 1110, 1048, 990,  934,  882,  832,  785,  741,  699,  660,  623,
        588,  555,  524,  495,  467,  441,  416,  392,  370,  350,  330,  312,  294,  278,  262,
        247,  233,  220,  208,  196,  185,  175,  165,  156,  147,  139,  131,  124,  117,  110,
    },
    // Tuning 5
    {
        3304, 3116, 2944, 2776, 2620, 2476, 2336, 2204, 2080, 1964, 1852, 1748, 1652, 1558, 1472,
        1388, 1310, 1238, 1168, 1102, 1040, 982,  926,  874,  826,  779,  736,  694,  655,  619,
        584,  551,  520,  491,  463,  437,  413,  390,  368,  347,  328,  309,  292,  276,  260,
        245,  232,  219,  206,  195,  184,  174,  164,  155,  146,  138,  130,  123,  116,  109,
    },
    // Tuning 6
    {
        3280, 3096, 2920, 2756, 2604, 2456, 2320, 2188, 2064, 1948, 1840, 1736, 1640, 1548, 1460,
        1378, 1302, 1228, 1160, 1094, 1032, 974,  920,  868,  820,  774,  730,  689,  651,  614,
        580,  547,  516,  487,  460,  434,  410,  387,  365,  345,  325,  307,  290,  274,  258,
        244,  230,  217,  205,  193,  183,  172,  163,  154,  145,  137,  129,  122,  115,  109,
    },
    // Tuning 7
    {
        3256, 3072, 2900, 2736, 2584, 2440, 2300, 2172, 2052, 1936, 1828, 1724, 1628, 1536, 1450,
        1368, 1292, 1220, 1150, 1086, 1026, 968,  914,  862,  814,  768,  725,  684,  646,  610,
        575,  543,  513,  484,  457,  431,  407,  384,  363,  342,  323,  305,  288,  272,  256,
        242,  228,  216,  204,  192,  181,  171,  161,  152,  144,  136,  128,  121,  114,  108,
    },
    // Tuning -8 (index 8)
    {
        3628, 3424, 3232, 3048, 2880, 2712, 2560, 2416, 2280, 2152, 2032, 1920, 1814, 1712, 1616,
        1524, 1440, 1356, 1280, 1208, 1140, 1076, 1016, 960,  907,  856,  808,  762,  720,  678,
        640,  604,  570,  538,  508,  480,  453,  428,  404,  381,  360,  339,  320,  302,  285,
        269,  254,  240,  226,  214,  202,  190,  180,  170,  160,  151,  143,  135,  127,  120,
    },
    // Tuning -7 (index 9)
    {
        3600, 3400, 3208, 3028, 2860, 2700, 2544, 2404, 2268, 2140, 2020, 1908, 1800, 1700, 1604,
        1514, 1430, 1350, 1272, 1202, 1134, 1070, 1010, 954,  900,  850,  802,  757,  715,  675,
        636,  601,  567,  535,  505,  477,  450,  425,  401,  379,  357,  337,  318,  300,  284,
        268,  253,  238,  225,  212,  200,  189,  179,  169,  159,  150,  142,  134,  126,  119,
    },
    // Tuning -6 (index 10)
    {
        3576, 3376, 3184, 3008, 2836, 2680, 2528, 2388, 2252, 2128, 2008, 1896, 1788, 1688, 1592,
        1504, 1418, 1340, 1264, 1194, 1126, 1064, 1004, 948,  894,  844,  796,  752,  709,  670,
        632,  597,  563,  532,  502,  474,  447,  422,  398,  376,  355,  335,  316,  298,  282,
        266,  251,  237,  223,  211,  199,  188,  177,  167,  158,  149,  141,  133,  125,  118,
    },
    // Tuning -5 (index 11)
    {
        3548, 3352, 3164, 2984, 2816, 2660, 2512, 2368, 2236, 2112, 1992, 1880, 1774, 1676, 1582,
        1492, 1408, 1330, 1256, 1184, 1118, 1056, 996,  940,  887,  838,  791,  746,  704,  665,
        628,  592,  559,  528,  498,  470,  444,  419,  395,  373,  352,  332,  314,  296,  280,
        264,  249,  235,  222,  209,  198,  187,  176,  166,  157,  148,  140,  132,  125,  118,
    },
    // Tuning -4 (index 12)
    {
        3524, 3328, 3140, 2964, 2796, 2640, 2492, 2352, 2220, 2096, 1976, 1868, 1762, 1664, 1570,
        1482, 1398, 1320, 1246, 1176, 1110, 1048, 988,  934,  881,  832,  785,  741,  699,  660,
        623,  588,  555,  524,  494,  467,  441,  416,  392,  370,  350,  330,  312,  294,  278,
        262,  247,  233,  220,  208,  196,  185,  175,  165,  156,  147,  139,  131,  123,  117,
    },
    // Tuning -3 (index 13)
    {
        3500, 3304, 3116, 2944, 2776, 2620, 2476, 2336, 2204, 2080, 1964, 1852, 1750, 1652, 1558,
        1472, 1388, 1310, 1238, 1168, 1102, 1040, 982,  926,  875,  826,  779,  736,  694,  655,
        619,  584,  551,  520,  491,  463,  437,  413,  390,  368,  347,  328,  309,  292,  276,
        260,  245,  232,  219,  206,  195,  184,  174,  164,  155,  146,  138,  130,  123,  116,
    },
    // Tuning -2 (index 14)
    {
        3472, 3280, 3096, 2920, 2756, 2604, 2456, 2320, 2188, 2064, 1948, 1840, 1736, 1640, 1548,
        1460, 1378, 1302, 1228, 1160, 1094, 1032, 974,  920,  868,  820,  774,  730,  689,  651,
        614,  580,  547,  516,  487,  460,  434,  410,  387,  365,  345,  325,  307,  290,  274,
        258,  244,  230,  217,  205,  193,  183,  172,  163,  154,  145,  137,  129,  122,  115,
    },
    // Tuning -1 (index 15)
    {
        3448, 3256, 3072, 2900, 2736, 2584, 2440, 2300, 2172, 2052, 1936, 1828, 1724, 1628, 1536,
        1450, 1368, 1292, 1220, 1150, 1086, 1026, 968,  914,  862,  814,  768,  725,  684,  646,
        610,  575,  543,  513,  484,  457,  431,  407,  384,  363,  342,  323,  305,  288,  272,
        256,  242,  228,  216,  203,  192,  181,  171,  161,  152,  144,  136,  128,  121,  114,
    },
};

static const u8 s_vibrato_sine[32] = {
    0,   24,  49,  74,  97,  120, 141, 161, 180, 197, 212, 224, 235, 244, 250, 253,
    255, 253, 250, 244, 235, 224, 212, 197, 180, 161, 141, 120, 97,  74,  49,  24,
};

static const u8 s_vibrato_ramp_down[32] = {
    255, 248, 240, 232, 224, 216, 208, 200, 192, 184, 176, 168, 160, 152, 144, 136,
    128, 120, 112, 104, 96,  88,  80,  72,  64,  56,  48,  40,  32,  24,  16,  8,
};

static const u8 s_vibrato_square[32] = {
    255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255,
    255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255,
};

static const i8 s_nibble_tab[16] = {
    0, 1, 2, 3, 4, 5, 6, 7, -8, -7, -6, -5, -4, -3, -2, -1,
};

// Amiga LRRL for 4ch, LLRRRRLL for 8ch (ArtofNoise8.s mix_play0..3: 0+1 -> L, 2+3 -> R, 4+5 -> R, 6+7 -> L).
static const f32 s_pan4[4] = { -1.0f, 1.0f, 1.0f, -1.0f };
static const f32 s_pan8[8] = { -1.0f, -1.0f, 1.0f, 1.0f, 1.0f, 1.0f, -1.0f, -1.0f };

typedef enum AonInstrumentType {
    AonInstrumentType_Sample = 0,
    AonInstrumentType_Synth = 1,
} AonInstrumentType;

typedef enum AonEnvelopeState {
    AonEnvelopeState_Done = 0,
    AonEnvelopeState_Add = 1,
    AonEnvelopeState_Sub = 2,
} AonEnvelopeState;

enum {
    AON_FX_ARPEGGIO = 0,
    AON_FX_SLIDE_UP = 1,
    AON_FX_SLIDE_DOWN = 2,
    AON_FX_TONE_PORTAMENTO = 3,
    AON_FX_VIBRATO = 4,
    AON_FX_TONE_PORT_VOL = 5,
    AON_FX_VIB_VOL = 6,
    AON_FX_SAMPLE_OFFSET = 9,
    AON_FX_VOLUME_SLIDE = 10,       // A
    AON_FX_POSITION_JUMP = 11,      // B
    AON_FX_SET_VOLUME = 12,         // C
    AON_FX_PATTERN_BREAK = 13,      // D
    AON_FX_EXTRA = 14,              // E
    AON_FX_SET_SPEED = 15,          // F
    AON_FX_NEW_VOLUME = 16,         // G
    AON_FX_SYNTH_CONTROL = 17,      // H
    AON_FX_WAVE_SPEED = 18,         // I
    AON_FX_SET_ARP_SPEED = 19,      // J
    AON_FX_VOL_VIBRATO = 20,        // K
    AON_FX_FINE_SLIDE_PORT_UP = 21, // L
    AON_FX_FINE_SLIDE_PORT_DN = 22, // M
    AON_FX_AVOID_NOISE = 23,        // N
    AON_FX_OVERSIZE = 24,           // O
    AON_FX_FINE_VOL_VIB = 25,       // P
    AON_FX_SYNTH_DRUMS = 26,        // Q
    AON_FX_VOL_TONE_PORT = 27,      // R
    AON_FX_FINE_VOL_TONE_PORT = 28, // S
    AON_FX_SET_TRACK_VOL = 29,      // T
    AON_FX_WAVE_TABLE_MODE = 30,    // U
    AON_FX_EXTERNAL_EVENT = 33,     // X
};

enum {
    AON_EFX_SET_FILTER = 0x00,
    AON_EFX_FINE_SLIDE_UP = 0x10,
    AON_EFX_FINE_SLIDE_DOWN = 0x20,
    AON_EFX_SET_VIB_WAVE = 0x40,
    AON_EFX_SET_LOOP = 0x50,
    AON_EFX_PATTERN_LOOP = 0x60,
    AON_EFX_RETRIG_NOTE = 0x90,
    AON_EFX_FINE_VOL_UP = 0xa0,
    AON_EFX_FINE_VOL_DOWN = 0xb0,
    AON_EFX_NOTE_CUT = 0xc0,
    AON_EFX_NOTE_DELAY = 0xd0,
    AON_EFX_PATTERN_DELAY = 0xe0,
};

typedef struct AonInstrument {
    AonInstrumentType type;
    char name[33];
    u8 volume;
    u8 fine_tune;
    u8 waveform;

    u8 envelope_start;
    u8 envelope_add;
    u8 envelope_end;
    u8 envelope_sub;

    // Sample-specific (in words)
    u32 start_offset;
    u32 length;
    u32 loop_start;
    u32 loop_length;

    // Synth-specific
    u8 synth_length; // waveform length in words per wave-table entry
    u8 vib_param;
    u8 vib_delay;
    u8 vib_wave; // 0=sine, 1=triangle/ramp, 2=rectangle, 3=disable
    u8 wave_speed;
    u8 wave_length;
    u8 wave_loop_start;
    u8 wave_loop_length;
    u8 wave_loop_control; // 0=normal, 1=backwards, 2=ping-pong
} AonInstrument;

typedef struct AonPattern {
    AonCell cells[AON_ROWS_PER_PATTERN][AON_MAX_CHANNELS];
} AonPattern;

typedef struct AonVoice {
    u8 ch_flag; // 0=no change, 1=new repeat, 2=new wave, 3=new sample wave
    u8 last_note;

    const i8* waveform;
    u32 waveform_offset;
    u16 wave_len; // in words
    u16 old_wave_len;
    const i8* repeat_start;
    u32 repeat_offset;
    u16 repeat_length; // in words

    const AonInstrument* instrument;
    i16 instrument_number; // -1 if none, else 0-based
    u8 volume;             // 0..64

    u8 step_fx_cnt;
    u8 ch_mode; // 0=sample, 1=synth

    u16 period;
    i16 per_slide;

    // Arpeggio
    u16 arpeggio_off;
    u8 arpeggio_fine_tune;
    i16 arpeggio_tab[8]; // up to 7 notes + end mark (-1)
    u8 arpeggio_spd;
    u8 arpeggio_cnt;

    // Synth wave table
    const i8* synth_wave_act;
    u32 synth_wave_act_offset;
    u32 synth_wave_end_offset;
    const i8* synth_wave_rep;
    u32 synth_wave_rep_offset;
    u32 synth_wave_rep_end_offset;
    i32 synth_wave_add_bytes;
    u8 synth_wave_cnt;
    u8 synth_wave_spd;
    u8 synth_wave_rep_ctrl; // 0=normal, 1=backwards, 2=ping-pong
    u8 synth_wave_cont;
    u8 synth_wave_stop;
    u8 synth_add;
    u8 synth_sub;
    u8 synth_end;
    AonEnvelopeState synth_env;
    u8 synth_vol; // 0..127

    // Vibrato
    u8 vib_on; // 0x21 = off, 1 = on
    bool vib_done;
    u8 vib_cont;
    u8 vibrato_spd;
    u8 vibrato_ampl;
    u8 vibrato_pos;
    i16 vibrato_trig_delay;

    // Current effect
    u8 fx_com;
    u8 fx_dat;
    bool slide_flag;
    u32 old_sample_offset;
    u8 gliss_spd;
    u8 track_volume; // 0..64
} AonVoice;

// Authentic 8-channel 14.19 kHz 7-bit software mixer voice state (ArtofNoise8.s mix_channels).
typedef struct AonSoftMixVoice {
    const i8* wave_ptr;
    u32 wave_len; // bytes
    const i8* rep_ptr;
    u32 rep_len; // bytes
    u32 pos;
    u16 frac;
    u16 period;
    u8 volume;
    bool active;
    u8 buf_idx;
    i8 buf[2][AON8_MIX_BUF_MAX];
} AonSoftMixVoice;

typedef struct AonGlobalState {
    u8 tempo; // 32..255 BPM
    u8 speed; // ticks per row (0 = halted by F00)
    u8 frame_cnt;
    bool pattern_break;
    bool has_pos_jump; // Bxx set on current row (prevents Dxx from clobbering new_position)
    u8 pat_cnt;        // next row to read (0..63)
    u8 display_row;    // last played row (0..63)
    i8 pat_delay_cnt;
    bool loop_flag;
    u8 loop_point;
    u8 loop_cnt;
    u8 position;
    u8 new_position;
    u8 current_pattern;
    bool noise_avoid;
    bool oversize;
} AonGlobalState;

struct AonPlayer {
    char title[256];
    char author[256];
    char remarks[512];

    u8 num_channels; // 4 (AON4) or 8 (AON8)
    u8 num_positions;
    u8 restart_position;
    u8* position_list;
    u32 position_list_size;

    AonPattern* patterns;
    u16 num_patterns;

    AonInstrument* instruments;
    u8 num_instruments;

    u8 arpeggios[AON_MAX_ARPEGGIOS][AON_ARPEGGIO_LENGTH];

    // Contiguous padded waveform pool (total_wave_bytes + NUADE_PAULA_MAX_SAMPLE_BYTES zero tail).
    i8* wave_pool;
    const i8* silence; // points to zero tail inside wave_pool
    const i8** waveforms;
    u32* waveform_lengths;
    u16 num_waveforms;

    AonGlobalState global;
    AonVoice voices[AON_MAX_CHANNELS];
    NuadePaulaChannel paula[AON_MAX_CHANNELS];
    AonSoftMixVoice softmix[AON_MAX_CHANNELS];
    u32 mix_cia_rem;

    bool hq_mode;
    bool mode_dirty;
    bool looped_flag;
    bool ended_flag;
};

// Probe & loader

static void copy_chunk_string(char* dst, size_t dst_size, const u8* src, u32 src_size) {
    const u32 len = src_size < dst_size - 1 ? src_size : (u32)(dst_size - 1);
    memcpy(dst, src, len);
    dst[len] = '\0';
}

bool aon_probe(const uint8_t* data, size_t size) {
    if (data == nullptr || size < 54) {
        return false;
    }
    return memcmp(data, "AON4", 4) == 0 || memcmp(data, "AON8", 4) == 0;
}

static bool aon_load(AonPlayer* player, const u8* data, size_t size) {
    if (!aon_probe(data, size)) {
        return false;
    }

    player->num_channels = (data[3] == '8') ? 8 : 4;

    // 4-byte magic + 42-byte header string = 46 bytes before IFF chunks.
    size_t pos = 46;

    bool has_info = false;
    bool has_arpg = false;
    bool has_plst = false;
    bool has_patt = false;
    bool has_inst = false;
    bool has_wlen = false;
    bool has_wave = false;

    const u8* inam_chunk = nullptr;
    u32 inam_size = 0;
    u32 total_wave_bytes = 0;

    while (pos + 8 <= size) {
        const u8* hdr = data + pos;
        const u32 chunk_size = nuade_read_be32(hdr + 4);
        pos += 8;

        if (chunk_size > size - pos) {
            break;
        }

        const u8* chunk = data + pos;

        if (memcmp(hdr, "NAME", 4) == 0) {
            copy_chunk_string(player->title, sizeof(player->title), chunk, chunk_size);
        } else if (memcmp(hdr, "AUTH", 4) == 0) {
            copy_chunk_string(player->author, sizeof(player->author), chunk, chunk_size);
        } else if (memcmp(hdr, "RMRK", 4) == 0) {
            copy_chunk_string(player->remarks, sizeof(player->remarks), chunk, chunk_size);
        } else if (memcmp(hdr, "INFO", 4) == 0) {
            if (chunk_size >= 3) {
                player->num_positions = chunk[1];
                player->restart_position = chunk[2];
                has_info = true;
            }
        } else if (memcmp(hdr, "ARPG", 4) == 0) {
            for (u32 i = 0; i < AON_MAX_ARPEGGIOS && (i * 4u + 4u) <= chunk_size; i++) {
                memcpy(player->arpeggios[i], chunk + i * 4u, 4);
            }
            has_arpg = true;
        } else if (memcmp(hdr, "PLST", 4) == 0) {
            free(player->position_list);
            player->position_list = nullptr;
            player->position_list_size = 0;
            if (chunk_size > 0) {
                player->position_list = (u8*)malloc(chunk_size);
                if (player->position_list == nullptr) {
                    return false;
                }
                memcpy(player->position_list, chunk, chunk_size);
                player->position_list_size = chunk_size;
                has_plst = true;
            }
        } else if (memcmp(hdr, "PATT", 4) == 0) {
            const u32 bytes_per_pat = 4u * (u32)player->num_channels * AON_ROWS_PER_PATTERN;
            free(player->patterns);
            player->patterns = nullptr;
            const u32 count = chunk_size / bytes_per_pat;
            if (count == 0 || count > AON_MAX_PATTERNS) {
                return false;
            }
            player->num_patterns = (u16)count;
            player->patterns = (AonPattern*)calloc(count, sizeof(AonPattern));
            if (player->patterns == nullptr) {
                return false;
            }
            const u8* p = chunk;
            for (u32 pat = 0; pat < count; pat++) {
                for (u32 row = 0; row < AON_ROWS_PER_PATTERN; row++) {
                    for (u32 ch = 0; ch < player->num_channels; ch++) {
                        const u8 b1 = *p++;
                        const u8 b2 = *p++;
                        const u8 b3 = *p++;
                        const u8 b4 = *p++;
                        AonCell* cell = &player->patterns[pat].cells[row][ch];
                        cell->note = b1 & 0x3fu;
                        cell->instrument = b2 & 0x3fu;
                        cell->arpeggio = (u8)(((b3 & 0xc0u) >> 4) | ((b2 & 0xc0u) >> 6));
                        cell->effect = b3 & 0x3fu;
                        cell->effect_arg = b4;
                    }
                }
            }
            has_patt = true;
        } else if (memcmp(hdr, "INST", 4) == 0) {
            free(player->instruments);
            player->instruments = nullptr;
            const u32 count = chunk_size / 32u;
            if (count > AON_MAX_INSTRUMENTS) {
                return false;
            }
            player->num_instruments = (u8)count;
            if (count > 0) {
                player->instruments = (AonInstrument*)calloc(count, sizeof(AonInstrument));
                if (player->instruments == nullptr) {
                    return false;
                }
            }
            const u8* p = chunk;
            for (u32 i = 0; i < count; i++) {
                AonInstrument* inst = &player->instruments[i];
                if (p[0] != AonInstrumentType_Sample && p[0] != AonInstrumentType_Synth) {
                    return false;
                }
                inst->type = (AonInstrumentType)p[0];
                inst->volume = p[1];
                inst->fine_tune = p[2];
                inst->waveform = p[3];

                if (inst->type == AonInstrumentType_Sample) {
                    inst->start_offset = nuade_read_be32(p + 4);
                    inst->length = nuade_read_be32(p + 8);
                    inst->loop_start = nuade_read_be32(p + 12);
                    inst->loop_length = nuade_read_be32(p + 16);
                } else {
                    inst->synth_length = p[4];
                    inst->vib_param = p[10];
                    inst->vib_delay = p[11];
                    inst->vib_wave = p[12];
                    inst->wave_speed = p[13];
                    inst->wave_length = p[14];
                    inst->wave_loop_start = p[15];
                    inst->wave_loop_length = p[16];
                    inst->wave_loop_control = p[17];
                }

                inst->envelope_start = p[28];
                inst->envelope_add = p[29];
                inst->envelope_end = p[30];
                inst->envelope_sub = p[31];
                p += 32;
            }
            has_inst = true;
        } else if (memcmp(hdr, "INAM", 4) == 0) {
            inam_chunk = chunk;
            inam_size = chunk_size;
        } else if (memcmp(hdr, "WLEN", 4) == 0) {
            free(player->wave_pool);
            free((void*)player->waveforms);
            free(player->waveform_lengths);
            player->wave_pool = nullptr;
            player->waveforms = nullptr;
            player->waveform_lengths = nullptr;
            total_wave_bytes = 0;
            has_wave = false;

            const u32 count = chunk_size / 4u;
            if (count > AON_MAX_WAVEFORMS) {
                return false;
            }
            player->num_waveforms = (u16)count;
            player->waveform_lengths = (u32*)calloc(count ? count : 1u, sizeof(u32));
            player->waveforms = (const i8**)calloc(count ? count : 1u, sizeof(const i8*));
            if (player->waveform_lengths == nullptr || player->waveforms == nullptr) {
                return false;
            }
            for (u32 i = 0; i < count; i++) {
                const u32 len = nuade_read_be32(chunk + i * 4u);
                if (len > size || len > (u32)size - total_wave_bytes) {
                    return false;
                }
                player->waveform_lengths[i] = len;
                total_wave_bytes += len;
            }
            player->wave_pool = (i8*)calloc((size_t)total_wave_bytes + NUADE_PAULA_MAX_SAMPLE_BYTES, 1);
            if (player->wave_pool == nullptr) {
                return false;
            }
            player->silence = player->wave_pool + total_wave_bytes;
            u32 off = 0;
            for (u32 i = 0; i < count; i++) {
                player->waveforms[i] = player->waveform_lengths[i] > 0 ? (player->wave_pool + off) : nullptr;
                off += player->waveform_lengths[i];
            }
            has_wlen = true;
        } else if (memcmp(hdr, "WAVE", 4) == 0) {
            if (player->wave_pool != nullptr && player->waveform_lengths != nullptr) {
                const u32 copy_len = chunk_size < total_wave_bytes ? chunk_size : total_wave_bytes;
                memcpy(player->wave_pool, chunk, copy_len);
                has_wave = true;
            }
        }

        pos += chunk_size;
        // Amiga IFF chunks are word-aligned; skip pad byte if present.
        if ((chunk_size & 1u) != 0 && pos < size && data[pos] == 0) {
            pos++;
        }
    }

    if (!has_info || !has_arpg || !has_plst || !has_patt || !has_inst || !has_wlen || !has_wave) {
        return false;
    }

    if (inam_chunk != nullptr && player->instruments != nullptr) {
        for (u32 i = 0; i < player->num_instruments && (i + 1u) * 32u <= inam_size; i++) {
            memcpy(player->instruments[i].name, inam_chunk + i * 32u, 32);
            player->instruments[i].name[32] = '\0';
        }
    }

    if (player->num_positions > player->position_list_size) {
        player->num_positions = (u8)player->position_list_size;
    }
    if (player->num_positions == 0) {
        return false;
    }
    if (player->restart_position >= player->num_positions) {
        player->restart_position = 0;
    }

    return true;
}

// Effect helpers (matching ArtofNoise.s / ArtofNoise8.s)

static void do_fx_portamento_up(AonVoice* v, u8 arg) {
    v->per_slide = (i16)(v->per_slide - arg);
}

static void do_fx_portamento_down(AonVoice* v, u8 arg) {
    v->per_slide = (i16)(v->per_slide + arg);
}

static void do_fx_tone_slide(AonVoice* v) {
    if (v->slide_flag && v->per_slide != 0) {
        if (v->per_slide < 0) {
            v->per_slide = (i16)(v->per_slide + v->gliss_spd);
            if (v->per_slide >= 0) {
                v->per_slide = 0;
            }
        } else {
            v->per_slide = (i16)(v->per_slide - v->gliss_spd);
            if (v->per_slide < 0) {
                v->per_slide = 0;
            }
        }
    }
}

static void do_fx_vibrato(AonVoice* v, u8 arg) {
    if (arg != 0) {
        const u8 spd = (u8)((arg & 0xf0u) >> 4);
        if (spd != 0) {
            v->vibrato_spd = spd;
        }
        const u8 ampl = arg & 0x0fu;
        if (ampl != 0) {
            v->vibrato_ampl = (u8)((v->vibrato_ampl & 0xf0u) | ampl);
        }
    }
}

static void do_fx_vib_old_ampl(AonVoice* v) {
    if (v->vib_done) {
        return;
    }
    v->vib_done = true;

    const u8* table;
    const u8 wave = v->vibrato_ampl & 0x60u;
    if (wave == 0) {
        table = s_vibrato_sine;
    } else if (wave == 32) {
        table = s_vibrato_ramp_down;
    } else {
        table = s_vibrato_square;
    }

    const u8 vib_val = table[v->vibrato_pos & 0x1fu];
    const u16 add = (u16)(((u32)(v->vibrato_ampl & 0x0fu) * (u32)vib_val) >> 7);

    if (v->vibrato_ampl & 0x80u) {
        v->period = (u16)(v->period - add);
    } else {
        v->period = (u16)(v->period + add);
    }

    v->vibrato_pos = (u8)(v->vibrato_pos + v->vibrato_spd);
    if (v->vibrato_pos >= 32) {
        v->vibrato_pos &= 0x1fu;
        v->vibrato_ampl ^= 0x80u;
    }
}

static void do_fx_volume_slide(AonVoice* v, u8 arg) {
    const u8 lo = arg & 0x0fu;
    const u8 hi = (u8)((arg & 0xf0u) >> 4);
    i32 vol = v->volume;

    if (hi == 0) {
        vol -= lo;
        if (vol < 0) {
            vol = 0;
        }
    } else {
        vol += hi;
        if (vol > 64) {
            vol = 64;
        }
    }
    v->volume = (u8)vol;
}

static void do_fx_fine_vol_up(const AonPlayer* player, AonVoice* v, u8 arg) {
    if (player->global.frame_cnt == 0) {
        i32 vol = (i32)v->volume + arg;
        if (vol > 64) {
            vol = 64;
        }
        v->volume = (u8)vol;
    }
}

static void do_fx_fine_vol_down(const AonPlayer* player, AonVoice* v, u8 arg) {
    if (player->global.frame_cnt == 0) {
        i32 vol = (i32)v->volume - arg;
        if (vol < 0) {
            vol = 0;
        }
        v->volume = (u8)vol;
    }
}

static void do_fx_fine_vol_up_down(const AonPlayer* player, AonVoice* v, u8 arg) {
    const u8 hi = (u8)((arg & 0xf0u) >> 4);
    if (hi == 0) {
        do_fx_fine_vol_down(player, v, arg & 0x0fu);
    } else {
        do_fx_fine_vol_up(player, v, hi);
    }
}

// ADSR, sample start, and synth init

static void init_adsr(AonVoice* v, const AonInstrument* instr) {
    if (v->fx_com != AON_FX_SYNTH_CONTROL || (v->fx_dat & 0x01u) == 0) {
        v->synth_vol = instr->envelope_start;
        if (instr->envelope_add != 0) {
            v->synth_add = instr->envelope_add;
            v->synth_sub = instr->envelope_sub;
            v->synth_end = instr->envelope_end;
            v->synth_env = AonEnvelopeState_Add;
        } else {
            v->synth_vol = 127;
            v->synth_env = AonEnvelopeState_Done;
        }
    }
}

static void start_repeat(const AonPlayer* player, const AonCell* cell, AonVoice* v, const AonInstrument* instr) {
    if (cell->note != 0) {
        v->per_slide = 0;
    }

    if (instr->waveform >= player->num_waveforms) {
        return;
    }
    const i8* waveform = player->waveforms[instr->waveform];

    v->old_wave_len = v->wave_len;
    v->wave_len = (u16)instr->length;

    if (instr->loop_length != 0) {
        if (player->global.oversize || instr->loop_start != 0) {
            v->repeat_start = waveform;
            v->repeat_offset = instr->loop_start * 2u;
            v->repeat_length = (u16)instr->loop_length;
            if (!player->global.oversize) {
                v->wave_len = (u16)(instr->loop_length + instr->loop_start);
            }
        } else {
            v->repeat_start = waveform;
            v->repeat_offset = 0;
            v->repeat_length = (u16)instr->loop_length;
        }
    } else {
        v->repeat_start = nullptr;
        v->repeat_offset = 0;
        v->repeat_length = 0;
    }

    const u32 offset = instr->start_offset * 2u;
    v->wave_len = (u16)(v->wave_len - (u16)(v->old_sample_offset / 2u));

    if (v->fx_com == AON_FX_SAMPLE_OFFSET) {
        const u32 new_offset = (u32)v->fx_dat * 256u;
        const i32 new_wave_len = (i32)v->wave_len - (i32)(new_offset / 2u);

        if (new_wave_len < 0) {
            // ArtofNoise.s L_A02 / ArtofNoise8.s:771-772: wave_len = repeat_length (words).
            v->waveform = v->repeat_start;
            v->waveform_offset = v->repeat_offset;
            v->wave_len = v->repeat_length;
        } else {
            v->wave_len = (u16)new_wave_len;
            v->old_sample_offset += new_offset;
            v->waveform = waveform;
            v->waveform_offset = offset + v->old_sample_offset;
        }
    } else {
        v->waveform = waveform;
        v->waveform_offset = offset + v->old_sample_offset;
    }
}

static void start_sample(const AonPlayer* player, const AonCell* cell, AonVoice* v, const AonInstrument* instr) {
    v->vib_on = AON_VIB_OFF;
    v->ch_mode = 0;

    if (v->fx_com == AON_FX_EXTRA) {
        const u8 extra = v->fx_dat & 0xf0u;
        const u8 lo = v->fx_dat & 0x0fu;

        if (extra == AON_EFX_NOTE_DELAY) {
            v->step_fx_cnt = lo;
        } else {
            if (extra == AON_EFX_RETRIG_NOTE) {
                v->step_fx_cnt = lo;
            }
            v->ch_flag = 3;
        }
    } else {
        v->ch_flag = 3;
    }

    start_repeat(player, cell, v, instr);
}

static void init_synth(const AonPlayer* player, const AonCell* cell, AonVoice* v, const AonInstrument* instr) {
    v->ch_mode = 1;

    const u8 effect = v->fx_com;
    const u8 extra = v->fx_dat & 0xf0u;

    if (effect == AON_FX_EXTRA && extra == AON_EFX_RETRIG_NOTE) {
        v->step_fx_cnt = v->fx_dat & 0x0fu;
    }

    if (cell->note != 0) {
        v->per_slide = 0;

        const u8 arg = (effect == AON_FX_SYNTH_CONTROL) ? v->fx_dat : 0;

        if ((arg & 0x10u) == 0) {
            if (effect == AON_FX_EXTRA && extra == AON_EFX_NOTE_DELAY) {
                v->step_fx_cnt = v->fx_dat & 0x0fu;
            } else {
                v->ch_flag = 3;
            }

            if (instr->waveform >= player->num_waveforms) {
                return;
            }
            const i8* waveform = player->waveforms[instr->waveform];
            bool reset = true;

            if (v->waveform == waveform && v->waveform_offset == 0) {
                v->ch_flag = 0;
                reset = (v->synth_wave_cont == 0);
            }

            if (reset) {
                v->waveform = waveform;
                v->waveform_offset = 0;

                const u16 wave_length = instr->synth_length;
                u32 offset = 0;

                if (effect == AON_FX_SAMPLE_OFFSET) {
                    offset = (u32)v->fx_dat * (u32)wave_length;
                    if (v->synth_wave_stop != 0) {
                        v->synth_wave_act = waveform;
                        v->synth_wave_act_offset = offset;
                        v->repeat_start = waveform;
                        v->repeat_offset = offset;
                    }
                }

                if (v->synth_wave_stop == 0) {
                    v->synth_wave_act = waveform;
                    v->synth_wave_act_offset = offset;
                    v->old_wave_len = v->wave_len;
                    v->wave_len = wave_length;
                    v->repeat_length = wave_length;

                    const u32 wl2 = (u32)wave_length * 2u;
                    v->synth_wave_add_bytes = (i32)wl2;

                    v->repeat_start = waveform;
                    v->repeat_offset = (u32)instr->wave_loop_start * wl2 + offset;

                    v->synth_wave_end_offset = (u32)instr->wave_length * wl2 + offset;

                    v->synth_wave_rep = waveform;
                    v->synth_wave_rep_offset = (u32)instr->wave_loop_start * wl2 + offset;
                    v->synth_wave_rep_end_offset
                        = (u32)(instr->wave_loop_length + instr->wave_loop_start) * wl2 + offset;

                    v->synth_wave_cnt = instr->wave_speed;
                    v->synth_wave_spd = instr->wave_speed;
                    v->synth_wave_rep_ctrl = instr->wave_loop_control;
                }
            }
        }

        v->vib_on = 0;

        if (instr->vib_wave != 3) {
            v->vibrato_trig_delay = (i16)instr->vib_delay;

            if (instr->vib_param != 0) {
                do_fx_vibrato(v, instr->vib_param);
                v->vibrato_ampl &= 0x9fu;
                v->vibrato_ampl |= (u8)((instr->vib_wave >> 3) | (instr->vib_wave << 5));
                v->vib_cont = 1;
            } else {
                v->vibrato_trig_delay = -2;
            }
        } else {
            v->vib_on = AON_VIB_OFF;
        }
    }
}

static void use_old_instrument(const AonPlayer* player, const AonCell* cell, AonVoice* v, const AonInstrument* instr) {
    v->vib_cont = 0;
    init_adsr(v, instr);

    if (instr->type == AonInstrumentType_Sample) {
        start_sample(player, cell, v, instr);
    } else {
        init_synth(player, cell, v, instr);
    }
}

// Step & pattern decoding

static bool is_tone_portamento(u8 fx) {
    return fx == AON_FX_TONE_PORTAMENTO || fx == AON_FX_TONE_PORT_VOL || fx == AON_FX_VOL_TONE_PORT
           || fx == AON_FX_FINE_VOL_TONE_PORT;
}

static void get_da_channel(AonPlayer* player, const AonCell* cell, AonVoice* v) {
    v->fx_com = cell->effect;
    v->fx_dat = cell->effect_arg;

    // ArtofNoise.s L_66A / ArtofNoise8.s:402: always clear step_fx_cnt on every new row.
    v->step_fx_cnt = 0;

    if (v->fx_com == AON_FX_PATTERN_BREAK) {
        if (player->global.pat_cnt == 63) {
            player->global.pat_cnt = 62;
        }
    }

    const u8 arg_hi = v->fx_dat & 0xf0u;
    const u8 arg_lo = v->fx_dat & 0x0fu;

    if (v->fx_com == AON_FX_NEW_VOLUME) {
        v->step_fx_cnt = arg_lo;
    } else if (v->fx_com == AON_FX_EXTRA) {
        if (arg_hi == AON_EFX_NOTE_CUT) {
            v->step_fx_cnt = arg_lo;
        } else if (arg_hi == AON_EFX_PATTERN_DELAY) {
            if (player->global.pat_delay_cnt < 0) {
                player->global.pat_delay_cnt = (i8)arg_lo;
            }
        } else if (arg_hi == AON_EFX_PATTERN_LOOP) {
            if (player->global.loop_cnt != AON_LOOP_DONE && arg_lo != 0) {
                if (player->global.loop_cnt == 0) {
                    player->global.loop_cnt = arg_lo;
                }
                player->global.loop_cnt--;
                if (player->global.loop_cnt == 0) {
                    player->global.loop_cnt = AON_LOOP_DONE;
                }
                player->global.loop_flag = true;
            }
        }
    }

    const AonInstrument* instr;
    const i16 instr_num = (i16)cell->instrument - 1;

    if (instr_num < 0) {
        instr = v->instrument;
        if (instr == nullptr) {
            return;
        }
        if (cell->note != 0 && !is_tone_portamento(v->fx_com)) {
            use_old_instrument(player, cell, v, instr);
        }
    } else {
        if (instr_num >= (i16)player->num_instruments) {
            return;
        }
        instr = &player->instruments[instr_num];

        if (cell->note == 0) {
            if (instr->type == AonInstrumentType_Sample && v->instrument != instr) {
                v->instrument = instr;
                v->instrument_number = instr_num;
                v->ch_flag = 1;
                start_repeat(player, cell, v, instr);
            }
            v->volume = instr->volume;
        } else {
            v->old_sample_offset = 0;
            if (v->instrument != instr || !is_tone_portamento(v->fx_com)) {
                v->instrument = instr;
                v->instrument_number = instr_num;
                use_old_instrument(player, cell, v, instr);
            }
            v->volume = instr->volume;
        }
    }

    u8 note = cell->note;
    if (note == 0) {
        note = v->last_note;
        if (note == 0 || note > 60) {
            return;
        }
    } else {
        v->slide_flag = false;
        v->last_note = note;
        if (note > 60) {
            return;
        }
    }

    v->arpeggio_fine_tune = instr->fine_tune & 0x0fu;
    note--;

    if (is_tone_portamento(v->fx_com) && cell->note != 0) {
        v->slide_flag = true;
        const u16 period = s_period_table[v->arpeggio_fine_tune][note];
        v->per_slide = (i16)((i32)v->period + (i32)v->per_slide - (i32)period);
    }

    if (v->arpeggio_tab[1] == -1) {
        v->arpeggio_off = 0;
        v->arpeggio_cnt = 0;
    }

    if (v->fx_com == AON_FX_ARPEGGIO && v->fx_dat != 0) {
        const u8 arp1 = (u8)((v->fx_dat & 0xf0u) >> 4);
        const u8 arp2 = v->fx_dat & 0x0fu;

        v->arpeggio_tab[0] = note;
        v->arpeggio_tab[1] = (i16)(note + arp1);
        v->arpeggio_tab[2] = (i16)(note + arp2);
        v->arpeggio_tab[3] = -1;
    } else {
        const u8* arp = player->arpeggios[cell->arpeggio & 0x0fu];
        u32 read_off = 0;
        u32 write_off = 0;

        u8 arp_byte = arp[read_off++];
        u8 count = (u8)(arp_byte >> 4);

        if (count != 0) {
            v->arpeggio_tab[write_off++] = (i16)((arp_byte & 0x0fu) + note);
            count--;

            while (count > 0 && read_off < AON_ARPEGGIO_LENGTH && write_off < 7) {
                arp_byte = arp[read_off];
                v->arpeggio_tab[write_off++] = (i16)(((arp_byte & 0xf0u) >> 4) + note);
                count--;
                if (count == 0 || write_off >= 7) {
                    break;
                }
                v->arpeggio_tab[write_off++] = (i16)((arp_byte & 0x0fu) + note);
                count--;
                read_off++;
            }
        } else {
            v->arpeggio_off = 0;
            v->arpeggio_cnt = (u8)(v->arpeggio_spd > 0 ? v->arpeggio_spd - 1 : 0);
            v->arpeggio_tab[write_off++] = note;
        }

        v->arpeggio_tab[write_off] = -1;
    }
}

static void play_new_step(AonPlayer* player) {
    AonGlobalState* g = &player->global;
    bool one_more_time;

    do {
        one_more_time = false;

        if (!g->pattern_break) {
            if (g->pat_delay_cnt > 0) {
                g->pat_delay_cnt--;
                return;
            }

            g->pat_delay_cnt = -1;

            if (g->current_pattern >= player->num_patterns) {
                g->current_pattern = 0;
            }
            g->display_row = g->pat_cnt;
            const AonPattern* pattern = &player->patterns[g->current_pattern];
            for (u32 i = 0; i < player->num_channels; i++) {
                get_da_channel(player, &pattern->cells[g->pat_cnt][i], &player->voices[i]);
            }

            if (g->loop_flag) {
                g->loop_flag = false;
                g->pat_cnt = g->loop_point;
                return;
            }

            g->pat_cnt++;
            if (g->pat_cnt < AON_ROWS_PER_PATTERN) {
                return;
            }

            g->pat_cnt = 0;
        } else {
            // Pattern break (Bxx / Dxx): preserve g->pat_cnt set by Dxx (or 0 set by Bxx).
            g->position = g->new_position;
            g->has_pos_jump = false;
        }

        g->pat_delay_cnt = 0;
        g->loop_point = 0;
        g->loop_cnt = 0;

        g->position++;
        if (g->position >= player->num_positions) {
            g->position = player->restart_position;
            player->looped_flag = true;
        }

        if (g->pattern_break) {
            g->pattern_break = false;
            const u8 pat = player->position_list[g->position];
            g->current_pattern = (pat < player->num_patterns) ? pat : 0;
            one_more_time = true;
        }
    } while (one_more_time);
}

// Synth wavetable & ADSR

static void synth_reset_loop(AonVoice* v) {
    switch (v->synth_wave_rep_ctrl) {
        case 0: // Normal
            v->synth_wave_act = v->synth_wave_rep;
            v->synth_wave_act_offset = v->synth_wave_rep_offset;
            v->synth_wave_end_offset = v->synth_wave_rep_end_offset;
            break;
        case 1: {
            // Backwards (ArtofNoise.s L_C30 / ArtofNoise8.s:990)
            v->synth_wave_act = v->synth_wave_rep;
            v->synth_wave_act_offset = v->synth_wave_rep_end_offset;
            i32 offset = v->synth_wave_add_bytes;
            if (offset >= 0) {
                offset = -offset;
            }
            if (v->synth_wave_stop != 0) {
                return;
            }
            v->synth_wave_act_offset = (u32)((i32)v->synth_wave_act_offset + offset);
            v->synth_wave_add_bytes = offset;
            break;
        }
        default: // Ping-pong
            v->synth_wave_act = v->synth_wave_rep;
            v->synth_wave_end_offset = v->synth_wave_rep_end_offset;
            v->synth_wave_act_offset = (u32)((i32)v->synth_wave_act_offset - v->synth_wave_add_bytes);
            v->synth_wave_add_bytes = -v->synth_wave_add_bytes;
            break;
    }
}

static void do_synth(AonVoice* v) {
    v->vib_done = false;

    if (v->ch_flag == 0) {
        if (v->ch_mode != 0 && v->waveform != nullptr && v->synth_wave_stop == 0) {
            v->synth_wave_cnt++;
            if (v->synth_wave_cnt >= v->synth_wave_spd) {
                v->synth_wave_cnt = 0;

                const i32 add_bytes = v->synth_wave_add_bytes;
                v->synth_wave_act_offset = (u32)((i32)v->synth_wave_act_offset + add_bytes);

                if (add_bytes < 0) {
                    if ((i32)v->synth_wave_act_offset < (i32)v->synth_wave_rep_offset) {
                        synth_reset_loop(v);
                    }
                } else {
                    if ((i32)v->synth_wave_act_offset >= (i32)v->synth_wave_end_offset) {
                        synth_reset_loop(v);
                    }
                }

                v->ch_flag = 1;
                v->repeat_start = v->synth_wave_act;
                v->repeat_offset = v->synth_wave_act_offset;
            }
        }

        // ADSR envelope and vibrato trigger delay (ArtofNoise8.s:938-941 runs even if ch_mode == 0).
        if (v->ch_mode == 0 || v->waveform != nullptr) {
            i32 vol = v->synth_vol;
            switch (v->synth_env) {
                case AonEnvelopeState_Add:
                    vol += v->synth_add;
                    if (vol > 127) {
                        vol = 127;
                        v->synth_env = AonEnvelopeState_Sub;
                    }
                    break;
                case AonEnvelopeState_Sub:
                    vol -= v->synth_sub;
                    if (vol <= v->synth_end) {
                        vol = v->synth_end;
                        v->synth_env = AonEnvelopeState_Done;
                    }
                    break;
                case AonEnvelopeState_Done:
                    break;
            }
            v->synth_vol = (u8)vol;

            if (v->vib_on != AON_VIB_OFF) {
                if (v->vibrato_trig_delay == -1) {
                    v->vib_on = 1;
                } else {
                    v->vibrato_trig_delay--;
                }
            }
        }
    }

    if (v->vib_on == 1) {
        do_fx_vib_old_ampl(v);
    }
}

// Per-voice effect execution

static void do_fx(AonPlayer* player, AonVoice* v) {
    AonGlobalState* g = &player->global;

    if (v->vib_cont == 0) {
        v->vib_on = AON_VIB_OFF;
    }

    v->arpeggio_cnt++;
    if (v->arpeggio_cnt >= v->arpeggio_spd) {
        v->arpeggio_cnt = 0;

        i16 period_offset;
        do {
            period_offset = v->arpeggio_tab[v->arpeggio_off & 0x07u];
            if (period_offset < 0) {
                v->arpeggio_off = 0;
            }
        } while (period_offset < 0);

        if (period_offset >= 60) {
            period_offset = 59;
        }
        v->period = s_period_table[v->arpeggio_fine_tune][period_offset];
        v->arpeggio_off = (u16)((v->arpeggio_off + 1u) & 0x07u);
    }

    if (v->fx_com != AON_FX_ARPEGGIO) {
        const u8 arg = v->fx_dat;

        if (g->frame_cnt != 0) {
            switch (v->fx_com) {
                case AON_FX_SLIDE_UP:
                    do_fx_portamento_up(v, arg);
                    break;
                case AON_FX_SLIDE_DOWN:
                    do_fx_portamento_down(v, arg);
                    break;
                case AON_FX_TONE_PORTAMENTO:
                    if (arg != 0) {
                        v->gliss_spd = arg;
                    }
                    do_fx_tone_slide(v);
                    break;
                case AON_FX_VIBRATO:
                    v->vib_on = 1;
                    do_fx_vibrato(v, arg);
                    break;
                case AON_FX_TONE_PORT_VOL:
                    do_fx_tone_slide(v);
                    do_fx_volume_slide(v, arg);
                    break;
                case AON_FX_VIB_VOL:
                    do_fx_vib_old_ampl(v);
                    do_fx_volume_slide(v, arg);
                    break;
                case AON_FX_VOLUME_SLIDE:
                    do_fx_volume_slide(v, arg);
                    break;
                default:
                    break;
            }
        }

        switch (v->fx_com) {
            case AON_FX_POSITION_JUMP:
                g->new_position = (u8)(arg - 1u);
                g->pat_cnt = 0;
                g->pattern_break = true;
                g->has_pos_jump = true;
                break;

            case AON_FX_SET_VOLUME:
                v->volume = arg > 64 ? 64 : arg;
                break;

            case AON_FX_PATTERN_BREAK: {
                const u8 lo = arg & 0x0fu;
                const u8 hi = arg & 0xf0u;
                const u8 temp = (u8)(hi >> 1);
                u8 p = (u8)(temp + (temp >> 2) + lo);
                if (p >= AON_ROWS_PER_PATTERN) {
                    p = 0;
                }
                g->pat_cnt = p;
                if (!g->has_pos_jump) {
                    g->new_position = g->position;
                }
                g->pattern_break = true;
                break;
            }

            case AON_FX_EXTRA: {
                const u8 lo = arg & 0x0fu;
                const u8 hi = arg & 0xf0u;

                switch (hi) {
                    case AON_EFX_SET_FILTER:
                        break;
                    case AON_EFX_FINE_SLIDE_UP:
                        if (g->frame_cnt == 0) {
                            v->per_slide = (i16)(v->per_slide - lo);
                        }
                        break;
                    case AON_EFX_FINE_SLIDE_DOWN:
                        if (g->frame_cnt == 0) {
                            v->per_slide = (i16)(v->per_slide + lo);
                        }
                        break;
                    case AON_EFX_SET_VIB_WAVE: {
                        u8 w = lo & 0x03u;
                        w = (u8)((w >> 3) | (w << 5));
                        v->vibrato_ampl = (u8)((v->vibrato_ampl & 0x9fu) | w);
                        break;
                    }
                    case AON_EFX_SET_LOOP: {
                        // Mask to 0..63 so row 63 (pat_cnt wrapped to 0) maps to 63, not 255.
                        const u8 lp = (u8)((g->pat_cnt - 1u) & 63u);
                        if (lp != g->loop_point) {
                            g->loop_point = lp;
                            g->loop_cnt = 0;
                        }
                        break;
                    }
                    case AON_EFX_PATTERN_LOOP:
                        if (lo == 0) {
                            const u8 lp = (u8)((g->pat_cnt - 1u) & 63u);
                            if (lp != g->loop_point) {
                                g->loop_point = lp;
                                g->loop_cnt = 0;
                            }
                        }
                        break;
                    case AON_EFX_RETRIG_NOTE:
                    case AON_EFX_NOTE_DELAY:
                        if (v->step_fx_cnt == 0) {
                            v->ch_flag = 3;
                            v->fx_com = AON_FX_DONE;
                        } else {
                            v->step_fx_cnt--;
                        }
                        break;
                    case AON_EFX_FINE_VOL_UP:
                        do_fx_fine_vol_up(player, v, lo);
                        break;
                    case AON_EFX_FINE_VOL_DOWN:
                        do_fx_fine_vol_down(player, v, lo);
                        break;
                    case AON_EFX_NOTE_CUT:
                        if (v->step_fx_cnt == 0) {
                            v->volume = 0;
                        } else {
                            v->step_fx_cnt--;
                        }
                        break;
                    default:
                        break;
                }
                break;
            }

            case AON_FX_SET_SPEED:
                if (arg != 0) {
                    if (arg <= 32) {
                        g->speed = arg;
                    } else if (arg <= 200) {
                        g->tempo = arg;
                    }
                } else {
                    // ArtofNoise.s L_F8E..L_F92 / ArtofNoise8.s:1365-1372: halt stepping & reset tempo to 125.
                    g->speed = 0;
                    g->tempo = 125;
                    player->ended_flag = true;
                }
                break;

            case AON_FX_NEW_VOLUME:
                if (v->step_fx_cnt == 0) {
                    v->volume = (u8)(((arg & 0xf0u) >> 4) * 4u + 4u);
                } else {
                    v->step_fx_cnt--;
                }
                break;

            case AON_FX_WAVE_SPEED:
                v->synth_wave_spd = (u8)((arg & 0xf0u) >> 4);
                break;

            case AON_FX_SET_ARP_SPEED:
                if ((arg & 0x0fu) != 0) {
                    v->arpeggio_spd = arg & 0x0fu;
                }
                break;

            case AON_FX_VOL_VIBRATO:
                do_fx_vib_old_ampl(v);
                v->volume = arg > 64 ? 64 : arg;
                break;

            case AON_FX_FINE_SLIDE_PORT_UP: {
                const u8 lo = arg & 0x0fu;
                const i8 nib = s_nibble_tab[(arg & 0xf0u) >> 4];
                if (nib < 0) {
                    do_fx_fine_vol_down(player, v, (u8)(-nib));
                } else {
                    do_fx_fine_vol_up(player, v, (u8)nib);
                }
                if (g->frame_cnt != 0) {
                    do_fx_portamento_up(v, lo);
                }
                break;
            }

            case AON_FX_FINE_SLIDE_PORT_DN: {
                const u8 lo = arg & 0x0fu;
                const i8 nib = s_nibble_tab[(arg & 0xf0u) >> 4];
                if (nib < 0) {
                    do_fx_fine_vol_down(player, v, (u8)(-nib));
                } else {
                    do_fx_fine_vol_up(player, v, (u8)nib);
                }
                if (g->frame_cnt != 0) {
                    do_fx_portamento_down(v, lo);
                }
                break;
            }

            case AON_FX_AVOID_NOISE:
                g->noise_avoid = (arg != 0);
                break;

            case AON_FX_OVERSIZE:
                g->oversize = (arg != 0);
                break;

            case AON_FX_FINE_VOL_VIB:
                do_fx_vib_old_ampl(v);
                do_fx_fine_vol_up_down(player, v, arg);
                break;

            case AON_FX_SYNTH_DRUMS:
                do_fx_portamento_down(v, (u8)((arg >> 4) * 8u));
                do_fx_volume_slide(v, arg & 0x0fu);
                break;

            case AON_FX_VOL_TONE_PORT:
                do_fx_tone_slide(v);
                v->volume = arg > 64 ? 64 : arg;
                break;

            case AON_FX_FINE_VOL_TONE_PORT:
                do_fx_tone_slide(v);
                do_fx_fine_vol_up_down(player, v, arg);
                break;

            case AON_FX_SET_TRACK_VOL:
                v->track_volume = arg > 64 ? 64 : arg;
                break;

            case AON_FX_WAVE_TABLE_MODE:
                v->synth_wave_cont = arg & 0x0fu;
                v->synth_wave_stop = (u8)((arg & 0xf0u) >> 4);
                break;

            case AON_FX_EXTERNAL_EVENT:
            default:
                break;
        }
    }

    do_synth(v);
}

// Hardware / mixer output per tick

static u16 clamped_period(const AonVoice* v) {
    i32 period = (i32)v->period + (i32)v->per_slide;
    if (period < 103) {
        period = 103;
    } else if (period > 65535) {
        period = 65535;
    }
    return (u16)period;
}

static u8 compute_volume(const AonPlayer* player, const AonVoice* v) {
    if (player->num_channels == 8) {
        // ArtofNoise8.s:2774-2783 + mix_startsamples:2131-2133: synth_vol not shifted >> 1, final clamped to 64.
        u32 vol = ((((u32)v->volume * (u32)v->synth_vol) >> 6) * (u32)v->track_volume) >> 6;
        if (vol > 64) {
            vol = 64;
        }
        return (u8)vol;
    }
    // ArtofNoise.s L_1206: lsr.b #1 on synth_vol, then >> 6 twice.
    const u32 sv = (u32)(v->synth_vol >> 1);
    u32 vol = ((((u32)v->volume * sv) >> 6) * (u32)v->track_volume) >> 6;
    if (vol > 64) {
        vol = 64;
    }
    return (u8)vol;
}

static u32 waveform_size_for(const AonPlayer* player, const i8* ptr) {
    if (ptr == nullptr) {
        return 0;
    }
    for (u32 i = 0; i < player->num_waveforms; i++) {
        if (player->waveforms[i] == ptr) {
            return player->waveform_lengths[i];
        }
    }
    return 0;
}

static void safe_slice(const AonPlayer* player, const i8* base, u32 offset, u16 len_words, const i8** out_ptr,
                       u16* out_words) {
    if (base == nullptr) {
        *out_ptr = player->silence;
        *out_words = 1;
        return;
    }
    const u32 buf_size = waveform_size_for(player, base);
    if (offset >= buf_size) {
        *out_ptr = player->silence;
        *out_words = 1;
        return;
    }
    const u32 avail_words = (buf_size - offset) / 2u;
    if (avail_words == 0) {
        *out_ptr = player->silence;
        *out_words = 1;
        return;
    }
    u32 words = len_words;
    if (words == 0 || words > avail_words) {
        words = avail_words;
    }
    *out_ptr = base + offset;
    *out_words = (u16)(words > 65535u ? 65535u : words);
}

static void sync_paula_voice(AonPlayer* player, u32 ch, NuadeVoices* voices, f32 vol_scale) {
    AonVoice* v = &player->voices[ch];
    NuadePaulaChannel* p = &player->paula[ch];

    if (v->fx_com == AON_FX_EXTRA && (v->fx_dat & 0xf0u) == AON_EFX_NOTE_DELAY) {
        return;
    }

    const bool is_4ch = (player->num_channels == 4);
    const bool skip_dma
        = is_4ch && player->global.noise_avoid && v->old_wave_len > 0 && v->old_wave_len <= 255 && v->wave_len <= 255;

    if ((v->ch_flag & 0x02u) != 0 && v->waveform != nullptr && !skip_dma) {
        const i8* start_ptr;
        u16 start_words;
        safe_slice(player, v->waveform, v->waveform_offset, v->wave_len, &start_ptr, &start_words);
        nuade_paula_channel_dma_off(p);
        p->lc = start_ptr;
        p->len_words = start_words;
        nuade_paula_channel_dma_on(p);
    }

    // Always latch repeat pointer/length (ArtofNoise.s L_128C writes AUDxLC/AUDxLEN every tick).
    // This ensures synth retrigger on the same waveform, non-looping sample switches (note==0),
    // and wavetable steps all latch cleanly at the next loop boundary.
    if (v->repeat_start != nullptr && v->repeat_length > 0) {
        const i8* rep_ptr;
        u16 rep_words;
        safe_slice(player, v->repeat_start, v->repeat_offset, v->repeat_length, &rep_ptr, &rep_words);
        p->lc = rep_ptr;
        p->len_words = rep_words;
    } else {
        p->lc = player->silence;
        p->len_words = 1;
    }

    p->period = clamped_period(v);
    const u8 vol = compute_volume(player, v);
    p->volume = vol;

    nuade_paula_channel_sync(p, ch, voices);
    // Override volume when scaling 8ch HQ (halved vs 4ch to match 8ch >> 7 table).
    if (vol_scale != 64.0f) {
        nuade_voice_set_volume(voices, ch, (f32)vol / vol_scale);
    }

    v->ch_flag = 0;
}

static void sync_softmix_voice(AonPlayer* player, u32 ch, u32 n_samples, NuadeVoices* voices) {
    AonVoice* v = &player->voices[ch];
    AonSoftMixVoice* m = &player->softmix[ch];

    const bool skip_delay = (v->fx_com == AON_FX_EXTRA && (v->fx_dat & 0xf0u) == AON_EFX_NOTE_DELAY);

    if (!skip_delay) {
        if ((v->ch_flag & 0x02u) != 0 && v->waveform != nullptr) {
            const i8* start_ptr;
            u16 start_words;
            safe_slice(player, v->waveform, v->waveform_offset, v->wave_len, &start_ptr, &start_words);
            m->wave_ptr = start_ptr;
            m->wave_len = (u32)start_words * 2u;
            m->pos = 0;
            m->frac = 0;
            m->active = (m->wave_len > 2u);
        }

        if (v->repeat_start != nullptr && v->repeat_length > 0) {
            const i8* rep_ptr;
            u16 rep_words;
            safe_slice(player, v->repeat_start, v->repeat_offset, v->repeat_length, &rep_ptr, &rep_words);
            m->rep_ptr = rep_ptr;
            m->rep_len = (u32)rep_words * 2u;
        } else {
            m->rep_ptr = nullptr;
            m->rep_len = 0;
        }

        m->period = clamped_period(v);
        m->volume = compute_volume(player, v);
        v->ch_flag = 0;
    }

    const u16 period = m->period > 0 ? m->period : clamped_period(v);
    const u8 vol = m->volume;

    // ArtofNoise8.s:2174-2191: 16.16 fixed-point step = (250 << 16) / period; N.0000 -> (N-1).FFFF.
    u32 step = ((u32)AON8_MIX_PERIOD << 16) / (u32)period;
    if ((step & 0xffffu) == 0 && step > 0) {
        step -= 1u;
    }
    const u32 int_step = step >> 16;
    const u16 frac_step = (u16)(step & 0xffffu);

    i8* out = m->buf[m->buf_idx];
    m->buf_idx ^= 1u;

    for (u32 i = 0; i < n_samples; i++) {
        if (!m->active || m->wave_ptr == nullptr) {
            out[i] = 0;
            continue;
        }
        if (m->pos >= m->wave_len) {
            if (m->rep_ptr != nullptr && m->rep_len > 2u) {
                m->wave_ptr = m->rep_ptr;
                m->wave_len = m->rep_len;
                m->pos = 0;
            } else {
                m->active = false;
                out[i] = 0;
                continue;
            }
        }
        // ArtofNoise8.s mix_multab64: arithmetic shift right by 7, range [-64, +63].
        out[i] = (i8)(((i32)m->wave_ptr[m->pos] * (i32)vol) >> 7);

        const u16 old_frac = m->frac;
        m->frac = (u16)(m->frac + frac_step);
        const u32 carry = (m->frac < old_frac) ? 1u : 0u;
        m->pos += int_step + carry;
    }

    const NuadeSample sample = {
        .data = out,
        .format = NuadeSampleFormat_S8,
        .length = n_samples,
        .loop_start = n_samples - 1u,
        .loop_length = 1u,
    };
    nuade_voice_play(voices, ch, &sample, 0);
    nuade_voice_set_pitch(voices, ch, AON8_MIX_HZ);
    nuade_voice_set_volume(voices, ch, 1.0f);
}

static u32 tick_length_cia(const AonPlayer* player) {
    const u32 tempo = player->global.tempo > 0 ? player->global.tempo : 125u;
    if (player->num_channels == 8) {
        return 1773447u / tempo;
    }
    // ArtofNoise.s: 3-phase CIA-B timer = 3 * floor(591149 / tempo).
    return 3u * (591149u / tempo);
}

// Lifecycle & playback API

AonPlayer* aon_create(const uint8_t* data, size_t size) {
    if (!aon_probe(data, size)) {
        return nullptr;
    }
    AonPlayer* player = (AonPlayer*)calloc(1, sizeof(AonPlayer));
    if (player == nullptr) {
        return nullptr;
    }
    if (!aon_load(player, data, size)) {
        aon_destroy(player);
        return nullptr;
    }
    return player;
}

void aon_destroy(AonPlayer* player) {
    if (player == nullptr) {
        return;
    }
    free(player->position_list);
    free(player->patterns);
    free(player->instruments);
    free(player->wave_pool);
    free((void*)player->waveforms);
    free(player->waveform_lengths);
    free(player);
}

void aon_set_hq_mode(AonPlayer* player, bool enabled) {
    if (player != nullptr && player->hq_mode != enabled) {
        player->hq_mode = enabled;
        player->mode_dirty = true;
    }
}

bool aon_hq_mode(const AonPlayer* player) {
    return player != nullptr ? player->hq_mode : false;
}

bool aon_start(AonPlayer* player, NuadeVoices* voices) {
    if (player == nullptr) {
        return false;
    }

    memset(&player->global, 0, sizeof(player->global));
    player->global.tempo = 125;
    player->global.speed = 6;
    player->global.position = 0;
    const u8 pat = player->position_list[0];
    player->global.current_pattern = (pat < player->num_patterns) ? pat : 0;

    memset(player->voices, 0, sizeof(player->voices));
    memset(player->paula, 0, sizeof(player->paula));
    memset(player->softmix, 0, sizeof(player->softmix));
    player->mix_cia_rem = 0;
    player->mode_dirty = false;
    player->looped_flag = false;
    player->ended_flag = false;

    const f32* pan = (player->num_channels == 8) ? s_pan8 : s_pan4;

    for (u32 i = 0; i < player->num_channels; i++) {
        AonVoice* v = &player->voices[i];
        v->instrument_number = -1;
        v->vib_on = 0;
        v->track_volume = 64;
        v->arpeggio_tab[0] = 0;
        v->arpeggio_tab[1] = -1;

        if (voices != nullptr) {
            nuade_voice_stop(voices, i);
            nuade_voice_set_pan(voices, i, pan[i]);
        }
    }

    return true;
}

AonTickResult aon_tick(AonPlayer* player, NuadeVoices* voices) {
    if (player == nullptr) {
        return (AonTickResult) { 0 };
    }

    AonGlobalState* g = &player->global;
    player->looped_flag = false;
    player->ended_flag = false;

    g->frame_cnt++;

    if (g->speed != 0 && g->frame_cnt >= g->speed) {
        g->frame_cnt = 0;
        play_new_step(player);
    }

    const u8 pat = player->position_list[g->position];
    g->current_pattern = (pat < player->num_patterns) ? pat : 0;

    for (u32 i = 0; i < player->num_channels; i++) {
        do_fx(player, &player->voices[i]);
    }

    const u32 tick_len = tick_length_cia(player);

    if (voices != nullptr) {
        if (player->mode_dirty && player->num_channels == 8) {
            player->mode_dirty = false;
            player->mix_cia_rem = 0;
            for (u32 i = 0; i < player->num_channels; i++) {
                nuade_voice_stop(voices, i);
                player->paula[i] = (NuadePaulaChannel) { 0 };
                player->softmix[i].active = false;
                // Re-latch looping/synth voices into the newly selected backend so sustaining notes do not drop out.
                AonVoice* v = &player->voices[i];
                if (v->repeat_start != nullptr && v->repeat_length > 1 && v->ch_flag == 0) {
                    v->waveform = v->repeat_start;
                    v->waveform_offset = v->repeat_offset;
                    v->wave_len = v->repeat_length;
                    v->ch_flag = 2;
                }
            }
        }

        if (player->num_channels == 8 && !player->hq_mode) {
            const u32 total = player->mix_cia_rem + tick_len;
            u32 n_samples = total / 50u;
            player->mix_cia_rem = total % 50u;
            if (n_samples == 0) {
                n_samples = 1;
            } else if (n_samples > AON8_MIX_BUF_MAX) {
                n_samples = AON8_MIX_BUF_MAX;
            }
            for (u32 i = 0; i < 8; i++) {
                sync_softmix_voice(player, i, n_samples, voices);
            }
        } else {
            const f32 vol_scale = (player->num_channels == 8) ? 128.0f : 64.0f;
            for (u32 i = 0; i < player->num_channels; i++) {
                sync_paula_voice(player, i, voices, vol_scale);
            }
        }
    } else {
        for (u32 i = 0; i < player->num_channels; i++) {
            AonVoice* v = &player->voices[i];
            const bool skip_delay = (v->fx_com == AON_FX_EXTRA && (v->fx_dat & 0xf0u) == AON_EFX_NOTE_DELAY);
            if (!skip_delay) {
                v->ch_flag = 0;
            }
        }
    }

    return (AonTickResult) {
        .length = tick_len,
        .looped = player->looped_flag,
        .ended = player->ended_flag,
    };
}

// Query & export API

uint32_t aon_channel_count(const AonPlayer* player) {
    return player != nullptr ? player->num_channels : 0;
}

uint32_t aon_order_count(const AonPlayer* player) {
    return player != nullptr ? player->num_positions : 0;
}

uint32_t aon_pattern_count(const AonPlayer* player) {
    return player != nullptr ? player->num_patterns : 0;
}

uint32_t aon_instrument_count(const AonPlayer* player) {
    return player != nullptr ? player->num_instruments : 0;
}

int32_t aon_order_pattern(const AonPlayer* player, uint32_t order) {
    if (player == nullptr || order >= player->num_positions) {
        return -1;
    }
    const u8 pat = player->position_list[order];
    return pat < player->num_patterns ? (int32_t)pat : -1;
}

const char* aon_title(const AonPlayer* player) {
    return player != nullptr ? player->title : "";
}

const char* aon_author(const AonPlayer* player) {
    return player != nullptr ? player->author : "";
}

const char* aon_remarks(const AonPlayer* player) {
    return player != nullptr ? player->remarks : "";
}

const char* aon_instrument_name(const AonPlayer* player, uint32_t index) {
    if (player == nullptr || index >= player->num_instruments) {
        return nullptr;
    }
    return player->instruments[index].name;
}

AonPosition aon_position(const AonPlayer* player) {
    if (player == nullptr) {
        return (AonPosition) { 0 };
    }
    return (AonPosition) {
        .order = player->global.position,
        .pattern = player->global.current_pattern,
        .row = player->global.display_row,
        .tick = player->global.frame_cnt,
        .speed = player->global.speed,
        .tempo = player->global.tempo,
    };
}

AonVoiceState aon_voice_state(const AonPlayer* player, uint32_t channel) {
    if (player == nullptr || channel >= player->num_channels) {
        return (AonVoiceState) { .note = -1, .instrument = -1 };
    }
    const AonVoice* v = &player->voices[channel];
    return (AonVoiceState) {
        .note = (v->last_note > 0 && v->last_note <= 60) ? (int32_t)v->last_note - 1 : -1,
        .instrument = v->instrument_number,
        .volume = v->volume,
        .synth_vol = v->synth_vol,
        .track_vol = v->track_volume,
        .period = v->period == 0 ? 0 : clamped_period(v),
        .effect = v->fx_com,
        .effect_arg = v->fx_dat,
    };
}

AonCell aon_pattern_cell(const AonPlayer* player, uint32_t pattern, uint32_t row, uint32_t channel) {
    if (player == nullptr || pattern >= player->num_patterns || row >= AON_ROWS_PER_PATTERN
        || channel >= player->num_channels) {
        return (AonCell) { 0 };
    }
    return player->patterns[pattern].cells[row][channel];
}

bool aon_sample_pcm(const AonPlayer* player, uint32_t index, AonSamplePcm* out) {
    if (player == nullptr || out == nullptr || index >= player->num_instruments) {
        return false;
    }
    const AonInstrument* inst = &player->instruments[index];
    if (inst->type != AonInstrumentType_Sample || inst->waveform >= player->num_waveforms) {
        return false;
    }
    const i8* wf = player->waveforms[inst->waveform];
    const u32 wf_len = player->waveform_lengths[inst->waveform];
    const u64 start_bytes = (u64)inst->start_offset * 2u;
    if (wf == nullptr || start_bytes >= wf_len) {
        return false;
    }
    const u64 max_frames = (u64)wf_len - start_bytes;
    u64 frames = (u64)inst->length * 2u;
    if (frames == 0 || frames > max_frames) {
        frames = max_frames;
    }
    if (frames == 0) {
        return false;
    }

    u64 loop_start = 0;
    u64 loop_frames = 0;
    if (inst->loop_length > 0) {
        const u64 ls = (u64)inst->loop_start * 2u;
        const u64 ll = (u64)inst->loop_length * 2u;
        if (ls >= start_bytes && (ls - start_bytes) < frames) {
            loop_start = ls - start_bytes;
            loop_frames = ll;
            if (loop_frames > frames - loop_start) {
                loop_frames = frames - loop_start;
            }
        }
    }

    *out = (AonSamplePcm) {
        .name = inst->name,
        .data = wf + start_bytes,
        .frames = (u32)frames,
        .loop_start = (u32)loop_start,
        .loop_frames = (u32)loop_frames,
    };
    return true;
}
