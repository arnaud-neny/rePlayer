/* mgb.c - see mgb.h. Behaviour reverse engineered from gbt_w64.exe (V2.0,
 * 64 bit) and checked bit for bit against its code. Quirks marked "sic" are
 * the tracker's own and are kept on purpose. */
#include "mgb.h"
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#ifdef _DEBUG
#include <stdio.h>
#endif

typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;

enum { CH = 4, MAX_ID = 256, ORDER_MAX = 256, OFF_INST = 0, ROW_BYTES = CH * 8 };

/* ------------------------------------------------------------------ */
/* growable byte buffer                                                */

typedef struct { u8 *p; size_t n, cap; int oom; } Buf;

static void put(Buf *b, int v) {
    if (b->n == b->cap) {
        size_t cap = b->cap ? b->cap * 2 : 64;
        u8 *p = realloc(b->p, cap);
        if (!p) { b->oom = 1; return; }
        b->p = p; b->cap = cap;
    }
    b->p[b->n++] = (u8)v;
}

/* ------------------------------------------------------------------ */
/* module                                                              */

typedef struct {
    int id;
    char *data; u32 len;            /* hex digits */
    char *name; u8 *samples;
    mgb_wave info;
} Wave;

typedef struct {
    char *name, *file;
    int nlines[CH];
    char **lines[CH];
    Buf commands[CH];               /* mgb_command */
    mgb_instrument info;
} Inst;

struct mgb_module {
    char *title;
    Inst *insts; int ninst;
    Wave *waves; int nwave;
    Buf pattern[MAX_ID];            /* compiled, p == NULL if absent */
    Buf rows[MAX_ID];               /* u32 per row: its first tick; then one for the end */
    mgb_pattern cells[MAX_ID];      /* as in the file; rows is allocated */
    /* Compiled instruments, [][0] = "off", [][n+1] = instrument n. inst[0] is what
     * the tracker accepts, inst[1] is with MGB_NOISE_LENGTH. */
    Buf inst[2][MAX_ID + 1];
    Buf last;                       /* pseudo pattern: loop or stop */
    int last_id;
    int order[ORDER_MAX];           /* pattern ids, -1 = none */
    int order_len, order_loop;      /* entries without the X; X target or -1 */
    mgb_subsong sub[ORDER_MAX];
    int nsub;
    int ver;                        /* format version from the file */
};

/* C-0 to B-5, then two values for notes that are too high. The tracker does not
 * check the range and reads the variables behind its table: C-6, which occurs in
 * real songs, takes the default pattern speed (5 until one is edited) and so
 * plays as a very low tone; C#6 takes the default row count. Notes above that
 * are not reproduced. */
static const u16 note_freq[74] = {
    0x020,0x091,0x0FC,0x160,0x1C0,0x219,0x26E,0x2BE,0x30A,0x351,0x394,0x3D4,
    0x410,0x448,0x47E,0x4B0,0x4E0,0x50D,0x537,0x55F,0x585,0x5A8,0x5CA,0x5EA,
    0x608,0x624,0x63F,0x658,0x670,0x686,0x69C,0x6B0,0x6C2,0x6D4,0x6E5,0x6F5,
    0x704,0x712,0x71F,0x72C,0x738,0x743,0x74E,0x758,0x761,0x76A,0x773,0x77A,
    0x782,0x789,0x790,0x796,0x79C,0x7A2,0x7A7,0x7AC,0x7B1,0x7B5,0x7B9,0x7BD,
    0x7C1,0x7C5,0x7C8,0x7CB,0x7CE,0x7D1,0x7D3,0x7D6,0x7D8,0x7DB,0x7DD,0x7DF,
    0x005,0x040 };

/* ------------------------------------------------------------------ */
/* file reader                                                         */

typedef struct {
    const u8 *d; size_t n, pos;
    u32 key;
    const char *error;
} Reader;

static u32 rd32(Reader *r) {
    if (r->n - r->pos < 4) { r->error = "unexpected end of file"; return 0; }
    const u8 *p = r->d + r->pos;
    r->pos += 4;
    return p[0] | p[1] << 8 | p[2] << 16 | (u32)p[3] << 24;
}

/* Length prefixed string, obfuscated by mode 1-4 with the running key.
 * Always returns a NUL terminated buffer, or NULL with r->error set. */
static char *rdstr(Reader *r, int mode, u32 *plen) {
    static const u32 add[5] = { 0, 0xA8C7A6C7, 0xEBD876CC, 0xD5BFB20C, 0xD5BFB20C };
    u32 len = rd32(r);
    if (plen) *plen = 0;
    if (r->error) return NULL;
    if (len > r->n - r->pos) { r->error = "truncated string"; return NULL; }
    char *s = calloc((size_t)len + 16, 1);     /* padding: see compile_command */
    if (!s) { r->error = "out of memory"; return NULL; }
    memcpy(s, r->d + r->pos, len);
    r->pos += len;
    if (mode)
        for (u32 i = 0; i < len; i++) {
            s[i] ^= (u8)(r->key ^ i);
            r->key = (mode == 4 ? r->key << 1 | r->key >> 31 : r->key << 1) ^ (i + add[mode]);
        }
    if (plen) *plen = len;
    return s;
}

static void skipstr(Reader *r, int mode) { free(rdstr(r, mode, NULL)); }

static void magic(Reader *r, int mode, const char *want) {
    char *s = rdstr(r, mode, NULL);
    if (s && strcmp(s, want) != 0) r->error = "bad signature";
    free(s);
}

static int hexval(int c) {
    if (c >= 'A' && c <= 'Z') c += 32;
    return c - '0' < 10 ? c - '0' : c - 0x57;
}

/* Names look like "5:foo" or "1F:foo"; anything else means "disabled". */
static int name_id(const char *s) {
    size_t n = strlen(s);
    int id = -1;
    if (n >= 2 && s[1] == ':') id = hexval(s[0]);
    else if (n >= 3 && s[2] == ':') id = hexval(s[0]) << 4 | hexval(s[1]);
    return id >= 0 && id < MAX_ID ? id : -1;
}

static const char *plain_name(const char *s) {
    return name_id(s) < 0 ? s : strchr(s, ':') + 1;
}

/* ------------------------------------------------------------------ */
/* byte code                                                           */

/* The byte codes below follow the command tables of the driver,
 * tracker/player/soundsys.asm (MUSIC_CMD_x, MUSIC_FX_x, MUSIC_INSTCMD_x). Its
 * optional commands that the tracker does not use are left out: SETPANNING,
 * DUALNOTE_ON, SETMASTERVOLUME and LP. That shifts the numbers after them. */

/* pattern byte code */
enum {
    MUS_END_FRAME,          /* wait n ticks */
    MUS_PLAY_INST_NOTE,     /* note, then instrument * 4 + channel */
    MUS_PLAY_INST,          /* the same without a note */
    MUS_SET_VOLUME,         /* V0x */
    MUS_VIBRATO_ON,         /* H0y */
    MUS_EFFECT_OFF,         /* O00 */
    MUS_SYNC_FLAG,          /* Zxx: a value for the game, ignored here */
    MUS_END_PATTERN,
    MUS_GOTO_ORDER,         /* relative jump in the order list */
    MUS_END_SONG,
    MUS_SET_SPEED,          /* ticks per row */
    MUS_END_FRAME_1X,       /* wait 1 to 4 rows */
    MUS_END_FRAME_2X,
    MUS_END_FRAME_3X,
    MUS_END_FRAME_4X,
    MUS_PITCH_UP_ON,        /* Fxy */
    MUS_PITCH_DOWN_ON,      /* Exy */
    MUS_ARPEGGIO_ON,        /* Lxy */
    MUS_SET_PULSE           /* P0x, and V3x on the wave channel */
};

/* instrument byte code */
enum {
    INS_END_FRAME,          /* wait n ticks */
    INS_START,              /* trigger with the pattern's note */
    INS_END,
    INS_ENVELOPE,           /* with the pattern's volume */
    INS_START_FREQ,         /* trigger with its own note */
    INS_ENVELOPE_VOL,       /* with its own volume; wave channel: volume */
    INS_START_ENV_VOL_FREQ, /* both of the above */
    INS_PAN_MID,
    INS_PAN_RIGHT,
    INS_PAN_LEFT,
    INS_DUTY_WAVE_NOISE,    /* depends on the channel: duty, wave data, noise type */
    INS_SWEEP_LENGTH        /* square 1: sweep; wave, noise: length */
};

/* "wait": low byte, then one 256 frame wait (00 00) for each high unit.
 * MUS_END_FRAME and INS_END_FRAME are the same code. */
static void put_wait(Buf *b, int w) {
    put(b, MUS_END_FRAME); put(b, w);
    for (int hi = w >> 8; hi > 0; hi--) { put(b, MUS_END_FRAME); put(b, 0); }
}

/* ------------------------------------------------------------------ */
/* pattern compiler                                                    */

static void put_tick(Buf *b, u32 tick) {
    const u8 *p = (const u8 *)&tick;
    for (size_t i = 0; i < sizeof tick; i++) put(b, p[i]);
}

/* How long the replayer really waits: it counts in 8 bits, and 0 is 256 ticks. */
static u32 real_wait(int w, int in_rows) {
    if (in_rows) return w & 0xFF ? w & 0xFF : 256;      /* MUS_END_FRAME_1X..4X */
    return w & 0xFF ? (u32)w : (u32)w + 256;            /* put_wait */
}

/* Adds the end of a wait, before which all rows of the last wait must start. */
static void put_wait_end(Buf *b, u32 tick) {
    u32 *t = (u32 *)b->p;
    for (size_t i = b->n / sizeof *t; i-- > 0 && t[i] > tick; ) t[i] = tick;
    put_tick(b, tick);
}

/* Also lists in ticks when each row starts. Returns 0, or the offending effect letter. */
static int compile_pattern(Buf *b, Buf *ticks, const u8 *data, int rows, int speed) {
    int w = 0;
    u32 tick = 0, wait_start = 0;
    put(b, MUS_SET_SPEED); put(b, speed);
    for (int r = 0; r < rows; r++) {
        const u8 *row = data + r * ROW_BYTES;
        int stop = 0, used = 0;
        for (int c = 0; c < CH; c++) {
            const u8 *q = row + c * 8;
            if (q[0] != 0xFF || q[1] != 0xFF) used = 1;
            for (int k = 2; k < 5; k++) {
                if (q[k] != 0xFF) used = 1;
                if (q[k] == 'C') stop = 1;
            }
        }
        if (stop) break;
        if (!used) { put_tick(ticks, tick); w += speed; tick += (u32)speed; continue; }
        if (w) {
            if (w == speed) put(b, MUS_END_FRAME_1X);
            else if (w == speed * 2) put(b, MUS_END_FRAME_2X);
            else if (w == speed * 3) put(b, MUS_END_FRAME_3X);
            else if (w == speed * 4) put(b, MUS_END_FRAME_4X);
            else put_wait(b, w);
            wait_start += real_wait(w, w == speed || w == speed * 2 || w == speed * 3 || w == speed * 4);
        }
        put_wait_end(ticks, tick = wait_start);
        int next = speed;
        for (int c = 0; c < CH; c++) {
            const u8 *q = row + c * 8;
            for (int k = 0; k < 3; k++) {
                int p = q[5 + k], hi = (p << 4 & 0xFF) | c, slide = hi | (p & 0x30) >> 2;
                switch (q[2 + k]) {
                case 'L': put(b, MUS_ARPEGGIO_ON); put(b, p); put(b, c); break;
                case 'E': put(b, MUS_PITCH_DOWN_ON); put(b, slide); break;
                case 'F': put(b, MUS_PITCH_UP_ON); put(b, slide); break;
                case 'H': put(b, MUS_VIBRATO_ON); put(b, hi); break;
                case 'P': put(b, MUS_SET_PULSE); put(b, (p << 6 & 0xFF) | c); break;
                case 'V':
                    if (p >> 4 == 0) { put(b, MUS_SET_VOLUME); put(b, hi); }
                    else if (p >> 4 == 3) {
                        static const u8 vol3[4] = { 0x00, 0x60, 0x40, 0x20 };
                        put(b, MUS_SET_PULSE); put(b, vol3[p & 3] | c);
                    } else return 'V';
                    break;
                case 'A': case 'O': case 'Z': case 0xFF: break;
                default: return q[2 + k];
                }
            }
            int note = q[0], inst = q[1];
            if (note == 0xFE) { put(b, MUS_PLAY_INST); put(b, c); }
            else if (inst != 0xFF) {
                if (c == 3 || note == 0xFF) put(b, MUS_PLAY_INST);
                else { put(b, MUS_PLAY_INST_NOTE); put(b, note); }
                put(b, inst * 4 + 4 + c);
            }
            for (int k = 0; k < 3; k++) {
                int p = q[5 + k];
                switch (q[2 + k]) {
                case 'A': next = p; break;
                case 'O': put(b, MUS_EFFECT_OFF); put(b, c); break;
                case 'Z': put(b, MUS_SYNC_FLAG); put(b, p); break;
                }
            }
        }
        w = next;
        tick += (u32)next;
    }
    if (w > 1) put_wait(b, w - 1);
    put_wait_end(ticks, wait_start + (w > 1 ? real_wait(w - 1, 0) : 0) + 1);
    put(b, MUS_END_PATTERN);
    return 0;
}

/* ------------------------------------------------------------------ */
/* instrument compiler                                                 */

/* control characters to blanks, trim, collapse blanks, lower case */
static void clean_line(char *s) {
    char *o = s;
    for (const char *p = s; *p; p++) {
        int c = (signed char)*p <= 0x1F ? ' ' : *p;
        if (c == ' ' && (o == s || o[-1] == ' ')) continue;
        *o++ = (char)(c >= 'A' && c <= 'Z' ? c + 32 : c);
    }
    if (o > s && o[-1] == ' ') o--;
    *o = 0;
}

/* "c4", "f#2" -> index in note_freq, or -1. "e#" and "b#" are errors here; the
 * tracker reads uninitialised memory for them. */
static int parse_note(const char *t, int only_c) {
    static const char names[] = "c d ef g a b";
    int oct = t[1] == '#' ? t[2] : t[1];
    const char *q = t[0] && t[0] != ' ' ? strchr(names, t[0]) : NULL;
    if (oct < '0' || oct > '5' || !q) return -1;
    int n = (int)(q - names);
    if (t[1] == '#') {
        if (t[0] == 'e' || t[0] == 'b') return -1;
        n++;
    }
    if (only_c && t[0] != 'c') return -1;
    return n + 12 * (oct - '0');
}

static int wave_digit(int c) {
    return c - '0' >= 10 ? c - 'a' : c - '0';   /* sic: 'a' is 0, not 10 */
}

/* 0-9, then either A-F or the characters after '9' (":" is 10) */
static int nibble(int c) { return (c <= 0x40 ? c - '0' : c >= 'a' ? c - 0x57 : c - 0x37) & 15; }

static const Wave *find_wave(const Wave *w, int n, int id) {
    for (int i = 0; i < n; i++) if (w[i].id == id && w[i].data) return &w[i];
    return NULL;
}

static void put_wave(Buf *b, const Wave *w, u32 ofs) {
    for (int i = 0; i < 32; i += 2)
        put(b, nibble(w->data[ofs + i]) << 4 | nibble(w->data[ofs + i + 1]));
}

static int put_go(Buf *b, int note, int bits) {
    if (note < 0) return 0;
    put(b, INS_START_FREQ); put(b, note_freq[note]); put(b, bits | note_freq[note] >> 8);
    return 1;
}

static void set(mgb_command *o, mgb_command_type type, int a, int b, int c) {
    o->type = type;
    o->arg[0] = a; o->arg[1] = b; o->arg[2] = c;
}

/* Compiles the command at t. Only the first letter counts and parameters sit at
 * fixed offsets, as in the tracker; lines are padded so t[7] is readable. n = number of
 * ':' in it; *o is the decoded command. Returns 1 ok, 2 ok and "end" was seen, 0 error. */
static int compile_command(Buf *b, int ch, const char *t, int n, const Wave *w, int nw,
                           int noise_length, mgb_command *o) {
    int up, noise_len = ch == 3 && noise_length;
    switch (t[0]) {
    case 'e':
        if (n == 0) { put(b, INS_END); set(o, MGB_CMD_END, 0, 0, 0); return 2; }
        if (ch == 2) return 0;
        if (n == 2) {
            up = t[2] == 'u' ? 8 : 0;
            put(b, INS_ENVELOPE); put(b, up | (t[4] & 7));
            set(o, MGB_CMD_ENVELOPE, -1, up ? 1 : -1, t[4] & 7);
            return 1;
        }
        if (n == 3) {
            int v = t[2] > 0x60 ? t[2] - 0x57 : t[2];
            up = t[4] == 'u' ? 8 : 0;
            put(b, INS_ENVELOPE_VOL); put(b, (v << 4 & 0xF0) | up | (t[6] & 7));
            set(o, MGB_CMD_ENVELOPE, v & 15, up ? 1 : -1, t[6] & 7);
            return 1;
        }
        return 0;
    case 'g':
        if (n == 0) { put(b, INS_START); put(b, 0x80); set(o, MGB_CMD_TRIGGER, -1, 0, 0); return 1; }
        if (n != 1 || ch == 3) return 0;
        set(o, MGB_CMD_TRIGGER, parse_note(t + 2, ch != 0), 0, 0);
        return put_go(b, o->arg[0], 0x80);   /* sic: channels 2 and 3 only take C */
    case 'p':
        if (n == 1) {
            if (t[2] != 'm' && t[2] != 'r' && t[2] != 'l') return 0;
            put(b, t[2] == 'm' ? INS_PAN_MID : t[2] == 'r' ? INS_PAN_RIGHT : INS_PAN_LEFT);
            set(o, MGB_CMD_PAN, t[2] != 'r', t[2] != 'l', 0);
            return 1;
        }
        if (n == 3 && ch == 3) {
            const char *q = strchr(t + 2, ':');
            int r = atoi(t + 2), d = atoi(q + 3);
            if (r < 0 || r > 13 || d < 0 || d > 7 || (q[1] != '0' && q[1] != '1')) return 0;
            put(b, INS_DUTY_WAVE_NOISE); put(b, r << 4 | (q[1] == '1' ? 8 : 0) | d);
            set(o, MGB_CMD_NOISE, r, q[1] == '1', d);
            return 1;
        }
        return 0;
    case 's':
        if (n == 1) {
            if (t[2] != 'c' && !(noise_len && t[2] == 'l')) return 0;
            put(b, INS_START); put(b, t[2] == 'l' ? 0xC0 : 0x80);
            set(o, MGB_CMD_TRIGGER, -1, t[2] == 'l', 0);
            return 1;
        }
        if (n != 2 || ch == 3 || (t[2] != 'c' && t[2] != 'l')) return 0;
        set(o, MGB_CMD_TRIGGER, parse_note(t + 4, 0), t[2] == 'l', 0);
        return put_go(b, o->arg[0], t[2] == 'l' ? 0xC0 : 0x80);
    case 'f':
        if (ch > 1 || n != 3 || (t[4] != 'u' && t[4] != 'd')) return 0;
        put(b, INS_SWEEP_LENGTH); put(b, (t[2] - '0') << 4 | (t[6] - '0') | (t[4] == 'd' ? 8 : 0));
        up = b->p ? b->p[b->n - 1] : 0;          /* what the chip gets, also for odd digits */
        set(o, MGB_CMD_SWEEP, up >> 4 & 7, up & 8 ? -1 : 1, up & 7);
        return 1;
    case 'l': case 'r': {
        if (noise_len && t[0] == 'l' && n == 1) {
            int v = atoi(t + 2);
            if (v < 0 || v > 63) return 0;
            put(b, INS_SWEEP_LENGTH); put(b, v);        /* FF20 */
            set(o, MGB_CMD_NOISE_LENGTH, v, 0, 0);
            return 1;
        }
        if (ch > 1 || n < 1 || n > 2) return 0;
        int len = n == 2 ? atoi(t + 4) : 0;
        if (t[2] < '0' || t[2] > '3' || len < 0 || len > 63) return 0;
        put(b, INS_DUTY_WAVE_NOISE); put(b, (t[2] - '0') << 6 | len);
        set(o, MGB_CMD_DUTY, t[2] - '0', len, 0);
        return 1;
    }
    case 'v': {
        static const u8 vol3[4] = { 0x00, 0x60, 0x40, 0x20 };
        int v = atoi(t + 2);
        if (ch != 2 || n != 1 || v < 0 || v > 3) return 0;
        put(b, INS_ENVELOPE_VOL); put(b, vol3[v]);
        set(o, MGB_CMD_WAVE_VOLUME, v, 0, 0);
        return 1;
    }
    case 'w': {
        if (ch != 2 || n != 1) return 0;
        int id = wave_digit(t[2]);
        if (t[3] != ' ') id = id * 16 + wave_digit(t[3]);  /* sic: needs a blank after 1 digit */
        const Wave *q = find_wave(w, nw, id);
        if (!q || q->len != 32) return 0;
        put(b, INS_DUTY_WAVE_NOISE); put(b, id); put_wave(b, q, 0);
        set(o, MGB_CMD_WAVE, id, 0, 0);
        return 1;
    }
    case 'x': {
        if (ch != 2 || n != 2) return 0;
        int id = wave_digit(t[2]), one = t[3] == ':';
        if (!one) id = id * 16 + wave_digit(t[3]);
        int pause = atoi(t + (one ? 4 : 5));
        const Wave *q = find_wave(w, nw, id);
        if (!q || q->len % 32) return 0;
        set(o, MGB_CMD_LONG_WAVE, id, pause, 0);
        for (u32 ofs = 0; ofs < q->len; ofs += 32) {
            put(b, INS_DUTY_WAVE_NOISE); put(b, 0xFF); put_wave(b, q, ofs);
            put(b, INS_START); put(b, 0x80);
            put(b, INS_END_FRAME); put(b, pause + 1);
        }
        return 1;
    }
    }
    return 0;
}

/* Returns 0 if ok, else the 1-based line of the error, or -1 for "no end".
 * Changes the text of the lines. commands collects mgb_command structs. */
static int compile_channel(Buf *b, int ch, char **lines, int nlines,
                           const Wave *w, int nw, int noise_length, Buf *commands) {
    int last = 0, end = 0;
    for (int i = 0; i < nlines; i++) {
        clean_line(lines[i]);
        if (!lines[i][0]) continue;
        if (i != last) put_wait(b, i - last);
        last = i;
        for (const char *s = lines[i]; *s; ) {
            size_t len = strcspn(s, " ");
            int n = 0;
            for (size_t k = 0; k < len; k++) n += s[k] == ':';
            mgb_command o = { i, MGB_CMD_END, { 0, 0, 0 } };
            int ok = compile_command(b, ch, s, n, w, nw, noise_length, &o);
            if (!ok) return i + 1;
            for (size_t k = 0; k < sizeof o; k++) put(commands, ((u8 *)&o)[k]);
            if (ok == 2) end = 1;
            s += len;
            if (*s) s++;
        }
    }
    if (!end) return -1;
    put(b, INS_END);
    return 0;
}

/* ------------------------------------------------------------------ */
/* order list: "0,1,1,2,X1"                                            */

static void build_order(mgb_module *m, const char *s, int last_id) {
    int len = (int)strlen(s), n = 0, i = 0, loop = -1;
    for (int k = 0; k < ORDER_MAX; k++) m->order[k] = -1;
    while (i < len && n < ORDER_MAX - 1) {
        m->order[n++] = atoi(s + i);
        while (i < len && s[i] != ',') i++;
        i++;
    }
    for (int k = len - 1; k > 0 && loop < 0; k--)
        if (s[k] == 'X' || s[k] == 'x') loop = atoi(s + k + 1);
    m->last_id = last_id;
    m->order[n] = last_id;
    m->order_len = n;
    m->order_loop = loop;
    if (loop < 0) {
        put(&m->last, MUS_END_SONG);
    } else {
        int ofs;
        n--;
        m->order_len = n;
        m->order[n] = last_id;      /* replaces the X entry */
        ofs = (loop - n - 1) * 2;
        put(&m->last, MUS_GOTO_ORDER); put(&m->last, ofs); put(&m->last, ofs >> 8);
        put(&m->last, MUS_END_PATTERN);
    }
}

static void find_subsongs(mgb_module *m);    /* after the replayer, which it uses */

/* ------------------------------------------------------------------ */
/* loader                                                              */

/* Debug builds say why a module or a part of it is rejected. */
#ifdef _DEBUG
#define message(...) ((void)fprintf(stderr, __VA_ARGS__), (void)fputc('\n', stderr))
#else
#define message(...) ((void)0)
#endif

static void free_inst(Inst *in) {
    free(in->name);
    free(in->file);
    for (int c = 0; c < CH; c++) {
        free(in->commands[c].p);
        for (int k = 0; in->lines[c] && k < in->nlines[c]; k++) free(in->lines[c][k]);
        free(in->lines[c]);
    }
}

static void read_inst(Reader *r, Inst *in) {
    if (rd32(r) != 0x10001 && !r->error) r->error = "instrument expected";
    u32 ver = rd32(r);
    if (r->error) return;
    if (ver == 0x10011) magic(r, 0, "GameBoy Instrument");
    else { r->key = rd32(r); skipstr(r, 1); }
    r->key = rd32(r);
    in->file = rdstr(r, 1, NULL);
    in->name = rdstr(r, 1, NULL);
    if (!r->error && ver >= 0x20000) rd32(r);
    u32 nch = rd32(r);
    for (u32 c = 0; c < nch && !r->error; c++) {
        u32 nl = rd32(r);
        if (r->error) return;
        if (nl > (r->n - r->pos) / 4) { r->error = "bad line count"; return; }
        if (c < CH) {
            in->lines[c] = calloc(nl ? nl : 1, sizeof(char *));
            if (!in->lines[c]) { r->error = "out of memory"; return; }
            in->nlines[c] = (int)nl;
        }
        for (u32 k = 0; k < nl && !r->error; k++) {
            char *s = rdstr(r, 1, NULL);
            if (c < CH) in->lines[c][k] = s; else free(s);
        }
    }
}

static void read_pattern(Reader *r, mgb_module *m) {
    if (rd32(r) != 0x10002 && !r->error) r->error = "pattern expected";
    u32 ver = rd32(r);
    if (r->error) return;
    if (ver > 0x10001) { r->key = rd32(r); magic(r, 2, "GameBoy Music Pattern"); }
    else magic(r, 0, "GameBoy Music Pattern");
    r->key = rd32(r);
    if (r->error) return;
    int id = ver > 0x10000 ? (int)rd32(r) : -1;
    int speed = (int)rd32(r);
    u32 len = 0;
    if (!r->error && (speed < 0 || speed > 0xFFFF)) r->error = "bad pattern speed";
    if (ver > 0x10001) r->key = rd32(r);
    char *data = r->error ? NULL : rdstr(r, ver > 0x10001 ? 4 : 3, &len);
    if (!data) return;
    if (id >= 0 && id < MAX_ID) {
        Buf *b = &m->pattern[id], *ticks = &m->rows[id];
        b->n = ticks->n = 0;                           /* last one with this id wins */
        int bad = compile_pattern(b, ticks, (u8 *)data, (int)(len / ROW_BYTES), speed);
        if (bad) {
            message("pattern %d: bad effect '%c'", id, bad);
            free(b->p);
            memset(b, 0, sizeof *b);
        }
        if (b->oom || ticks->oom) r->error = "out of memory";
        mgb_pattern *info = &m->cells[id];
        free((void *)info->rows);
        info->number = id;
        info->row_count = (int)(len / ROW_BYTES);
        info->rows = (const mgb_cell (*)[CH])data;      /* the same 8 bytes per cell */
    } else free(data);
}

static void read_wave(Reader *r, Wave *w) {
    if (rd32(r) != 0x10003 && !r->error) r->error = "wave expected";
    u32 ver = rd32(r);
    if (r->error) return;
    if (ver == 0x10010) skipstr(r, 0);
    else { r->key = rd32(r); skipstr(r, 2); }
    r->key = rd32(r);
    w->name = rdstr(r, 1, NULL);
    if (!r->error) w->data = rdstr(r, 1, &w->len);
    if (r->error) return;
    w->id = name_id(w->name);
    w->samples = malloc(w->len + 1);
    if (!w->samples) { r->error = "out of memory"; return; }
    for (u32 i = 0; i < w->len; i++) w->samples[i] = (u8)nibble(w->data[i]);
    w->info.number = w->id;
    w->info.full_name = w->name;
    w->info.name = plain_name(w->name);
    w->info.length = (int)w->len;
    w->info.samples = w->samples;
}

/* compile_channel for a channel of an instrument, whose lines stay as typed. */
static int compile_lines(Reader *r, const mgb_module *m, const Inst *in, int c, int noise_length,
                         Buf *b, Buf *commands) {
    int n = in->nlines[c], bad = 0;
    char **copy = calloc((size_t)n, sizeof *copy);
    if (!copy) { r->error = "out of memory"; return 0; }
    for (int k = 0; k < n; k++) {
        size_t len = strlen(in->lines[c][k]);
        copy[k] = calloc(len + 16, 1);
        if (copy[k]) memcpy(copy[k], in->lines[c][k], len); else r->error = "out of memory";
    }
    if (!r->error) bad = compile_channel(b, c, copy, n, m->waves, m->nwave, noise_length, commands);
    if (b->oom || commands->oom) r->error = "out of memory";
    for (int k = 0; k < n; k++) free(copy[k]);
    free(copy);
    return bad;
}

/* Compiles all channels of an instrument and fills in what the API shows. */
static void compile_inst(Reader *r, mgb_module *m, Inst *in) {
    mgb_instrument *info = &in->info;
    int id = name_id(in->name), tracker_channel = -1;
    info->number = id;
    info->full_name = in->name;
    info->name = plain_name(in->name);
    info->file_name = in->file;
    info->channel = -1;
    for (int k = 0; k < 2 && id >= 0; k++) m->inst[k][id + 1].n = 0;    /* the last one with this number wins */
    for (int c = 0; c < CH; c++) {
        mgb_instrument_channel *ic = &info->channels[c];
        Buf code[2] = { { 0 } }, unused = { 0 };
        int bad[2];
        if (!in->nlines[c]) continue;
        bad[0] = compile_lines(r, m, in, c, 0, &code[0], &unused);
        bad[1] = compile_lines(r, m, in, c, 1, &code[1], &in->commands[c]);
        free(unused.p);
        ic->line_count = in->nlines[c];
        ic->lines = (const char *const *)in->lines[c];
        ic->commands = (const mgb_command *)in->commands[c].p;
        ic->command_count = (int)(in->commands[c].n / sizeof(mgb_command));
        ic->error_line = bad[1];
        ic->needs_noise_length = bad[0] && !bad[1];
        /* A music instrument uses one channel; if several are filled in the
         * last one that compiles is the one that is played. */
        if (!bad[0]) tracker_channel = c;
        if (!bad[1]) info->channel = c;
        for (int k = 0; k < 2; k++) {
            if (!r->error && !bad[k] && id >= 0) {
                free(m->inst[k][id + 1].p);
                m->inst[k][id + 1] = code[k];
            } else free(code[k].p);
        }
        if (r->error) return;
        if (id < 0 || !bad[0]) continue;
        if (ic->needs_noise_length)
            message("instrument \"%s\" channel %d: note length, silent without MGB_NOISE_LENGTH", in->name, c + 1);
        else if (bad[1] < 0)
            message("instrument \"%s\" channel %d: no end command", in->name, c + 1);
        else
            message("instrument \"%s\" channel %d: error on line %d", in->name, c + 1, bad[1]);
    }
    if (tracker_channel >= 0) info->channel = tracker_channel;
}

mgb_module *mgb_load(const void *data, size_t size) {
    Reader rd = { data, size, 0, 0, NULL }, *r = &rd;
    mgb_module *m = calloc(1, sizeof *m);
    char *order = NULL;
    u32 np = 0, ni = 0, nw = 0;
    if (!m) { message("out of memory"); return NULL; }

    if (rd32(r) != 0x10000) r->error = "not a .mgb module";
    u32 ver = r->error ? 0 : rd32(r);
    m->ver = (int)ver;
    if (!r->error) magic(r, 0, "GameBoy Music Module");
    if (!r->error && ver >= 0x20000) r->error = "unsupported module version (2.x)";
    if (!r->error) r->key = rd32(r);
    if (!r->error) m->title = rdstr(r, 1, NULL);
    if (!r->error) skipstr(r, 1);
    if (!r->error && ver > 0x10010) skipstr(r, 1);
    if (!r->error) skipstr(r, 0);                 /* message */
    if (!r->error) skipstr(r, 1);
    if (!r->error) order = rdstr(r, 1, NULL);
    for (int i = 0; i < 3 && !r->error; i++) skipstr(r, 1);
    if (!r->error) np = rd32(r);
    if (!r->error) ni = rd32(r);
    if (!r->error) nw = rd32(r);
    if (!r->error && (np > size / 8 || ni > size / 8 || nw > size / 8)) r->error = "bad object count";
    if (!r->error) {
        m->insts = calloc(ni + 1, sizeof *m->insts);
        m->waves = calloc(nw + 1, sizeof *m->waves);
        if (!m->insts || !m->waves) r->error = "out of memory";
        else { m->ninst = (int)ni; m->nwave = (int)nw; }
    }
    for (u32 i = 0; i < np && !r->error; i++) read_pattern(r, m);
    for (u32 i = 0; i < ni && !r->error; i++) read_inst(r, &m->insts[i]);
    for (u32 i = 0; i < nw && !r->error; i++) read_wave(r, &m->waves[i]);

    if (!r->error) {
        static const u8 off[] = { INS_ENVELOPE_VOL, 0x00, INS_START, 0x80, INS_END };
        int last_id = 0;
        for (int k = 0; k < 2; k++)
            for (size_t i = 0; i < sizeof off; i++) put(&m->inst[k][OFF_INST], off[i]);
        for (u32 i = 0; i < ni && !r->error; i++)
            compile_inst(r, m, &m->insts[i]);
        for (int i = 0; i < MAX_ID; i++) if (m->pattern[i].p) last_id = i + 1;
        build_order(m, order, last_id);
        find_subsongs(m);
        if (m->last.oom || m->inst[0][OFF_INST].oom || m->inst[1][OFF_INST].oom) r->error = "out of memory";
    }
    free(order);
    if (r->error) {
        message("%s (at byte %zu)", r->error, r->pos);
        mgb_free(m);
        return NULL;
    }
    return m;
}

void mgb_free(mgb_module *m) {
    if (!m) return;
    for (int i = 0; i < MAX_ID; i++) { free(m->pattern[i].p); free(m->rows[i].p); free((void *)m->cells[i].rows); }
    for (int i = 0; i <= MAX_ID; i++) { free(m->inst[0][i].p); free(m->inst[1][i].p); }
    for (int i = 0; i < m->ninst; i++) free_inst(&m->insts[i]);
    for (int i = 0; i < m->nwave; i++) {
        free(m->waves[i].name); free(m->waves[i].data); free(m->waves[i].samples);
    }
    free(m->insts);
    free(m->waves);
    free(m->last.p);
    free(m->title);
    free(m);
}

const char *mgb_title(const mgb_module *m) { return m->title; }

int mgb_version(const mgb_module *m) { return m->ver; }

int mgb_instrument_count(const mgb_module *m) { return m->ninst; }
int mgb_wave_count(const mgb_module *m) { return m->nwave; }

const mgb_instrument *mgb_instrument_info(const mgb_module *m, int index) {
    return index >= 0 && index < m->ninst ? &m->insts[index].info : NULL;
}

const mgb_wave *mgb_wave_info(const mgb_module *m, int index) {
    return index >= 0 && index < m->nwave ? &m->waves[index].info : NULL;
}

const mgb_instrument *mgb_find_instrument(const mgb_module *m, int number) {
    if (number < 0) return NULL;
    for (int i = m->ninst - 1; i >= 0; i--)
        if (m->insts[i].info.number == number) return &m->insts[i].info;
    return NULL;
}

const mgb_wave *mgb_find_wave(const mgb_module *m, int number) {
    const Wave *w = number < 0 ? NULL : find_wave(m->waves, m->nwave, number);
    return w ? &w->info : NULL;
}

/* ------------------------------------------------------------------ */
/* sound chip                                                          */

enum { OS_SHIFT = 3, OVERSAMPLE = 1 << OS_SHIFT };  /* noise channel only */

typedef struct {
    int rate;
    u8 reg[0x30];                   /* FF10..FF3F */
    int vol[CH], env_dir[CH], env_cnt[CH], env_period[CH];
    int pan[2][CH], master[2], amp[2][CH];  /* [0] left, [1] right */
    int pan_override;               /* 1: channels 0,2 left and 1,3 right, whatever pan says */
    int enable[CH], length[CH];     /* length -1: endless */
    float step[2][2];               /* square: length of both halves, in samples */
    float step3, step4;
    float acc[CH];
    u32 ctr[3];
    int sw_period, sw_cnt, sw_shift, sw_dir, sw_freq;
    int lfsr, feedback, noise_out, noise_sum;
    int wave[32];
    int dirty;
} Chip;

static void update_amp(Chip *c, int i) {
    for (int s = 0; s < 2; s++) {
        int pan = c->pan_override ? s == (i & 1) : c->pan[s][i];
        int a = pan * c->vol[i] * c->master[s] / 7;
        c->amp[s][i] = i == 2 ? a : a * 2;
    }
}

static void set_duty(Chip *c, int i, double clock) {
    static const float duty[4][2] = { { 1, 7 }, { 2, 6 }, { 4, 4 }, { 6, 2 } };
    float period = (float)((double)c->rate / clock);
    const float *d = duty[c->reg[i ? 6 : 1] >> 6];
    c->step[i][0] = d[0] * period * 0.125f;
    c->step[i][1] = d[1] * period * 0.125f;
}

static double tone_clock(int freq) { return 4194304.0 / ((2048.0 - freq) * 32.0); }

static int reg_freq(const Chip *c, int lo) { return (c->reg[lo + 1] & 7) << 8 | c->reg[lo]; }

static int note_length(const Chip *c, int v, int reg, int mask) {
    return v & 0x40 ? ((-reg & mask) * c->rate + 255) / 256 : -1;
}

static void trigger_env(Chip *c, int i, int env) {
    c->acc[i] = 0;
    if (i < 3) c->ctr[i] = 0;
    c->env_cnt[i] = 0;
    c->env_period[i] = env & 7;
    c->env_dir[i] = env & 7 ? (env & 8 ? 1 : -1) : 0;
    c->vol[i] = env >> 4;
    update_amp(c, i);
    c->enable[i] = 1;
}

static void write_env(Chip *c, int i, int v) {
    if (c->env_dir[i]) {
        if (v & 8) { c->vol[i] = 15; c->env_dir[i] = 0; }
        else { c->vol[i] = v >> 4; c->env_dir[i] = -1; }
        c->env_period[i] = v & 7;
    } else if (v & 8) c->vol[i] = 15;
    else c->vol[i] = (c->vol[i] + 2) & 15;
    c->dirty = 1;
}

static void chip_write(Chip *c, int addr, int v) {
    int r = addr - 0xFF10;
    if (r < 0 || r > 0x2F) return;
    v &= 0xFF;
    c->reg[r] = (u8)v;
    switch (r) {
    case 0x00:
        c->sw_period = c->sw_cnt = (v >> 4 & 7) * c->rate / 128;
        c->sw_shift = v & 7;
        c->sw_dir = ((v & 8) >> 2) - 1;
        break;
    case 0x01: set_duty(c, 0, tone_clock(reg_freq(c, 0x03))); break;
    case 0x06: set_duty(c, 1, tone_clock(reg_freq(c, 0x08))); break;
    case 0x02: write_env(c, 0, v); break;
    case 0x07: write_env(c, 1, v); break;
    case 0x11: write_env(c, 3, v); break;
    case 0x04: case 0x09: {
        int i = r == 0x09, base = i * 5, f = reg_freq(c, base + 3);
        if (!i) c->sw_freq = f;
        set_duty(c, i, tone_clock(f));
        if (v & 0x80) trigger_env(c, i, c->reg[base + 2]);
        c->length[i] = note_length(c, v, c->reg[base + 1], 0x3F);
        break;
    }
    case 0x0A:
        if (!(v & 0x80)) { c->step3 = 0; c->enable[2] = 0; }
        break;
    case 0x0C: {
        static const u8 vol3[4] = { 0, 4, 2, 1 };
        c->vol[2] = vol3[v >> 5 & 3];
        update_amp(c, 2);
        break;
    }
    case 0x0E:
        c->step3 = (float)((double)c->rate / tone_clock(reg_freq(c, 0x0D))) * 0.0625f;
        if (v & 0x80) { c->acc[2] = 0; c->ctr[2] = 0; c->enable[2] = 1; update_amp(c, 2); }
        c->length[2] = note_length(c, v, c->reg[0x0B], 0xFF);
        break;
    case 0x13: {
        int poly = c->reg[0x12], clk = 0x40000 >> (poly >> 4), div = poly & 7;
        c->lfsr = 2;
        c->noise_out = c->noise_sum = 0;
        c->feedback = poly & 8 ? 0x80 : 0x8000;
        clk = div ? clk / div : clk * 2;
        c->step4 = (float)c->rate / (float)clk * (float)OVERSAMPLE;
        if (v & 0x80) trigger_env(c, 3, c->reg[0x11]);
        c->length[3] = note_length(c, v, c->reg[0x10], 0x3F);
        break;
    }
    case 0x14: c->master[0] = v >> 4 & 7; c->master[1] = v & 7; c->dirty = 1; break;
    case 0x15:
        for (int i = 0; i < CH; i++) {
            c->pan[1][i] = v >> i & 1;
            c->pan[0][i] = v >> (4 + i) & 1;
        }
        c->dirty = 1;
        break;
    default:
        if (r >= 0x20) { c->wave[(r - 0x20) * 2] = v >> 4; c->wave[(r - 0x20) * 2 + 1] = v & 15; }
    }
}

static void chip_reset(Chip *c, int rate) {
    static const u8 init[0x30] = {
        0x00,0x80,0x00,0x00,0x07, 0x00,0x80,0x00,0x00,0x07, 0x00,0xFF,0x00,0x00,0x07,
        0x00,0x00,0x00,0x00,0x00, 0x77,0xFF,0xF1, 0,0,0,0,0,0,0,0,0,
        0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF, 0,0,0,0,0,0,0,0 };
    memset(c, 0, sizeof *c);
    c->rate = rate;
    c->master[0] = c->master[1] = 7;
    for (int i = 0; i < CH; i++) c->length[i] = -1;
    for (int i = 0; i < 0x30; i++) chip_write(c, 0xFF10 + i, init[i]);
}

/* 60 Hz volume envelopes */
static void chip_envelopes(Chip *c) {
    for (int i = 0; i < CH; i++) {
        if (i == 2 || --c->env_cnt[i] > 0) continue;
        c->env_cnt[i] = c->env_period[i];
        c->vol[i] += c->env_dir[i];
        if (c->vol[i] < 0) c->vol[i] = 0;
        if (c->vol[i] > 15) { c->vol[i] = 15; c->env_dir[i] = 0; }
        update_amp(c, i);
    }
}

static void sweep_step(Chip *c) {
    c->sw_cnt = c->sw_period;
    c->sw_freq -= c->sw_dir * (c->sw_freq >> c->sw_shift);
    if (c->sw_freq < 0) c->sw_freq = 0;
    if (c->sw_freq > 0x7FF) {               /* overflow silences the channel's oscillator */
        c->sw_freq = 0x7FF;
        c->sw_period = 0;
        c->step[0][0] = c->step[0][1] = 0;
    } else set_duty(c, 0, tone_clock(c->sw_freq));
}

/* Like n calls of chip_sample without output: sweep and length counters go on,
 * only the phases of the oscillators stay behind, which is not audible. */
static void chip_skip(Chip *c, int n) {
    int left = n;
    while (c->sw_period && left > c->sw_cnt) { left -= c->sw_cnt + 1; sweep_step(c); }
    if (c->sw_period) c->sw_cnt -= left;
    for (int i = 0; i < CH; i++) {
        if (c->length[i] == -1) continue;
        if (n > c->length[i]) { c->enable[i] = 0; c->length[i] = -1; }
        else c->length[i] -= n;
    }
}

static void chip_sample(Chip *c, float out[2]) {
    if (c->sw_period && c->sw_cnt-- <= 0) sweep_step(c);
    for (int i = 0; i < 2; i++)
        if (c->step[i][0] != 0) {
            c->acc[i] -= 1.0f;
            while (c->acc[i] < 0) c->acc[i] += c->step[i][c->ctr[i]++ & 1];
        }
    if (c->step3 != 0) {
        c->acc[2] -= 1.0f;
        while (c->acc[2] < 0) { c->ctr[2]++; c->acc[2] += c->step3; }
    }
    if (c->step4 != 0) {
        c->noise_sum = 0;
        for (int k = 0; k < OVERSAMPLE; k++) {
            c->acc[3] -= 1.0f;
            while (c->acc[3] < 0) {
                c->lfsr >>= 1;
                c->acc[3] += c->step4;
                if ((c->lfsr >> 1 ^ c->lfsr) & 1) c->lfsr |= c->feedback;
                c->noise_out ^= c->lfsr & 1;
            }
            c->noise_sum += c->noise_out;
        }
    }
    for (int i = 0; i < CH; i++)
        if (c->length[i] != -1) {
            if (c->length[i] == 0) c->enable[i] = 0;
            c->length[i]--;
        }
    for (int s = 0; s < 2; s++) {
        /* The tracker outputs 0x70 + v as an unsigned byte. In it a channel swings
         * between 0 and its level. Subtracting half the level of every sounding
         * channel makes them swing around 0; twice that fills -1..1. */
        int v = c->enable[0] * c->amp[s][0] * (int)(c->ctr[0] & 1)
              + c->enable[1] * c->amp[s][1] * (int)(c->ctr[1] & 1)
              + (c->noise_sum * c->amp[s][3] * c->enable[3] >> OS_SHIFT)
              + c->wave[c->ctr[2] & 31] * c->amp[s][2] * c->enable[2] / 2;
        int level2 = 2 * (c->enable[0] * c->amp[s][0] + c->enable[1] * c->amp[s][1]
                          + c->enable[3] * c->amp[s][3]) + 15 * c->enable[2] * c->amp[s][2];
        out[s] = (float)(4 * v - level2) / 256.0f;
    }
}

/* ------------------------------------------------------------------ */
/* replayer                                                            */

/* effect running on a channel (mgb_player.fx) */
enum {
    FX_NONE,
    FX_VIBRATO_UP,          /* the two halves of a vibrato */
    FX_VIBRATO_DOWN,
    FX_ARPEGGIO_X = 5,      /* the three notes; 3 and 4 are not used by the tracker */
    FX_ARPEGGIO_Y,
    FX_ARPEGGIO_BASE,
    FX_PITCH_UP,
    FX_PITCH_DOWN
};

struct mgb_player {
    const mgb_module *m;
    unsigned flags;
    Chip chip;
    int frames_per_tick, frames_left;
    int playing, loops, repeat;     /* repeat: the next tick starts a loop */

    u8 seen[ORDER_MAX];             /* order positions started in this pass */
    int speed, wait, pos, cur, order_idx;
    int shown_order, shown_tick;    /* for mgb_player_state: order position and tick in its pattern */
    /* per channel */
    const Buf *inst[CH];            /* in m->inst, NULL = idle */
    int inst_pos[CH];
    u8 pause[CH], vol[CH], note[CH];
    u8 fx[CH], fx_lo[CH], fx_hi[CH], fx_step[CH];
    u16 freq[CH];
    int pan, wave_id;
};

static const int freq_reg[CH] = { 0xFF13, 0xFF18, 0xFF1D, 0xFF22 };
static const int env_reg[CH] = { 0xFF12, 0xFF17, 0xFF1C, 0xFF21 };

static int get(const Buf *b, int *pos, int end) {
    return *pos >= 0 && (size_t)*pos < b->n ? b->p[(*pos)++] : end;
}

static const Buf *find_pattern(const mgb_module *m, int id) {
    if (id == m->last_id) return &m->last;
    return id >= 0 && id < MAX_ID && m->pattern[id].p ? &m->pattern[id] : NULL;
}

static void start_inst(mgb_player *p, int v) {
    int c = v & 3;
    p->pause[c] = 1;
    p->inst_pos[c] = 0;
    p->inst[c] = &p->m->inst[p->flags & MGB_NOISE_LENGTH ? 1 : 0][v >> 2];
}

static void next_pattern(mgb_player *p) {
    int i = p->order_idx++ & 0xFF;
    p->cur = p->m->order[i];
    if (p->seen[i]) { p->repeat = 1; memset(p->seen, 0, sizeof p->seen); }
    p->seen[i] = 1;
}

static void music_tick(mgb_player *p) {
    const Buf *b = find_pattern(p->m, p->cur);
    if (b && b != &p->m->last) {            /* a jump or the end is not shown */
        if (p->pos) p->shown_tick++;
        else { p->shown_order = (p->order_idx - 1) & 0xFF; p->shown_tick = 0; }
    }
    p->wait = (p->wait - 1) & 0xFF;
    if (p->wait) return;
    if (!b) { p->playing = 0; return; }     /* the tracker hangs silently here */
    if (p->repeat) { p->repeat = 0; p->loops++; }
    for (;;) {
        int op = get(b, &p->pos, MUS_END_PATTERN), v;
        switch (op) {
        case MUS_END_FRAME: p->wait = get(b, &p->pos, 0); return;
        case MUS_PLAY_INST_NOTE:
            v = get(b, &p->pos, 0);
            op = get(b, &p->pos, 0);
            p->freq[op & 3] = v < 74 ? note_freq[v] : 0;
            p->note[op & 3] = (u8)v;
            start_inst(p, op);
            break;
        case MUS_PLAY_INST: start_inst(p, get(b, &p->pos, 0)); break;
        case MUS_SET_VOLUME: v = get(b, &p->pos, 0); p->vol[v & 3] = v & 0xF0; break;
        case MUS_VIBRATO_ON: {
            v = get(b, &p->pos, 0);
            int h = v >> 4;
            p->fx[v & 3] = FX_VIBRATO_UP;
            p->fx_lo[v & 3] = (u8)h;
            p->fx_hi[v & 3] = (u8)((h & 1) | h >> 1);
            break;
        }
        case MUS_EFFECT_OFF: p->fx[get(b, &p->pos, 0) & 3] = FX_NONE; break;
        case MUS_SYNC_FLAG: get(b, &p->pos, 0); break;
        case MUS_END_PATTERN:
            p->pos = 0;
            next_pattern(p);
            p->wait = 1;
            return;
        case MUS_GOTO_ORDER:
            v = get(b, &p->pos, 0);
            v |= get(b, &p->pos, 0) << 8;
            p->order_idx = (p->order_idx + (v >> 1)) & 0x7FFF;
            /* A loop counts from the jump, which takes a tick of its own. */
            if (p->seen[p->order_idx & 0xFF]) { p->loops++; memset(p->seen, 0, sizeof p->seen); }
            break;
        case MUS_END_SONG: p->playing = 0; return;
        case MUS_SET_SPEED: p->speed = get(b, &p->pos, 0); break;
        case MUS_END_FRAME_1X: case MUS_END_FRAME_2X: case MUS_END_FRAME_3X: case MUS_END_FRAME_4X:
            p->wait = p->speed * (op - MUS_END_FRAME_1X + 1) & 0xFF;
            return;
        case MUS_PITCH_UP_ON: case MUS_PITCH_DOWN_ON:
            v = get(b, &p->pos, 0);
            p->fx[v & 3] = op == MUS_PITCH_UP_ON ? FX_PITCH_UP : FX_PITCH_DOWN;
            p->fx_step[v & 3] = (v >> 2 & 3) + 1;
            p->fx_lo[v & 3] = p->fx_hi[v & 3] = (u8)(v >> 4);
            break;
        case MUS_ARPEGGIO_ON:
            v = get(b, &p->pos, 0);
            op = get(b, &p->pos, 0) & 3;
            p->fx[op] = FX_ARPEGGIO_X;
            p->fx_lo[op] = (u8)(v >> 4);
            p->fx_hi[op] = v & 15;
            break;
        case MUS_SET_PULSE:
            v = get(b, &p->pos, 0);
            if ((v & 3) != 3)
                chip_write(&p->chip, (v & 3) == 0 ? 0xFF11 : (v & 3) == 1 ? 0xFF16 : 0xFF1C, v & 0xFC);
            break;
        }
    }
}

static void write_freq(mgb_player *p, int c, int f) {
    chip_write(&p->chip, freq_reg[c], f & 0xFF);
    chip_write(&p->chip, freq_reg[c] + 1, f >> 8);
}

static void fx_tick(mgb_player *p) {
    for (int c = 0; c < CH; c++) {
        int n;
        switch (p->fx[c]) {
        case FX_VIBRATO_UP: case FX_VIBRATO_DOWN:
            p->fx_hi[c]--;
            p->freq[c] += p->fx[c] == FX_VIBRATO_UP ? 1 : -1;
            write_freq(p, c, p->freq[c]);
            if (!p->fx_hi[c]) {
                p->fx_hi[c] = p->fx_lo[c];
                p->fx[c] = p->fx[c] == FX_VIBRATO_UP ? FX_VIBRATO_DOWN : FX_VIBRATO_UP;
            }
            break;
        case FX_ARPEGGIO_X: case FX_ARPEGGIO_Y:
            n = p->note[c] + (p->fx[c] == FX_ARPEGGIO_X ? p->fx_lo[c] : p->fx_hi[c]);
            write_freq(p, c, note_freq[n > 71 ? 71 : n]);
            p->fx[c] = p->fx[c] == FX_ARPEGGIO_X ? FX_ARPEGGIO_Y : FX_ARPEGGIO_BASE;
            break;
        case FX_ARPEGGIO_BASE:
            write_freq(p, c, p->freq[c]);
            p->fx[c] = FX_ARPEGGIO_X;
            break;
        case FX_PITCH_UP: case FX_PITCH_DOWN:
            if (--p->fx_hi[c]) break;
            n = p->fx[c] == FX_PITCH_UP ? p->fx_step[c] : -p->fx_step[c];
            p->freq[c] = (p->freq[c] + n) & 0x7FF;
            write_freq(p, c, p->freq[c]);
            p->fx_hi[c] = p->fx_lo[c];
            break;
        }
    }
}

static void inst_tick(mgb_player *p, int c) {
    Chip *chip = &p->chip;
    int *pos = &p->inst_pos[c], v;
    const Buf *b = p->inst[c];
    if (--p->pause[c] || !b || !b->p) return;
    for (;;) {
        int op = get(b, pos, INS_END);
        switch (op) {
        case INS_END_FRAME: p->pause[c] = (u8)get(b, pos, 0); return;
        case INS_START:
            if (c != 3) chip_write(chip, freq_reg[c], p->freq[c] & 0xFF);
            if (c == 2) chip_write(chip, 0xFF1A, 0x80);
            v = get(b, pos, 0);
            chip_write(chip, freq_reg[c] + 1, c == 3 ? v : v | p->freq[c] >> 8);
            break;
        case INS_END:
            p->inst[c] = NULL;
            if (c == 2) chip_write(chip, 0xFF1A, 0);
            return;
        case INS_ENVELOPE:
            v = get(b, pos, 0);
            chip_write(chip, env_reg[c], c == 2 ? v : v | p->vol[c]);
            break;
        case INS_ENVELOPE_VOL: chip_write(chip, env_reg[c], get(b, pos, 0)); break;
        case INS_START_ENV_VOL_FREQ: chip_write(chip, env_reg[c], get(b, pos, 0)); /* fall through */
        case INS_START_FREQ:
            chip_write(chip, freq_reg[c], get(b, pos, 0));
            if (c == 2) chip_write(chip, 0xFF1A, 0x80);
            chip_write(chip, freq_reg[c] + 1, get(b, pos, 0));
            break;
        case INS_PAN_MID: case INS_PAN_RIGHT: case INS_PAN_LEFT:
            if (op == INS_PAN_MID) p->pan |= 0x11 << c;
            else p->pan = (p->pan & ~(0x11 << c)) | (op == INS_PAN_RIGHT ? 0x01 : 0x10) << c;
            chip_write(chip, 0xFF25, p->pan);
            break;
        case INS_DUTY_WAVE_NOISE:
            v = get(b, pos, 0);
            if (c != 2) chip_write(chip, c == 0 ? 0xFF11 : c == 1 ? 0xFF16 : 0xFF22, v);
            else if (v != 0xFF && v == p->wave_id) *pos += 16;
            else {
                chip_write(chip, 0xFF1A, 0);
                for (int i = 0; i < 16; i++) chip_write(chip, 0xFF30 + i, get(b, pos, 0));
                p->wave_id = v;
            }
            break;
        case INS_SWEEP_LENGTH:
            v = get(b, pos, 0);
            if (c != 1) chip_write(chip, c == 0 ? 0xFF10 : c == 2 ? 0xFF1B : 0xFF20, v);
            break;
        }
    }
}

static void player_tick(mgb_player *p) {
    chip_envelopes(&p->chip);
    music_tick(p);
    fx_tick(p);
    for (int c = 0; c < CH; c++) inst_tick(p, c);
    if (p->chip.dirty) {
        for (int i = 0; i < CH; i++) update_amp(&p->chip, i);
        p->chip.dirty = 0;
    }
}

/* Durations come from running the replayer without the synthesizer. */
static void measure(const mgb_module *m, int index, mgb_subsong *s) {
    enum { MAX_TICKS = 24 * 60 * 60 * 60 };         /* damaged files only */
    mgb_player *p = mgb_player_new(m, 8000);
    int t = 0;
    if (p) {
        mgb_player_start(p, index);
        for (;; t++) {
            if (p->wait > 1) { t += p->wait - 1; p->wait = 1; }     /* skip idle ticks */
            music_tick(p);
            if (!p->playing || p->loops || t >= MAX_TICKS) break;
        }
        s->ticks = t;
    }
    mgb_player_free(p);
    s->milliseconds = (unsigned)(((uint64_t)s->ticks * 1000 + 59) / 60);
}

static int has_pattern(const mgb_module *m, int id) {
    return id >= 0 && id < MAX_ID && m->pattern[id].p;
}

/* Subsongs are the parts of the order list; other patterns are ignored. */
static void find_subsongs(mgb_module *m) {
    u8 reached[ORDER_MAX] = { 0 };
    /* The song starts at entry 0 and only a missing
     * pattern can stop it early; what follows such a gap is another song. */
    for (int s = 0; s < m->order_len; s++) {
        u8 walked[ORDER_MAX] = { 0 };
        mgb_subsong *q = &m->sub[m->nsub];
        if (reached[s] || !has_pattern(m, m->order[s])) continue;
        q->order_pos = s;
        q->first_pattern = m->order[s];
        for (int i = s; i < m->order_len && !walked[i] && has_pattern(m, m->order[i]); ) {
            walked[i] = reached[i] = 1;
            q->pattern_count++;
            if (++i == m->order_len && m->order_loop >= 0) i = m->order_loop;
        }
        m->nsub++;
    }
    for (int i = 0; i < m->nsub; i++) measure(m, i, &m->sub[i]);
}

int mgb_subsong_count(const mgb_module *m) { return m->nsub; }

const mgb_subsong *mgb_subsong_info(const mgb_module *m, int index) {
    return index >= 0 && index < m->nsub ? &m->sub[index] : NULL;
}

unsigned int mgb_subsong_duration(const mgb_module *m, int index) {
    return index >= 0 && index < m->nsub ? m->sub[index].milliseconds : 0;
}

int mgb_player_start(mgb_player *p, int subsong) {
    const mgb_module *m = p->m;
    int rate = p->chip.rate;
    unsigned flags = p->flags;
    int pan_override = p->chip.pan_override;
    if (subsong < 0 || subsong >= m->nsub) return 0;
    memset(p, 0, sizeof *p);
    p->m = m;
    p->flags = flags;
    chip_reset(&p->chip, rate);
    p->chip.pan_override = pan_override;
    p->frames_per_tick = (rate + 59) / 60;
    p->playing = 1;
    p->speed = 1;
    p->wait = 1;
    p->order_idx = p->shown_order = m->sub[subsong].order_pos;
    next_pattern(p);
    p->pan = p->wave_id = 0xFF;
    for (int c = 0; c < CH; c++) {
        p->freq[c] = 0x20;
        p->vol[c] = 0xF0;
    }
    return 1;
}

mgb_player *mgb_player_new(const mgb_module *m, int rate) {
    if (!m || !m->nsub || rate < 8000 || rate > 192000) return NULL;
    mgb_player *p = malloc(sizeof *p);
    if (!p) return NULL;
    p->m = m;
    p->flags = 0;
    p->chip.rate = rate;
    p->chip.pan_override = 0;
    mgb_player_start(p, 0);
    return p;
}

void mgb_player_set_flags(mgb_player *p, unsigned flags) { p->flags = flags; }

void mgb_player_panning(mgb_player *p, int override) {
    p->chip.pan_override = override != 0;
    for (int i = 0; i < CH; i++) update_amp(&p->chip, i);
}

void mgb_player_free(mgb_player *p) { free(p); }

int mgb_render(mgb_player *p, float *out, size_t frames) {
    size_t done = 0;
    if (!p->playing || p->loops) {          /* the end, or the loop point a short render stopped at */
        p->loops = 0;
        return 0;
    }
    while (done < frames) {
        if (!p->frames_left) {
            player_tick(p);
            if (!p->playing) break;
            p->frames_left = p->frames_per_tick;
            if (p->loops) {
                if (!done) p->loops = 0;    /* this call reports it already */
                break;
            }
        }
        int n = p->frames_left;
        if ((size_t)n > frames - done) n = (int)(frames - done);
        if (out) for (int i = 0; i < n; i++, out += 2) chip_sample(&p->chip, out);
        else chip_skip(&p->chip, n);
        p->frames_left -= n;
        done += (size_t)n;
    }
    return (int)done;
}

int mgb_frames_per_tick(const mgb_player *p) { return p->frames_per_tick; }
int mgb_playing(const mgb_player *p) { return p->playing; }
int mgb_loops(const mgb_player *p) { return p->loops; }

mgb_state mgb_player_state(const mgb_player *p) {
    mgb_state s = { p->shown_order, p->m->order[p->shown_order], 0, 1 };
    const Buf *b = &p->m->rows[s.pattern];
    const u32 *start = (const u32 *)b->p;
    int rows = (int)(b->n / sizeof *start) - 1;
    while (s.row + 1 < rows && start[s.row + 1] <= (u32)p->shown_tick) s.row++;
    if (rows > 0 && start[s.row + 1] > start[s.row]) s.speed = (int)(start[s.row + 1] - start[s.row]);
    return s;
}

const mgb_pattern *mgb_player_current_pattern(const mgb_player *p) {
    return &p->m->cells[p->m->order[p->shown_order]];
}
