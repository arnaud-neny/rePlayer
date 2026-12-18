# V2 Redux

A C++17 player for `.v2m` files, the music format of the V2 synthesizer. It
renders each song the way the engine of the demo it came from rendered it. For
the songs in the fidelity sweep the output is bit-exact against that engine.

## Background

V2 is a software synthesizer by Tammo "kb" Hinrichs, written for Farbrausch's
size-limited demos (2000-2004: *.the .product*, *candytron*, *.kkrieger* and
others). A `.v2m` file holds the patches and the note sequence; the synth code
was linked into each demo. It changed over the years: oscillators were
rewritten, the FM scheme changed, the voice pool grew, and a speech
synthesizer (Ronan) was added. The file format has seven versions (0 to 6), but
a version does not identify the synth build that played the song.

Most players convert old files to the newest format and play them with the
newest engine, so old songs sound slightly different from the demo. V2 Redux
instead switches its behavior per song. Each song is rendered with the
behaviors of its own *era*: the engine build it was written for. Terms are
defined in the [glossary](docs/ACCURACY.md#glossary).

## What is covered

| format | demos |
| --- | --- |
| v0 | *.the .product* (fr-08) |
| v1 | *flybye* |
| v2 | none known; no test song exists |
| v3 | fr-014, fr-022 (party), *farbomat* |
| v4 | fr-019 |
| v5 | *candytron*, *.kkrieger* beta, fr-022 (final), fr-024, fr-027, fr-029, *brullwurfel*, 12dolls, fr-044, *ino* |
| v6 | the 2004 public release; fr-041 debris; Werkkzeug3 hybrids (fr-048, fr-052, ...) |

Nineteen sweep entries (fr08, flybye, fr014, fr019, candytron, kkrieger, ino, fr-022 final and party, fr-027, farbomat, fr-024, fr-029, brullwurfel b0, b1 and b11, 12dolls, fr-044, fr-041 debris) are
checked sample for sample against the demo's own synth, rendered offline. All
match bit for bit over the whole song; fr019, fr-022 final and fr-027 additionally
differ in a post-song tail (from 392 s, 345 s and 438 s) where the signal is
below 1e-30, which is not compared. Rendered to 700 s, every song diverges there,
up to 2.2e-36 (12dolls): x87 register exponent range against the port's IEEE
float intermediates in the decaying FX state. The two
early-v5 builds (fr-022 final, fr-027) run the old synth core and render as
`eras::fr022`. The per-song table, the evidence and
the known limits are in [`docs/ACCURACY.md`](docs/ACCURACY.md#status).

The output is also deterministic: the same file, seed and build give the same
float32 bits on every host. This was checked on x86_64 and on aarch64 under
qemu-user (14 songs, June 2026). The audio path uses its own polynomial `sin`,
`exp` and `atan` instead of the platform libm, and the build forbids FMA
contraction and fast-math.

One exception: eras that render at PC64 with chop (`eras::werkkzeug1`, ino) use
`long double` and the host's x87 `f2xm1` and `fpatan` on x86 GCC and Clang, and
a `double` fallback elsewhere. The two paths differ by up to 4.32e-7 on ino, and
the last bit of those x87 instructions is not pinned across CPU vendors (checked
on AMD Zen 5 only). See [`docs/ACCURACY.md`](docs/ACCURACY.md#render-time-chop).

## Era detection

`Player::open()` detects the format version from the file structure. It then
picks the era:

1. With `Era::Auto()` (the default), the file is hashed and looked up in a
   built-in table (`src/v2eradb.h`) of known demo songs. A match gives that
   demo's era and its recorded host FPU mode.
2. Without a match, the era is the default for the format version. v5 files get
   `eras::v5public`, v6 files `eras::release2004`, the rest `Era::v(n)`.
3. A caller can pass an era explicitly: `p.open(data, len, eras::werkkzeug1)`.
   The catalog is in `src/v2eras.h`.

`Player::era()`, `eraSource()` and `eraLabel()` report what was chosen. The
rules are in [`docs/REFERENCE.md`](docs/REFERENCE.md#era-resolution).

## Build

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
ctest --test-dir build
```

This builds `libv2redux.a`, the `v2dump` tool, the `v2play` example and the
tests. Options:

| option | default | meaning |
| --- | --- | --- |
| `V2_RONAN` | `ON` | Ronan speech synth (the brullwurfel disk's own speech routine is always built). With `OFF`, songs that use speech get noise on channel 15 and different hashes. |
| `V2_VER_MIN`, `V2_VER_MAX` | blank (0 and 6) | Compile only a range of format versions. Songs outside it fail with `UnsupportedVersion`. |
| `V2_BUILD_PLAYER` | `ON` | Build `v2play`. Needs OpenGL, X11 and ALSA on Linux. |
| `V2_EMBED_SONG` | blank | Bake a `.v2m` into `v2play`. |
| `V2_BUILD_TESTS` | `ON` | Build and register the tests. |

The CMake file sets the floating-point flags the output depends on for GCC,
Clang and MSVC. Do not override them; see [`docs/CONVENTIONS.md`](docs/CONVENTIONS.md).

## Tools

`v2dump` renders a song offline:

```sh
build/v2dump song.v2m out.wav            # whole song plus reverb tail, silence trimmed
build/v2dump song.v2m out.f32 60         # first 60 s as raw float32 stereo
```

`.wav` output is IEEE float32 stereo at 44100 Hz; any other extension writes the
same samples raw. A fourth argument sets the chunk size in frames.

`v2play` is a real-time player with oscilloscope, spectrum, per-channel
meters, mute/solo and seeking. See [`examples/README.md`](examples/README.md).

```sh
build/v2play corpus/embedded/candytron.v2m
```

## Using the library

Link `libv2redux.a` and add `src/` to the include path. This reads a file and
renders it to the end:

```cpp
#include "v2redux.h"

#include <cstdio>
#include <vector>

int main(int argc, char **argv) {
  if (argc < 2) return 1;
  FILE *f = fopen(argv[1], "rb");
  if (!f) return 1;
  std::vector<unsigned char> bytes;
  unsigned char tmp[4096];
  size_t n;
  while ((n = fread(tmp, 1, sizeof tmp, f)) > 0) bytes.insert(bytes.end(), tmp, tmp + n);
  fclose(f);

  v2redux::Player p;
  if (p.open(bytes.data(), bytes.size()) != v2redux::Result::OK) return 2;
  p.setSongEnd(v2redux::Player::SongEnd::AfterTail);
  p.play();

  std::vector<float> buf(2 * 4096);          // interleaved L/R, 44100 Hz
  while (p.isPlaying()) {
    p.render(buf.data(), 4096);
    // ... send buf to an audio device or a file ...
  }
}
```

- `open()` copies the data. `play()` must be called before `render()`;
  before that, `render()` writes silence.
- `render()` is chunk-size invariant and never allocates. Non-finite samples
  are replaced by 0.
- `SongEnd`: by default `isPlaying()` turns false at the loop point (the last
  sequence event), which cuts off reverb tails and notes still held.
  `SongEnd::AfterTail` keeps rendering until the output has been quiet for
  500 ms or a time cap is reached, with a fade at the cap.
- `getChannelLevels()` returns per-channel peaks, `setChannelMask()` mutes
  channels, and `setChannelScopeCallback()` taps each channel's stereo signal
  in sample lockstep with `render()`.
- Each `Player` is independent. Different players may run on different threads;
  one player must not be used from two threads at once.

Details are in [`docs/REFERENCE.md`](docs/REFERENCE.md); `src/v2redux.h` is the
authoritative contract.

## Verifying the output

`ctest` runs unit tests and `corpus_hashes`, which renders the 18 songs in
`corpus/` and compares SHA-256 hashes with `test/baselines.sha256`. That checks
determinism only: the player reproduces its own earlier output.

Correctness is checked by `fidelity/sweep.py`, which renders each song through
the demo's own synth and through this player and compares the samples. It needs
the demo executables, which are not in the repository. Setup is in
[`fidelity/README.md`](fidelity/README.md) and [`oracle/README.md`](oracle/README.md).

## Corpus

`corpus/embedded/` holds songs carved from the demo executables, with source
and SHA-256 in [`corpus/embedded/PROVENANCE.md`](corpus/embedded/PROVENANCE.md).
The tools to carve and unpack them again, and where to download the demos, are
described in [`oracle/README.md`](oracle/README.md).

## Layout

```
src/        library, headers, v2dump
examples/   v2play real-time player
test/       ctest suite, determinism baselines
corpus/     test songs (not public domain, see below)
oracle/     the generic oracle that runs the demos' own synths; carve/unpack tools
fidelity/   whole-song comparison against the oracles
toolkit/    generators for the host-FPU tables
docs/       REFERENCE (API), ACCURACY (fidelity record), CONVENTIONS (coding rules)
third_party/ sokol headers, used by v2play only
```

## Licence and credits

The code in this repository is released under CC0. The V2 synthesizer was
written by Tammo "kb" Hinrichs, who placed it in the public domain; his notice
is kept in [`LICENSE`](LICENSE).

The songs in `corpus/` are not public domain and not relicensed. They are by
their original authors (Farbrausch / .theprodukkt), except `12dolls.v2m`,
which is "12 dolls for a december moon" by Dalezy (Scoopex & Triad), included
as a test vector. The songs in `corpus/embedded/` are carved from freely
distributed demos, with sources in
[`PROVENANCE.md`](corpus/embedded/PROVENANCE.md). `pzero_new.v2m` and
`v2_zeitmaschine_new.v2m` are format-v6 songs whose source is not recorded.
All are bundled only for testing. If you hold rights to a song and want it removed, open an
issue. See [`corpus/LICENSE`](corpus/LICENSE).
