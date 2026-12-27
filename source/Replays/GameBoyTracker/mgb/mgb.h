/* mgb - loader and software player for GameBoy Tracker (gbt_w64.exe) .mgb modules.
 *
 * Reimplements what the tracker does when you press F5: the module's text
 * instruments and patterns are compiled to the byte code of the Game Boy
 * replayer, the byte code is interpreted 60 times per second, and the sound
 * register writes drive the tracker's own (approximate) sound chip emulation.
 */
#ifndef MGB_H
#define MGB_H
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif

typedef struct mgb_module mgb_module;   /* immutable once loaded */
typedef struct mgb_player mgb_player;

/* data: the contents of a .mgb file, not needed afterwards.
 * Returns NULL if it is not a module, damaged or not supported, or if there is not
 * enough memory; a build with _DEBUG defined prints the reason to stderr. */
mgb_module *mgb_load(const void *data, size_t size);
void        mgb_free(mgb_module *m);
const char *mgb_title(const mgb_module *m);
int         mgb_version(const mgb_module *m);     /* of the file format, e.g. 0x10011 */

/* ---- instruments and waves ----
 * Strings are the bytes from the file (whatever code page the author used).
 * Everything returned here belongs to the module. */

typedef enum {              /* arg[0], arg[1], arg[2] */
    MGB_CMD_END,            /* end of the instrument */
    MGB_CMD_TRIGGER,        /* note: 0-71 = C-0..B-5, -1 = the pattern's; 1 = stop after the length */
    MGB_CMD_PAN,            /* left on, right on */
    MGB_CMD_ENVELOPE,       /* volume: 0-15, -1 = the pattern's; direction: 1 up, -1 down;
                               speed: 0 = constant, 1-7 = ticks per volume step */
    MGB_CMD_DUTY,           /* square: 0-3 = 12.5, 25, 50, 75 %; length: 0-63 */
    MGB_CMD_SWEEP,          /* square 1: speed 0-7, 0 = off; direction: 1 up, -1 down; shift 0-7 */
    MGB_CMD_WAVE,           /* wave: number of the wave to load */
    MGB_CMD_LONG_WAVE,      /* wave: number of a wave to stream; ticks to wait after 32 samples */
    MGB_CMD_WAVE_VOLUME,    /* wave: 0 = off, 1 = 25 %, 2 = 50 %, 3 = 100 % */
    MGB_CMD_NOISE,          /* noise: clock ratio 0-13; 1 = short (7 bit) noise; divider 0-7 */
    MGB_CMD_NOISE_LENGTH    /* noise: length 0-63, see the player flag MGB_NOISE_LENGTH */
} mgb_command_type;

typedef struct {
    int              line;      /* 0-based; each line lasts one tick, 1/60 s */
    mgb_command_type type;
    int              arg[3];
} mgb_command;

typedef struct {
    int                line_count;      /* 0 if the channel is not used */
    const char *const *lines;           /* the text as typed, e.g. "e:f:d:2 r:1 g" */
    int                command_count;
    const mgb_command *commands;        /* the same decoded, up to the first error */
    int                error_line;      /* 0 = ok, n = line n (1-based) is wrong, -1 = no end */
    int                needs_noise_length;  /* 1 = silent without the player flag MGB_NOISE_LENGTH */
} mgb_instrument_channel;

typedef struct {
    int         number;         /* as used in patterns, -1 = none: disabled, or just text */
    const char *name;           /* without the number, e.g. "kick" */
    const char *full_name;      /* e.g. "C:kick" */
    const char *file_name;      /* e.g. "noname.igb" */
    int         channel;        /* 0,1 square, 2 wave, 3 noise; -1 if nothing is playable */
    mgb_instrument_channel channels[4]; /* music uses one; sound effects may use several */
} mgb_instrument;

typedef struct {
    int                  number;        /* as used by instruments, -1 = none */
    const char          *name;
    const char          *full_name;
    int                  length;        /* 32, or a multiple of it for a long wave */
    const unsigned char *samples;       /* 0-15 each */
} mgb_wave;

/* index: 0 .. count-1, in file order; NULL if out of range. Many authors write
 * messages in the instrument names, so the order is worth keeping. */
int                   mgb_instrument_count(const mgb_module *m);
const mgb_instrument *mgb_instrument_info(const mgb_module *m, int index);
int                   mgb_wave_count(const mgb_module *m);
const mgb_wave       *mgb_wave_info(const mgb_module *m, int index);
/* By number, the way the tracker resolves it; NULL if there is none. */
const mgb_instrument *mgb_find_instrument(const mgb_module *m, int number);
const mgb_wave       *mgb_find_wave(const mgb_module *m, int number);

/* ---- subsongs ----
 * Taken from the order list only; patterns that are not in it are ignored.
 * Number 0 is what the tracker plays with F5. An entry whose pattern does not
 * exist stops the tracker, so what follows such an entry is another subsong. */
typedef struct {
    int    order_pos;       /* first order list entry */
    int    first_pattern;
    int    pattern_count;   /* patterns played in one pass, repeats included */
    int    ticks;           /* length of one pass in replayer ticks (60 per second) */
    unsigned int milliseconds;  /* the same, rounded up */
} mgb_subsong;

/* 0 if there is nothing to play, e.g. a module with only sound effects. */
int                mgb_subsong_count(const mgb_module *m);
const mgb_subsong *mgb_subsong_info(const mgb_module *m, int index);  /* NULL if out of range */
/* Milliseconds until the song ends or first loops; 0 if out of range. The exact
 * number of frames is ticks * mgb_frames_per_tick(). */
unsigned int       mgb_subsong_duration(const mgb_module *m, int index);

/* A new player is at the start of subsong 0. The module must outlive it.
 * rate: 8000..192000, the tracker uses 48000. Returns NULL for another rate, if
 * the module has no subsongs or if there is not enough memory. */
mgb_player *mgb_player_new(const mgb_module *m, int rate);
/* Stops what is playing and starts the given subsong from its beginning, as if
 * the player were new; also restarts the current one. Can be called at any time.
 * Returns 1, or 0 if there is no such subsong: then playback just continues. */
int         mgb_player_start(mgb_player *p, int subsong);

/* Player flags. A new player has none and plays exactly what the tracker plays.
 * MGB_NOISE_LENGTH: play noise instruments that use "l:n" (n = 0-63, sounds for
 * (64-n)/256 s) and "s:l". The tracker (V2.0) rejects them, so they are silent,
 * but songs with them exist ("Barefoot Girl" by Radix). */
#define MGB_NOISE_LENGTH 1u
/* Replaces all flags. Can be called between any two mgb_render() calls and takes
 * effect with the next note; mgb_player_start() keeps the flags. */
void        mgb_player_set_flags(mgb_player *p, unsigned flags);
/* override 1: ignore the song's panning and play channels 0 (square 1) and 2
 * (wave) only on the left, 1 (square 2) and 3 (noise) only on the right. 0, the
 * default: as in the song. Can be called between any two mgb_render() calls and takes effect at
 * once, also for sounding notes; mgb_player_start() keeps it. */
void        mgb_player_panning(mgb_player *p, int override);
void        mgb_player_free(mgb_player *p);

/* Renders interleaved stereo (L,R) float samples, centred on 0.0 (silence) and
 * within -0.9375 .. 0.9375. Returns the number of frames rendered. That is less
 * than frames only if the song reached its loop point or its end, and the next
 * call then returns 0. After a 0, mgb_playing() tells which one it was:
 *   1: the loop point; just call mgb_render() again to play on from there
 *   0: the end; every further call returns 0 until mgb_player_start()
 * The frames before the first 0 are exactly one pass of the song, whatever the
 * size of the calls. out may be NULL to skip ahead quickly without a sound. */
int         mgb_render(mgb_player *p, float *out, size_t frames);

/* Frames between two replayer ticks (rate/60 rounded up). */
int         mgb_frames_per_tick(const mgb_player *p);
/* 0 once the song has ended. */
int         mgb_playing(const mgb_player *p);
/* 1 if the last mgb_render() returned fewer frames than asked for, but not 0,
 * because the song loops; else 0. */
int         mgb_loops(const mgb_player *p);

typedef struct {
    int order;      /* position in the order list, 0-based like mgb_subsong.order_pos */
    int pattern;    /* number of the pattern at that position */
    int row;        /* row in the pattern, 0-based */
    int speed;      /* length of this row in ticks (60 per second) */
} mgb_state;

/* What the song is playing at the end of the last mgb_render(), or the start of
 * the subsong if nothing was rendered yet. Stays on the last row at the end. */
mgb_state   mgb_player_state(const mgb_player *p);

/* ---- patterns ----
 * The tracker shows a cell as "C-4 0C L37.00.00": note, instrument, then three
 * commands with their parameters. */
#define MGB_EMPTY    0xFF       /* no note, instrument or command: "...", ".." or "." */
#define MGB_NOTE_OFF 0xFE       /* silences the channel, "^^^" */

typedef struct {
    unsigned char note;         /* 0 = C-0, 1 = C#0, 12 = C-1 ... or one of the above */
    unsigned char instrument;   /* number, shown in hex, or MGB_EMPTY */
    unsigned char command[3];   /* letter, e.g. 'L', or MGB_EMPTY */
    unsigned char param[3];     /* of each command, shown in hex */
} mgb_cell;

typedef struct {
    int number;
    int row_count;
    const mgb_cell (*rows)[4];  /* rows[row][channel] */
} mgb_pattern;

/* The pattern of mgb_player_state(), whose row is the one that is playing. Has all
 * rows, also those behind a 'C' command (pattern stop), which are not played.
 * Never NULL. Valid until mgb_free(); each pattern keeps its own address, so a
 * different pointer means that another pattern has started. */
const mgb_pattern *mgb_player_current_pattern(const mgb_player *p);

#ifdef __cplusplus
}
#endif
#endif
