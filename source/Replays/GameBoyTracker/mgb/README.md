# mgbrender

Loads a GameBoy Tracker `.mgb` module and renders it to raw stereo float audio.
Behaviour was reverse engineered from `tracker/gbt_w64.exe` (V2.0).

- `mgb.h`, `mgb.c`: the library. C99, no dependencies, does not access files.
- `main.c`: the command line tool, which also shows how to use the library.

## Build

    build.bat

uses Visual Studio. Any other C99 compiler works too:

    gcc -O2 -o mgbrender main.c mgb.c

Define `_DEBUG` to have the library print to stderr why it rejects a module, a
pattern or an instrument.

## Command line

    mgbrender [options] song.mgb out.raw

| Option | Meaning |
|---|---|
| `-n number` | subsong to play (default 0, the main song) |
| `-r rate` | sample rate, 8000-192000 (default 48000) |
| `-l count` | times to play a looping song (default 1) |
| `-s seconds` | render exactly this long, past loops, silent after the end |
| `-t seconds` | silence after a song that ends instead of looping (default 1) |
| `-p` | ignore the song's panning: square 1 and wave left, square 2 and noise right |
| `-d` | play noise instruments that use a note length, see Limits |

Output: interleaved L,R, 32 bit little endian float, no header. `-` as the output
file is stdout. A looping song is cut exactly at its loop point.

    mgbrender ..\tracker\mod\andrew_lemon-bob.mgb bob.raw
    ffplay -f f32le -ar 48000 -ch_layout stereo bob.raw

Without an output file the module is listed:

    mgbrender song.mgb              subsongs with their durations
    mgbrender -i song.mgb           also instruments (their scripts) and waves
    mgbrender -v -n 1 song.mgb      also the patterns of subsong 1, in playing order

## Library

    mgb_module *m = mgb_load(data, size);       /* the bytes of the file */
    mgb_player *p = m ? mgb_player_new(m, 48000) : NULL;
    float buf[1024 * 2];
    if (p) {
        mgb_player_start(p, 0);                 /* subsong; a new player is at 0 already */
        do {
            int n;
            while ((n = mgb_render(p, buf, 1024)) > 0)
                play(buf, n);                   /* n frames of L,R */
        } while (mgb_playing(p));               /* 1: loops, 0: has ended */
    }
    mgb_player_free(p);
    mgb_free(m);

`mgb_render` returns fewer frames than asked for when it reaches the loop point or
the end of the song, and then 0 once. If `mgb_playing` is still 1 the song loops
and the next call plays on. With `NULL` as the buffer it skips ahead quickly.

While playing, between two calls of `mgb_render`:

| Function | |
|---|---|
| `mgb_player_start` | restart, or change to another subsong |
| `mgb_player_set_flags` | `MGB_NOISE_LENGTH`, the same as `-d` |
| `mgb_player_panning` | the same as `-p` |
| `mgb_player_state` | position in the order list, pattern, row, speed |
| `mgb_player_current_pattern` | all rows and channels of the playing pattern |

The module is not changed by playing, so several players can share it. It must
outlive them. The details are in `mgb.h`.

## Patterns

Each cell has a note, an instrument and three commands with a parameter each:

    const mgb_pattern *pat = mgb_player_current_pattern(p);
    int playing_row = mgb_player_state(p).row;
    const mgb_cell *c = &pat->rows[row][channel];       /* row < pat->row_count */

`print_cell` in `main.c` shows a cell the way the tracker does:

      0 | G-2 03 .00.00.00 | ... .. .00.00.00 | ... .. .00.00.00 | E-1 06 .00.00.00

A different pointer means that another pattern has started. Rows from a `C`
command (pattern stop) on are included, but not played.

## Sample values

Samples are centred on 0.0 (silence) and stay within -0.9375 .. 0.9375, reached
when all four channels play at full volume.

The tracker itself outputs unsigned 8 bit audio with silence at 0x70, to which
each channel only adds: it swings between 0 and its level. Here every channel
swings between -level and +level instead, so there is no such offset. Apart from
that and the doubled amplitude the waveform is the tracker's, step for step.

This matches the *tracker*, not a Game Boy: its chip emulation is approximate.

## Instruments and waves

`mgb_instrument_info` and `mgb_wave_info` give name, number and contents. An
instrument is a script: one text line per 1/60 s for each channel. Both the text
(`lines`) and its decoded form (`commands`) are available:

    const mgb_instrument *in = mgb_find_instrument(m, 0x0C);
    if (in && in->channel >= 0) {
        const mgb_instrument_channel *c = &in->channels[in->channel];
        for (int i = 0; i < c->command_count; i++)
            if (c->commands[i].type == MGB_CMD_ENVELOPE)
                printf("line %d: volume %d\n", c->commands[i].line, c->commands[i].arg[0]);
    }

A wave is an array of 4 bit samples (0-15), 32 or a multiple of it. Entries with
number -1 have no valid number in their name. They are not playable from a
pattern and are often used to write a message.

## Subsongs

The format has no notion of subsongs, so they are deduced (`find_subsongs`):

- Subsong 0 is what the tracker plays from the start (F5).
- An order list entry whose pattern does not exist stops the song. What follows
  it, e.g. `5,6,X3` in `0,1,99,5,6,X3`, is another subsong.
- Patterns that are not in the order list are ignored.

Durations come from running the replayer without synthesis until the song ends or
first loops. One pass is exactly `ticks * mgb_frames_per_tick()` frames. Notes
still ringing at the end are cut.

## How it works

1. **Load**: little endian u32s and length prefixed strings, the latter XORed
   with a running key (`rdstr`).
2. **Compile**: instruments are stored as text (`e:f:d:2 g`), patterns as
   rows x 4 channels x 8 bytes (note, instrument, 3 effect letters, 3
   parameters). Both become the byte code used by `tracker/player/soundsys.asm`.
3. **Replay**: every 1/60 s (`rate/60` frames, rounded up) run envelopes,
   pattern code, effects and instrument code, which write registers FF10-FF3F.
4. **Synthesize**: 2 square channels, wave, noise (8x oversampled), sweep and
   length counters.

## Limits

- Module version 2.x files are rejected; no sample was available to test with.
- Instruments that do not compile are skipped, as in the tracker; `-i` marks them.
  Noise instruments with a note length (`l:55 s:l`) are among them, e.g. the
  drums of "Barefoot Girl". `-d` plays them; the output then no longer
  matches the tracker for such songs. In the library this is the player flag
  `MGB_NOISE_LENGTH`, which `mgb_player_set_flags` can change while playing.
- Modules without patterns (`sfxtest.mgb`: sound effects only) load, so their
  instruments can be read, but have no subsong to render.
- C-6 is one note too high for the tracker, which then plays whatever follows its
  frequency table: a very low tone. This is reproduced as it sounds in a freshly
  started tracker, since the value depends on the last pattern speed edited.
- If a wave channel instrument is used on another channel, or the reverse, the
  tracker may read past the end of its data. That noise is not reproduced.

## License

BSD 2-Clause, see `LICENSE.TXT`.

GameBoy Tracker is a separate program, Copyright (c) 2014 Stephane Hockenhull,
with its own license. It is not part of this project.
