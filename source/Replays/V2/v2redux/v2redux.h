// v2redux -- portable, version-native V2M player.
//
// Self-contained: depends only on the C/C++ standard library. Plays v2m files
// of any format version (0..6) natively: the loader detects the version by
// structural fingerprint, canonicalizes the patch data, and the engine
// switches its behavior deltas on the era (see v2eras.h).
//
// Determinism contract: same file + same seed + same compiled version range
// => bit-identical float32 output on every supported host. All
// transcendentals are project-owned (v2math.h); ordinary arithmetic is
// strict IEEE-754 binary32, matching the original x87 PC=24 rounding
// op-for-op. Build policy: NO -ffast-math, -ffp-contract=off, subnormals
// must not be flushed (open() verifies this at runtime).
// Exception: eras with RENDERFPU_PC64_CHOP (eras::werkkzeug1) use long double
// and host x87 f2xm1/fpatan on x86 GCC/Clang, and double elsewhere (up to
// 4.32e-7 apart on ino); the x87 last bit may differ between CPU vendors. See
// docs/ACCURACY.md#render-time-chop.
//
// Compile-time configuration:
//   V2_VER_MIN / V2_VER_MAX  -- supported format version range (default 0/6).
//                               Out-of-range gates constant-fold away.
//   V2_RONAN                 -- 1 (default): include the Ronan speech synth.

#ifndef V2REDUX_H_
#define V2REDUX_H_

#include <stddef.h>
#include <stdint.h>

#ifndef V2_VER_MIN
#define V2_VER_MIN 0
#endif
#ifndef V2_VER_MAX
#define V2_VER_MAX 6
#endif
// Ronan (speech synth), default ON. Speech songs (candytron, .kkrieger) route
// channel 15 through the Ronan vocal tract; with Ronan OFF that channel's raw
// glottal source leaks to the mix as noise. -DV2_RONAN=0 builds without Ronan
// and changes those songs' output. It covers Ronan only: the brullwurfel disk's
// own ch15 speech routine (BwSpeech) is always built.
#ifndef V2_RONAN
#define V2_RONAN 1
#endif

// Era + the eras:: catalog (the engine-identity coordinate the caller supplies
// when the file's format version under-resolves the build; see v2eras.h).
// Included AFTER the V2_VER_MIN/MAX defaults above so the ledger sees them.
#include "v2eras.h"

namespace v2redux {

enum class Result {
  OK = 0,
  BadFile,            // structurally invalid / not a v2m
  UnsupportedVersion, // detected version outside [V2_VER_MIN, V2_VER_MAX]
  FpEnvBroken,        // FP environment flushes subnormals (e.g. -ffast-math host)
};

// How Player::era() was chosen (Player::eraSource()).
enum class EraSource {
  Explicit,       // the caller passed a non-Auto Era (or a version 0..6)
  Table,          // Era::Auto() hit the sha256_nospeech exception table
  VersionDefault, // Era::Auto() fell back to the format-version default
                  // (v5 -> eras::v5public, otherwise Era::v(version))
};

// Display-only per-channel stereo scope callback (see setChannelScopeCallback).
// Called from render() in sample lockstep with the master output: the nframes
// of all calls during one render() sum to the frames requested. chStereo[ch]
// points to nframes interleaved (L, R) float32 pairs, or is nullptr when
// channel ch is off for that sub-block. Pointers are valid only during the
// callback.
using ChannelScopeCallback = void (*)(void *user,
                                      const float *const chStereo[16],
                                      uint32_t nframes);

struct PlayerImpl; // engine + sequencer + loaded song (one heap allocation)

class Player {
public:
  Player();
  ~Player();
  Player(const Player &) = delete;
  Player &operator=(const Player &) = delete;

  // Detect the file's format version, canonicalize, and prepare for playback.
  // The data is copied; the caller's buffer may be freed after open().
  //
  // era: which engine identity to render with.
  //   Era::Auto()  (default) -- look the song up in the sha256_nospeech table
  //                (v2eradb.h); on a hit use that demo's era, host x87 mode
  //                (Era::hostFpu) and Ronan shape (Era::ronanShape). Otherwise
  //                v5 -> eras::v5public, other versions -> Era::v(version).
  //                A non-default hostFpu or ronanShape on the Auto era wins over
  //                the table's (RONAN_SHAPE_12DOLLS on brullwurfel b1 drops its
  //                speech routine). To disable the table for a song, pass an
  //                explicit era.
  //   eras::xxx, Era::v(n), Era::v(n).with(..) -- used as given.
  // The resolved base version must lie within [V2_VER_MIN, V2_VER_MAX].
  Result open(const void *v2mData, size_t length, const Era &era = Era::Auto());

  // Back-compat overload: -1 = Era::Auto(); 0..6 = Era::v(n).
  Result open(const void *v2mData, size_t length, int forceBehaviorVersion);

  // Format version (0..6) detected by the last successful open().
  // After a failed open() with UnsupportedVersion, still reports what was
  // detected. -1 if nothing has been detected yet.
  int fileVersion() const;

  // Resolved Era actively used by the engine after open() (or Era::Auto()
  // before a successful open()).
  Era era() const;

  // How era() was chosen by the last successful open(). VersionDefault before
  // any successful open(). Display/diagnostics only.
  EraSource eraSource() const;

  // Short human label of the exception-table entry that matched (e.g.
  // "kkrieger (2004 beta)"), valid for the program's lifetime; nullptr unless
  // eraSource() == EraSource::Table. A caller hostFpu override on an Auto era
  // still reports Table. Name the resolved era with eraProfileName(era()) and
  // era().hostFpu with hostFpuName() (both in v2eras.h).
  const char *eraLabel() const;

  // Start playback at the given song position. Implies a full synth reset and
  // resets the SongEnd tail state.
  void play(uint32_t fromMs = 0);

  // true while the song is playing. When it goes false depends on setSongEnd():
  // by default at the loop point (the last sequence event; the synth tail may
  // still ring), in SongEnd::AfterTail after the tail has died away.
  bool isPlaying() const;

  // What isPlaying() == false means for a listener.
  enum class SongEnd {
    // Default. isPlaying() goes false exactly at the loop point (lengthMs()).
    // Reverb tails and notes that were never released are cut there. The tails
    // are still audible: -3 to -35 dB in the last 100 ms before the loop point,
    // measured over 69 ripped songs.
    AtLoopPoint,
    // After the loop point render() keeps producing the ring-out. isPlaying()
    // stays true until the stereo peak has been below -60 dBFS for 500 ms, or
    // until maxTailMs after the loop point. The last min(maxTailMs, 2000 ms)
    // before the cap fade out linearly while the tail has not ended. With
    // maxTailMs == 0 it ends at the loop point; with 0 < maxTailMs < 2000 the
    // fade covers the whole tail. After the end render() writes silence.
    // play(fromMs) at or after loop point + maxTailMs ends immediately. The end
    // is only known while rendering, not from lengthMs(). Output, fade and end
    // are chunk-size invariant.
    AfterTail,
  };

  // Select the song-end behaviour (default AtLoopPoint). maxTailMs only
  // matters for AfterTail. Takes effect from the next render(); not part of
  // the determinism contract of the default mode (AtLoopPoint is untouched).
  void setSongEnd(SongEnd mode, uint32_t maxTailMs = 15000);

  // Pull-render interleaved stereo float32 at 44100 Hz. Renders silence when
  // nothing is open/playing. Never allocates. Chunk-size invariant: any
  // partition of N frames produces identical bits. Non-finite (NaN/Inf)
  // samples, which the faithful synth core can produce (Werkkzeug1 in a
  // near-silent tail), are replaced by 0.0f; AfterTail counts them as silence.
  void render(float *stereoInterleaved, uint32_t frames);

  // Replaces the original's rdtsc seeding of oscillator noise and LFO
  // sample-and-hold. Default 0 (deterministic reference). Takes effect at the
  // next play(). Nonzero re-seeds every voice's oscillator noise and S&H
  // LFOs. The distortion has no seed.
  void setSeed(uint64_t seed);

  // ---- interactive control + display monitors (NOT part of the determinism
  // contract; the default all-audible mask leaves the reference render exact) --

  // Per-channel mute: bit ch set = channel audible (default: all 16 audible).
  // A muted channel still renders its voices and FX but feeds no output bus, so
  // unmuting is in phase. Persists across play(); takes effect on the next
  // render().
  void setChannelMask(uint32_t mask);

  // Active voice count per channel into dest[0..15]; returns the total across
  // all channels. dest must hold 16 ints. Display-only.
  int getChannelPoly(int *dest16) const;

  // Monotonic per-channel note-on counters into dest[0..15] (dest holds 16).
  // A rise in dest[ch] between two polls means a note was struck on channel ch
  // (counts even muted channels). Display-only.
  void getChannelNoteOns(uint32_t *dest16) const;

  // Song length in milliseconds: the loop point (the last sequence event; where
  // isPlaying() goes false in SongEnd::AtLoopPoint), derived from the sequence
  // timing WITHOUT rendering audio. Computed once by open() and cached: this is
  // a side-effect-free read, safe to call at any time and from any thread
  // (as long as no open() runs concurrently). 0 if nothing is open. Ring-out
  // after the loop point is not included; see SongEnd::AfterTail.
  long long lengthMs() const;

  // Per-channel output peak (0..~1+) into dest[0..15], measured since the last
  // call and then cleared (read-and-clear). Reflects each channel's loudness in
  // the mix, independent of its mute state. Display-only.
  void getChannelLevels(float *dest16);

  // Attach/detach (cb = nullptr) a display-only per-channel stereo scope tap.
  // Signal: each channel after its channel FX and channel volume, before the
  // reverb/delay sends and the master chain (whose compressor lookahead delays
  // the master relative to the scope). The channel's own AuxA/B receive is
  // already mixed in. Muting a channel does not change its own scope, but its
  // aux sends no longer reach other channels, so their scopes can change. Not
  // affected by the AfterTail fade.
  // chStereo[ch] is nullptr when channel ch is off. All channels are nullptr
  // when nothing is open, before play(), and in every render() call after the
  // AfterTail end. In the call where the tail ends the scope still delivers the
  // real signal to the end of the chunk, so that call depends on the chunk size.
  // Contract: invoked synchronously on the thread calling render(); the
  // callback must not call any Player mutator (open, play, setSongEnd,
  // setChannelMask, setChannelScopeCallback, ...). Persists across play() and
  // open(). The setter must not race render(): call it from the render thread
  // or while idle. Attached mid-play, the rest of the engine's current internal
  // frame (< 128 samples at 44.1 kHz; none for v0) reports nullptr.
  void setChannelScopeCallback(ChannelScopeCallback cb, void *user);

  // Canonical v6 V2M buffer for the currently opened song (v0..v6 files are
  // canonicalized on open()). The pointer stays valid until the next open() or
  // destruction. Returns nullptr (and sets *lengthOut = 0 if non-null) if
  // nothing is open.
  const uint8_t *canonicalData(size_t *lengthOut = nullptr) const;

private:
  PlayerImpl *impl_;
  int detectedVersion_;
};

// One-time FP environment self-check (also run by open()): verifies subnormal
// arithmetic is not flushed to zero. Exposed for embedders that want to fail
// fast at startup.
bool fpEnvironmentOk();

} // namespace v2redux

#endif // V2REDUX_H_
