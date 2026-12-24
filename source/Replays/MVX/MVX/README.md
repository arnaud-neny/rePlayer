# MVX – x64 port of `MVXLibrary.lib` (one source file per original `.obj`)

C++17 rendition of the "Realtime Buzz-based synthesizer" static library (Gargaj / Conspiracy). It is built from the Ghidra decompilation of the x86-only
`MVXLibrary.lib`, cleaned up, and **verified against the original x86 machine code**: the original library is run on Linux and its output is compared sample by
sample with the port. The source layout mirrors the library: every `.obj` has its own `.cpp` (+ `.h`). Modules that did not exist in the library are marked as
*extensions* below.

Goals, as agreed over the course of the project:

* work on x64 (and still on x86) with the output as close as possible to the original (target: low RMS against the reference WAV – in practice **bit-identical**);
* keep the structure of the library (one source file per `.obj`), and do not "fix" the original DSP behaviour;
* contain all state in an `mvxInstance` so several songs can be loaded and played in parallel;
* load any `.mvm` safely: every read is bounds-checked and a song that cannot be loaded makes `mvxSystem_LoadMusic` return **0**;
* real (not faked) Windows ACM code for the GSM 6.10 samples.

## Not ported (on purpose)

The audio-device layer is left out; the host application renders through `mvxMixer_Render` and plays the result itself:
`mvxSystem_InitWithGUID`, `_Init`, `_Play`, `_GetSync`, `_Stop`, `_DeInit`, `_Pause`, `_Resume`, `mvxRenderOffline`, and all `mvxSystem_Raw*`
(`RawInit`, `RawPlay`, `RawGetSync`, `RawSetSync`, `RawStop`, `RawDeInit`).

## API (`include/mvx.h`)

```cpp
mvxInstance* mvxInstance_Create();
void         mvxInstance_Destroy(mvxInstance*);                         // also frees a loaded song / the mixer
int          mvxSystem_LoadMusic(mvxInstance*, char* data, int size);   // 1 = loaded, 0 = rejected (nothing outside data[0..size) is read)
void         mvxSystem_FreeMusic(mvxInstance*);
void         mvxMixer_Init(mvxInstance*);   void mvxMixer_Render(mvxInstance*, float* out, int numsamples);   void mvxMixer_DeInit(mvxInstance*);
void         mvxSystem_Tick(mvxInstance*);  void mvxSystem_ClipBuffer(mvxInstance*, float* src, short* dst, int n);
```

`mvxInstance` is a plain struct whose fields are the former globals (`BPM`, `TPB`, `SamplesPerTick`, `MasterTick`, `NumMachines`, `ClipStart`, `SongLength`, `SongBytes`, …).
Read them, don't write them. `MVXCALL` is `__fastcall` on x86 only.

* **The song data is copied** by `LoadMusic`; your buffer need not outlive the call.
* **Parallel songs:** one instance must not be used from two threads at once; different instances are fully independent. The random generator, the
  oscillator / envelope / random tables and the ACM driver cache are per instance, so each song sounds exactly as it does alone.
* `mvxMixer_Render` accepts any number of samples (it renders in blocks).
* `tests/driver64.cpp` is a complete example (load, tick, render, convert to 16 bit).

## The loader and the `.mvm` variants (extension: `mvxSongFormat.*`)

The original loader trusted its input and read out of bounds on older files. The song format is always

`"MVM\0", BPM, TPB, i32 songLength, n, ids[n], order[n], nConnections, connections[3 × nConn]`, then the machine stream (master first).

The **machine columns are identical in every file; only the block headers differ**:

| | variants seen |
|---|---|
| master block | `[ticks][vol][tpb][bpm]` (3 sequences) **or** `[ticks][vol][tpb]` (2 sequences, no BPM changes) |
| machine header | `[clipStart u16][clipEnd u16][ticks u16][tracks u8]` (7 bytes) **or** `[ticks u16]` only (legacy: always active, 1 track) |
| end of file | complete; **or** *trailing zero bytes stripped* (the original only worked because the memory after the song happened to be zero); **or** followed by *unrelated payload* (`invoke.mvm` has 33 910 extra bytes after the last machine, which the original never reads) |

`mvxSongFormat_Normalize` tries every combination and keeps the one that explains the file best, then produces a **canonical, zero-restored copy** (3 master sequences,
7-byte headers, 16 bytes of slack) that the rest of the loader walks without further checks.

* Zero-stripped files may need implicit zero bytes: at most 10 % of the file (16 KiB minimum). The real files need 0.1–4.4 %.
* Bytes left over after the last machine are accepted only when the parse is **plausible**: the master and every machine have either ≤ 1 tick or exactly `SongLength`
  ticks, as in every real song. Plausible parses win over implausible ones, then the cheapest wins. `mvxInstance::SongBytes` reports how many bytes the song occupies;
  the rest is ignored.
* It **rejects**: files that are too short; header / connection list beyond the data; machine 0 not the master (or a second master); unknown machine ids; machine-order
  or connection indices ≥ the machine count; BPM or TPB of 0 (also inside the master sequences – they are divisors); more than 10 tracks on the machines that keep
  10-entry arrays; sample slots ≥ 10; streams that would need more implicit data than allowed.
* The walk in `mvxSystem_LoadMusic` must consume exactly the validated song, otherwise everything is freed and 0 is returned.

| file | variant | implicit zeros restored | machines without tick data |
|---|---|---|---|
| 73 | 3 seq / 7-byte | 1 215 | – |
| 4players.de teaser | 3 seq / 7-byte | 2 893 | Flange, Disto (last two) |
| memento | 3 seq / 7-byte | 2 370 | Flange, EQ, Delay, Disto, Flange (last five) |
| plural | 3 seq / 7-byte (Sampler) | 2 685 | EQ, Flange |
| the prophecy | 3 seq / 7-byte | 4 046 | Disto, Delay (last two) |
| trash – grime final | 3 seq / 7-byte (Sampler) | 12 480 | – |
| buenzli 13 invitation | **2 seq** / 7-byte | 3 455 | – |
| beyond | **2 seq / 2-byte (legacy)** | 0 | – |
| invoke | 3 seq / 7-byte | 0 (+ 33 910 unrelated trailing bytes ignored) | – |

Row sizes per machine come from the library's 26-entry `mvxMachineDataSize` table (`mvxMachineList.*`): `base + perTrack × tracks`. Machines without per-track data
(Drum, Disto, Sweep, Filter, Delay, Flange, EQ) always use one track.

**Machines without tick data.** In four songs the last machines have all-zero headers (0 ticks): no settings at all, yet they are wired into the signal chain. The
original ran them on *uninitialised* heap memory – a Delay with time 0 divides by zero and **crashes the original x86 library on `memento`** (verified). The port makes
such a machine **transparent** (`mvxPlug_Bypass.h`, extension). Delay / Glitch machines that *do* have data and set a zero divisor still crash, exactly like the original.

**Offline conversion:** `python3 tools/mvm_upgrade.py in.mvm [out.mvm] [--bypass-empty]` reports the detected variant and writes the canonical layout, which the original
library can also load (unrelated trailing data is kept). `--bypass-empty` replaces tick-less machines by a Filter in mode 0, an exact pass-through, so the original library
behaves like the port. The script is a transcription of the C++ loader and is cross-checked byte-for-byte against it (`tests/normalize.cpp`) on every song.

## What was cleaned up in the Ghidra output

Everything below was found by running the original and the port side by side. The bit-exact result depends on it:

* **Lost call arguments** – Ghidra drops the arguments of `pow`, `fmod`, `__ftol3` and similar x87 helpers; they were recovered from the disassembly.
* **Hidden constants and initial values** – e.g. the random generator seed (`holdrand = 1`), `MasterVolume = 0xFE`, the row-size table read through a `type_info` symbol,
  the note-frequency tables, float constants shown as `___real_…`.
* **Operator association and rounding** – `a + (b + c)` groupings (Monsta mix, Reverb), integer ops hidden in float-looking code (GrainDLS `count − 3`), the grain's own
  `active` byte as the GetEnvelope flag.
* **x87 extended precision** – where the original multiplies and adds in 80 bit (mixer multiply-add, Drum pitch, EQ boost branch) the port uses `double` with a single
  final rounding, which reproduces the x87 result bit for bit.
* **Statics → per-instance state** – every former static/global (`mvxSystem_Machines`, random generator, oscillator / random / envelope tables, ACM driver id, mixer
  buffer pool, "touched" flags) moved into `mvxInstance` / `mvxContext`; all machines that use shared services take a leading `mvxContext*` constructor argument.
* **Bugs found by the full 0..254 parameter sweep** – an EQ boost-branch rounding difference (parameters ≥ 0x80) that the usual 0..127 range hid.
* **x64 guards removed** – the Delay/Glitch divisions, BPM×TPB and the Chorus voice cap are gone (BPM and TPB are validated at load instead; Chorus allocates delay lines
  on demand, identical sound for ≤ 6 voices).
* **ACM** – `mvxACMDecompress` uses the real `<msacm.h>` API (driver lookup cached per instance, `cbStruct = sizeof`, local `WAVEFORMATEX`). It is compiled in on Windows only.

## Verification (all run on the final code)

| test | result |
|---|---|
| **All 9 songs**, 30 s each: port loading the original file vs the **original x86 library** loading the canonical file (`tests/compare_songs.py`) | **9 / 9 bit-identical** |
| 73.mvm, full 214 s | port == original x86 on every sample |
| 73.mvm vs the supplied 73.wav (first 5 s) | RMS(difference) = 0, 434 540 / 434 540 samples identical |
| 17 machines × 8 random songs, standard parameters | 136 / 136 identical |
| the same with the **full parameter range 0..254** | all identical |
| 17-machine graphs, `ClipBuffer`, Sampler / Grain / GrainDLS (43 songs) | all identical |
| loader fuzz: ~5 000 truncated / corrupted variants, targeted header corruptions, 20 000 random bytes appended after a song, exactly-sized heap buffers, ASan + UBSan + leak check | 0 failures; invalid headers all rejected |
| 16 simultaneous instances on 16 threads + interleaved instances, ThreadSanitizer | no races; every result identical to the isolated render |
| Python converter vs C++ normaliser | byte-identical on all songs |

How the reference works: the original x86 COFF `.lib` is unpacked and converted to ELF32, with the three `fs:[0]` SEH sequences NOP'd and REL32 addends fixed, linked with
small freestanding stubs for the x87 `sin/cos/pow/atan/fmod`, `_ftol3/_dtol3`, `new/delete`, `memset/memcpy` and fake ACM/file APIs, and run natively as `ref32`
(`verification/build_reference.py`).

```
./build.sh test && python3 verification/build_reference.py MVXLibrary.lib
python3 tests/regression.py && python3 tests/audio_machines.py && python3 tests/compare_songs.py DIR_WITH_MVM [seconds]
./build.sh sanitize        # build/test_loader DIR (fuzz, ASan+UBSan)   build/test_instances DIR [seconds] (parallel, TSan)
python3 tests/compare_wav.py song.mvm preview.wav build/mvx_test64     # RMS against a reference WAV
```

## Notes and limits

* **Not tested:** the real Windows ACM / GSM 6.10 decode and real `gm.dls` (the verification uses the same byte-copy / generated-file stand-ins on both sides, so the
  *sample audio* of `plural` and `trash` is the stand-in's output – the engine around it is what is verified); an MSVC build; an x86 build of the port.
* **Strict IEEE float semantics are required** (`/fp:precise`, `-ffp-contract=off`; never `/fp:fast`).
* **Reading past the end of the song.** A zero-stripped file leaves some machine columns (usually the last machine's last note columns) incomplete. The original read
  whatever happened to follow the buffer; the port reads zeros. If a stripped song's last machine has notes in the missing columns, the original may therefore play
  *extra* sound that the port does not: this was seen at the end of `73.mvm` (machine 8, ticks ≈ 537–560) – the original's extra tone came from uninitialised memory
  padding, not from the file, and cannot be reproduced. To reproduce a specific padding for a test, pass a larger buffer: bytes inside `size` are always read as they are.
* **Trailing payload:** a song followed by unrelated bytes loads if the song itself parses plausibly; a corrupt file that happens to parse plausibly would also load.
* **Implicit zeros cannot be told apart from a slightly truncated download:** a song cut off within the last ≈ 10 % loads with a silent tail rather than failing.
* Each load re-seeds the random generator, so a song always sounds like the original's first load.

## Building

Windows (MSVC): `cl /std:c++17 /O2 /fp:precise /EHsc /D_CRT_SECURE_NO_WARNINGS /Iinclude /Isrc src\*.cpp tests\driver64.cpp /Fe:mvx_test.exe msacm32.lib` (or CMake).
Linux / macOS: `./build.sh` – ACM does not exist there (`mvxWin_portable.*` makes ACM samples decode to silence; `MVX_SYSTEM_DIR` and `MVX_NO_PORTABLE_ACM` control the
portable layer).

## Layout

```
include/mvx.h          public API (mvxInstance)
src/mvx*.cpp/.h        one pair per original .obj (87 files)
                       extensions: mvxSongFormat (generic loader), mvxPlug_Bypass.h, mvxContext.h, mvxInstance.h, mvxTypes.h, mvxWin*.h/.cpp
tools/mvm_upgrade.py   convert any variant to the canonical layout (optionally --bypass-empty)
tests/                 driver64, regression, audio_machines, compare_songs, compare_wav, test_loader (fuzz), test_instances (parallel), normalize, gensong, acm_fake
verification/          build_reference.py + stubs: runs the ORIGINAL x86 library on Linux for the comparisons
```
