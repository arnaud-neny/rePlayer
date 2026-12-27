/* mgbrender - renders a GameBoy Tracker .mgb module to raw stereo float32. */
#include "mgb.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif

static int usage(void) {
    fputs("usage: mgbrender [options] song.mgb out.raw    (out.raw may be - for stdout)\n"
          "       mgbrender song.mgb                      list subsongs and durations\n"
          "       mgbrender -i song.mgb                   also list instruments and waves\n"
          "       mgbrender -v [-n number] song.mgb       also show the patterns of a subsong\n"
          "  -n number   subsong to play (default 0, the main song)\n"
          "  -r rate     sample rate, 8000-192000 (default 48000)\n"
          "  -l count    times to play a looping song (default 1)\n"
          "  -s seconds  render exactly this long, past loops, silent after the end\n"
          "  -t seconds  silence after a song that ends instead of looping (default 1)\n"
          "  -p          ignore the song's panning: square 1 and wave on the left,\n"
          "              square 2 and noise on the right\n"
          "  -d          play noise instruments that use a note length (l:n s:l); the\n"
          "              tracker rejects these, so its output differs\n"
          "output: interleaved L,R 32 bit little endian float, no header\n", stderr);
    return 2;
}

static void list_subsongs(const mgb_module *m) {
    printf("\"%s\": %d subsong(s), format version 0x%X\n", mgb_title(m), mgb_subsong_count(m),
           (unsigned)mgb_version(m));
    for (int i = 0; i < mgb_subsong_count(m); i++) {
        const mgb_subsong *s = mgb_subsong_info(m, i);
        printf("%3d  %8.2f s  order list from entry %d, %d patterns\n", i, s->milliseconds / 1000.0,
               s->order_pos, s->pattern_count);
    }
}

/* All instruments and waves, close to how the tracker shows them. */
static void list_instruments(const mgb_module *m) {
    static const char *const names[4] = { "square 1", "square 2", "wave", "noise" };
    for (int i = 0; i < mgb_instrument_count(m); i++) {
        const mgb_instrument *in = mgb_instrument_info(m, i);
        if (in->number >= 0) printf("instrument %02X \"%s\"\n", in->number, in->name);
        else printf("instrument -- \"%s\"\n", in->name);
        for (int c = 0; c < 4; c++) {
            const mgb_instrument_channel *ic = &in->channels[c];
            if (!ic->line_count) continue;
            printf("  %s%s\n", names[c], ic->error_line ? " (does not compile)"
                                       : ic->needs_noise_length ? " (only plays with -d)" : "");
            for (int k = 0; k < ic->line_count; k++)
                if (ic->lines[k][0]) printf("    %3d  %s\n", k, ic->lines[k]);
        }
    }
    for (int i = 0; i < mgb_wave_count(m); i++) {
        const mgb_wave *w = mgb_wave_info(m, i);
        if (w->number >= 0) printf("wave %02X \"%s\", %d samples\n", w->number, w->name, w->length);
        else printf("wave -- \"%s\", %d samples\n", w->name, w->length);
        for (int k = 0; k < w->length; k++)
            printf("%s%X%s", k % 64 ? "" : "    ", w->samples[k], k % 64 == 63 || k == w->length - 1 ? "\n" : "");
    }
}

/* A cell the way the tracker shows it, e.g. "C-4 0C L37.00.00". */
static void print_cell(const mgb_cell *c) {
    static const char *const names[12] = { "C-", "C#", "D-", "D#", "E-", "F-",
                                           "F#", "G-", "G#", "A-", "A#", "B-" };
    if (c->note == MGB_EMPTY) printf("...");
    else if (c->note == MGB_NOTE_OFF) printf("^^^");
    else if (c->note < 120) printf("%s%d", names[c->note % 12], c->note / 12);
    else printf("???");
    if (c->instrument == MGB_EMPTY) printf(" .. ");
    else printf(" %02X ", c->instrument);
    for (int i = 0; i < 3; i++)
        printf("%c%02X", c->command[i] == MGB_EMPTY ? '.' : c->command[i], c->param[i]);
}

/* Plays the subsong once without sound and shows each pattern when it first starts. */
static void list_patterns(mgb_player *p) {
    unsigned char shown[256] = { 0 };
    int order = -1;
    do {
        mgb_state s = mgb_player_state(p);
        if (s.order == order) continue;
        order = s.order;
        printf("order %d: pattern %02X%s\n", order, s.pattern, shown[s.pattern] ? ", see above" : "");
        if (shown[s.pattern]) continue;
        shown[s.pattern] = 1;
        const mgb_pattern *pat = mgb_player_current_pattern(p);
        for (int row = 0; row < pat->row_count; row++) {
            printf("  %3d", row);
            for (int ch = 0; ch < 4; ch++) { printf(" | "); print_cell(&pat->rows[row][ch]); }
            printf("\n");
        }
    } while (mgb_render(p, NULL, (size_t)mgb_frames_per_tick(p)));
}

/* Returns NULL and prints the reason if the file cannot be read; free() the result. */
static unsigned char *read_file(const char *path, size_t *size) {
    FILE *f = fopen(path, "rb");
    unsigned char *data = NULL;
    size_t capacity = 0, n;
    const char *error = NULL;
    *size = 0;
    if (!f) { fprintf(stderr, "%s: cannot open file\n", path); return NULL; }
    do {
        if (*size == capacity) {
            unsigned char *p = realloc(data, capacity = capacity ? capacity * 2 : 65536);
            if (!p) { error = "out of memory"; break; }
            data = p;
        }
        n = fread(data + *size, 1, capacity - *size, f);
        *size += n;
    } while (n);
    if (ferror(f)) error = "cannot read file";
    fclose(f);
    if (!error) return data;
    fprintf(stderr, "%s: %s\n", path, error);
    free(data);
    return NULL;
}

/* Plays a looping song the given number of times; one that ends is followed by
 * tail seconds of silence. seconds >= 0: exactly that long instead. Returns 0 on error. */
static int render_file(mgb_player *p, const char *title, const char *path, int rate, int loops,
                       double seconds, double tail) {
    int tick = mgb_frames_per_tick(p);
    float *buf = malloc((size_t)tick * 2 * sizeof *buf);
    if (!buf) { fputs("out of memory\n", stderr); return 0; }
    int to_stdout = !strcmp(path, "-");
    FILE *f = to_stdout ? stdout : fopen(path, "wb");
    if (!f) { fprintf(stderr, "%s: cannot create file\n", path); free(buf); return 0; }
#ifdef _WIN32
    if (to_stdout) _setmode(_fileno(stdout), _O_BINARY);
#endif

    long long total = 0, limit = seconds >= 0 ? (long long)(seconds * rate + 0.5) : -1;
    int passes = 0, ok = 1;
    while (ok && (limit < 0 || total < limit)) {
        long long n = mgb_render(p, buf, (size_t)tick);
        if (!n && mgb_playing(p)) {     /* the loop point; the next call plays on */
            passes++;
            if (seconds < 0 && passes >= loops) break;
            continue;
        }
        if (!n) {                       /* the end */
            if (limit < 0) limit = total + (long long)(tail * rate + 0.5);
            memset(buf, 0, (size_t)tick * 2 * sizeof *buf);
            n = tick;
        }
        if (limit >= 0 && n > limit - total) n = limit - total;
        ok = fwrite(buf, 2 * sizeof *buf, (size_t)n, f) == (size_t)n;
        total += n;
    }
    free(buf);
    if (fflush(f)) ok = 0;
    if (!to_stdout && fclose(f)) ok = 0;
    if (!ok) { fprintf(stderr, "%s: write error\n", path); return 0; }
    fprintf(stderr, "\"%s\": %lld frames, %.2f s at %d Hz%s\n", title, total,
            (double)total / rate, rate, passes ? ", song loops" : "");
    return 1;
}

int main(int argc, char **argv) {
    int rate = 48000, loops = 1, sub = 0, panning = 0, instruments = 0, patterns = 0, i = 1;
    double seconds = -1, tail = 1;
    unsigned flags = 0;
    for (; i < argc && argv[i][0] == '-' && argv[i][1]; i++) {
        char option = argv[i][1], *end;
        if (argv[i][2]) return usage();
        if (option == 'i') { instruments = 1; continue; }
        if (option == 'v') { patterns = 1; continue; }
        if (option == 'p') { panning = 1; continue; }
        if (option == 'd') { flags |= MGB_NOISE_LENGTH; continue; }
        if (++i == argc) return usage();
        double v = strtod(argv[i], &end);
        if (*end || end == argv[i] || !(v >= 0 && v <= 1e6)) return usage();
        if (option != 's' && option != 't' && v != (int)v) return usage();
        switch (option) {
        case 'r': rate = (int)v; break;
        case 'n': sub = (int)v; break;
        case 'l': loops = (int)v; break;
        case 's': seconds = v; break;
        case 't': tail = v; break;
        default: return usage();
        }
    }
    int files = argc - i;
    if (files < 1 || files > 2 || rate < 8000 || rate > 192000 || loops < 1) return usage();
    if (files == 2 && (instruments || patterns)) return usage();    /* these only list */

    size_t size;
    const char *path = argv[i];
    unsigned char *data = read_file(path, &size);
    if (!data) return 1;
    mgb_module *m = mgb_load(data, size);
    free(data);
    if (!m) { fprintf(stderr, "%s: not a .mgb module, or damaged or unsupported\n", path); return 1; }

    int ok = 1;
    if (files == 1) {
        list_subsongs(m);
        if (instruments) list_instruments(m);
    }
    if (files == 2 || patterns) {
        mgb_player *p = NULL;
        ok = 0;
        if (!mgb_subsong_count(m)) fprintf(stderr, "%s: the order list has nothing to play\n", path);
        else if (sub >= mgb_subsong_count(m))
            fprintf(stderr, "%s: no subsong %d, there are %d\n", path, sub, mgb_subsong_count(m));
        else if (!(p = mgb_player_new(m, rate))) fputs("out of memory\n", stderr);
        else {
            mgb_player_set_flags(p, flags);
            mgb_player_panning(p, panning);
            mgb_player_start(p, sub);
            ok = 1;
            if (files == 1) list_patterns(p);
            else ok = render_file(p, mgb_title(m), argv[i + 1], rate, loops, seconds, tail);
        }
        mgb_player_free(p);
    }
    mgb_free(m);
    return ok ? 0 : 1;
}
