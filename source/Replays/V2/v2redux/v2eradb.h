// v2eradb -- accurate Era::Auto() resolution via format-version default +
//            verified sha256_nospeech exception table.
//
// Format version alone under-resolves two real-world build families:
//   1. Format v5: 59/60 ripped v5 demos and 263/274 Modland v5 files run on
//      the 2004+ fastsin/fastatan engine, while only a
//      small set of 2002-2003 pre-kkrieger Farbrausch releases (fr-030
//      Candytron, fr-028 Brullwurfel, fr-024/027/029, etc.) use the native
//      fsin/fpatan `eras::candytron` engine. Unknown v5 files default to
//      `eras::v5public` (that engine with the fist Ronan pow of the public
//      VSTi and third-party tools); the fprem pow (`eras::kkrieger2004`) is
//      reserved for the builds proven to use it: candytron, kkrieger beta and
//      ino/Werkkzeug1 (muddle), which have DB entries or their own eras.
//   2. Format v6: standard public releases use `eras::release2004`, while 5
//      known Werkkzeug3 / tidex / fr-048 / fr-052 / ELEKTROSPACK / Short Stuff
//      tracks ship the pre-Moog, pre-DCF, POLY=32 `eras::werkkzeug3` hybrid
//      (two of them compiled without Ronan).
//
// Resolution order for `Era::Auto()`:
//   1. Hash raw v2m bytes `[0 .. nospeechSize)` (up to the end of the patch
//      block, invariant to stripped/reattached speech trailers) with SHA-256
//      and look up `kEraExceptions[]`.
//   2. Otherwise: format v5 defaults to `eras::v5public`; all other
//      versions resolve to `Era::v(detectedVersion)`.

#ifndef V2ERADB_H_
#define V2ERADB_H_

#include "v2eras.h"
#include "v2sha256.h"

namespace v2redux {
namespace detail {

struct EraException {
  const char *sha256Hex; // 64 lowercase hex chars of sha256_nospeech
  Era era;
  const char *label;     // short human label (Player::eraLabel(), player UIs)
};

inline constexpr Era kWerkkzeug3NoRonan =
    eras::werkkzeug3.with(DELTA_NO_RONAN_CHANNEL, Era::Old);

inline constexpr Era kBrullwurfel = eras::brullwurfel.withHostFpu(HOSTFPU_PC53_CHOP);

// Verified sha256_nospeech exception table (35 entries):
//   -  5 early pre-2004 format-v5 Farbrausch songs using eras::candytron
//        (josie final also carries its traced host x87 mode; fr-024/fr-029 PC53 chop)
//   - 10 songs of the fr-028 brullwurfel musicdisk (eras::brullwurfel + PC53 chop;
//        ch15 Ronan routing off; b1 adds the disk's own ch15 speech routine)
//   - 12 traced corpus demo songs carrying their host x87 mode: fr-022 final
//        and fr-027 (eras::fr022), fr08, flybye, fr014, fr-022 party, farbomat,
//        fr019, kkrieger, 12dolls, fr-044, fr-041 debris
//   -  2 Werkkzeug1 songs (ino, muddle; eras::werkkzeug1)
//   -  5 format-v6 hybrid songs using eras::werkkzeug3 (2 without Ronan)
//   -  1 v6 song on a host with a non-default x87 CW (applied mediocrity)
inline constexpr EraException kEraExceptions[] = {
  // --- v5 pre-2004 native-fsin/fpatan (eras::candytron) --------------------
  // V2/KB/fr-030 candytron - josie (final).v2m / demo #3319 / corpus candytron
  // traced host x87 CW 0x143f (PC24, round-down)
  { "435908cc6e3bf54ea75e799351d4d9497ddb7a706d42a0f4ec24f03fc8d50d05",
    eras::candytron.withHostFpu(HOSTFPU_PC24_DOWN), "fr-030 candytron - josie (final)" },
  // V2/KB/fr-030 candytron - josie.v2m (alt/party)
  { "58985f2b89d806f8a2392a24cabe4276c75316711acd12116573eec690a10477", eras::candytron, "fr-030 candytron - josie (alt/party)" },
  // The songs of the fr-028 brullwurfel musicdisk (2002-09) play on that disk's
  // own engine, eras::brullwurfel, under its host CW 0x1e3f (WinMain fldcw @0x40270b,
  // PC53 chop). Songs authored on other demos but present as v5 files only on this
  // disk (b1 b3 b7 b9, b11) are mapped here too; b8/b10 (fr-022 final, fr-027) stay
  // below with their own demos. Bit-exact vs the disk's engine (per-song flag clear)
  // for b0 b2..b7 b9 b11; b1 has its flag set, see below. b11 is in the image
  // but not in the disk's 11-entry song table (header flag byte 0).
  // corpus/embedded/brullwurfel.v2m (disk song b0, fr08 loader)
  { "c1dba404c8c7cef090cc834f78d14b8927eb958f8a02d593d6941f01afd16524", kBrullwurfel, "fr-028 brullwurfel (2002-09)" },
  // b1: fr08 main. The only song whose table flag byte (song table @0x408048, bit 0,
  // copied to [0x55ee70] @0x401c9e) is set, so the disk runs its own ch15 speech
  // routine (phoneme sequencer + speech filter @0x405701) on it
  // (RONAN_SHAPE_BRULLWURFEL, v2core.cpp BwSpeech). Bit-exact vs the flag-set disk.
  { "ef1d8db85b5824151b00ca737102cc35a8ce8b8b899e4c07978dcc19edfda317",
    kBrullwurfel.withRonanShape(RONAN_SHAPE_BRULLWURFEL), "fr-028 brullwurfel: fr08 main (ch15 formant routine)" },
  // b3: fr010 main (sanxion remix)
  { "a8983815b49c98b606411be4c840377e571e59789e7b4eb5dab351b002953dbc", kBrullwurfel, "fr-028 brullwurfel: fr010 main (sanxion remix)" },
  // b7: fr019 main (party version track)
  { "877a8fa7821f30ee783278c5a55527b656f185404048228da3003c59a5c42246", kBrullwurfel, "fr-028 brullwurfel: fr019 main" },
  // b9: fr022 main
  { "146717148dfe61fada2ed6349f9a664d85d93dd16d602402ac66e25179d2bd22", kBrullwurfel, "fr-028 brullwurfel: fr022 main" },
  // V2/KB/fr-024 welcome to ... (breakpoint 2003).v2m / corpus fr024
  // traced host x87 CW 0x1e3f (PC53, chop; fldcw in the demo)
  { "47e8e1fef57875b68ec7f83a0a3dfcaa99c36e4f485e1d055775f4052cc29103", eras::candytron.withHostFpu(HOSTFPU_PC53_CHOP), "fr-024 welcome to... (breakpoint 2003)" },
  // V2/Wayfinder/fr-029 dopplerdefekt.v2m / corpus fr029
  // traced host x87 CW 0x1e3f (PC53, chop; fldcw in the demo)
  { "3ac8e1d03ec120ea5f5c3b97e6d449accf87b6dbaf8b8853935ac4293ecf02dc", eras::candytron.withHostFpu(HOSTFPU_PC53_CHOP), "fr-029 dopplerdefekt" },
  // V2/KB/fr-011 picknick in the meadows (brullwurfel edition).v2m
  { "4d832c6bf11b731fe737f7634dd43012d3b842bafc550a9c4eb0c9fd29321895", kBrullwurfel, "fr-011 picknick in the meadows (brullwurfel ed.)" },
  // V2/KB/fr-013 flybye - loader (brullwurfel edition).v2m
  { "7552d17ab21ded30329a3773cbd3b7c1150b7258d187c7792aa38cb82153e9e3", kBrullwurfel, "fr-013 flybye - loader (brullwurfel ed.)" },
  // V2/KB/fr-013 flybye - main (brullwurfel edition).v2m
  { "7e1bd8f6ddd1cc735699a20a5f215336815daf08b695a5fc068aacadd31d61ac", kBrullwurfel, "fr-013 flybye - main (brullwurfel ed.)" },
  // V2/Wayfinder/fr-014 garbage collection - main (brullwurfel edition).v2m
  { "9ab4e1bce8a11a4c9bda54b28c5fcfd5131631ea00168ddc14e30859bc3eca1e", kBrullwurfel, "fr-014 garbage collection (brullwurfel ed.)" },
  // V2/Wayfinder/fr-021 (unreleased) - main.v2m
  { "0a44163441f4e8774519ef30caa4a227b252d8b0bbfbb26f1c66587c55a51236", kBrullwurfel, "fr-021 (unreleased)" },
  // V2/Yoda/fr-minus-03.2 rausch-o-mat.v2m
  { "38987919927d02f1675703d816437591878a02ff8eaaff914ad3e4a41433947c", eras::candytron, "fr-minus-03.2 rausch-o-mat" },

  // --- traced demo songs carrying the host x87 mode of their demo image ----
  // (corpus/embedded/*.v2m; same Era the fidelity/portrender named profile uses)
  // fr-022 final (ein.schlag) and fr-027 (out of the blue): early-v5 old core
  // (eras::fr022), CW 0x007f (PC24 nearest). Both whole-song exact vs their own
  // engines (fidelity/sweep.py).
  { "4ce6bfb2bf0034991c1bf092b888c1d603812b2a747d40981daa5caa4e1de9a3",
    eras::fr022.withHostFpu(HOSTFPU_PC24_NEAREST), "fr-022 ein.schlag (final)" },
  { "8f790c6f848639be744a8e898024c87e5807de67f3e6be39baf8a7efb999d6c4",
    eras::fr022.withHostFpu(HOSTFPU_PC24_NEAREST), "fr-027 out of the blue" },
  // fr08: CW 0x007f (D3D8 default, PC24 nearest)
  { "4df75114e21d2beac45ce80fb83323efcef854cefae7e3b90214a18598d86183",
    eras::fr08.withHostFpu(HOSTFPU_PC24_NEAREST), "fr-08 .the .product" },
  // flybye: CW 0x1e3f (PC53, chop)
  { "db22c64427d1402f43c20fd750b1e2baf93172e5937a16991e9e6ccb19ad46dd",
    eras::flybye.withHostFpu(HOSTFPU_PC53_CHOP), "fr-013 flybye" },
  // fr014: CW 0x1e3f (PC53, chop)
  { "f9a2c7618dddc591486511073cbd42b4f241057b6052b7a98f097b7492129beb",
    eras::fr014.withHostFpu(HOSTFPU_PC53_CHOP), "fr-014 garbage collection" },
  // fr-022 party version (v3, fr-022.zip): the fr014 engine; one fldcw 0x1e3f
  // (PC53, chop) at 0x40dfb5. Bit-exact vs its own engine (fidelity/sweep.py).
  { "527d549d71ea71d9a49d1e9c2bf3ad836810d720a0b4e1175cfaa213cbd60c5b",
    eras::fr014.withHostFpu(HOSTFPU_PC53_CHOP), "fr-022 party version" },
  // fr-minus-03 farbomat (v3, fr-minus-03-party.zip): the fr014 engine; no fldcw,
  // D3D8 default CW 0x007f (PC24 nearest). Bit-exact vs its own engine.
  { "2a3f68e4c57f135074a606a1e93d4f9e714ce87c95abf49de5a5bf20c712f8c4",
    eras::fr014.withHostFpu(HOSTFPU_PC24_NEAREST), "fr-minus-03 farbomat" },
  // fr019: CW 0x007f (D3D8 default, PC24 nearest)
  { "b59222ad81405fe30a82c74dfa6fd4a687af02db752dda8113f8f4b0d68fc43e",
    eras::fr019.withHostFpu(HOSTFPU_PC24_NEAREST), "fr-019 (traced demo)" },
  // kkrieger (beta, v5 default engine): CW 0x143f (PC24, round-down)
  { "764d82ed520e40583f6b507cb7a6aeee73d2005dd9c834ed683261d5a8214055",
    eras::kkrieger2004.withHostFpu(HOSTFPU_PC24_DOWN), "kkrieger (2004 beta)" },
  // 12 dolls for a december moon (Breakpoint 2005): CW 0x027f (Win32 default, PC53 nearest)
  { "702a4c42c17e672bfa416d651a9564e849cfc7771ae0d094e979f5de1ea370cf",
    eras::v5public.withHostFpu(HOSTFPU_PC53_NEAREST).withRonanShape(RONAN_SHAPE_12DOLLS),
    "12 dolls for a december moon" },
  // fr-044 patient zero (Simulaatio 2005, music Melwyn + LB; kkrunchy_k7): the
  // kkrieger 2004 engine. The host sets CW 0x103f (PC24 nearest, same as 0x007f) itself:
  // `fldcw` @0x817330 (and @0x8165ec) in the player-start handler 0x816fb3, before
  // Open 0x803565 / Play 0x8034a0 reach synthInit and SetGlobals. Bit-exact vs
  // its own engine incl. the NaN tail (ch11 channel comp, from 228.3 s).
  { "8486df7dd11aeb7fb449203b423e8599239e16db09cdaa93add482a1b4ea122f",
    eras::kkrieger2004.withHostFpu(HOSTFPU_PC24_NEAREST), "fr-044 patient zero" },
  // fr-041 debris (farbrausch, Breakpoint 2007; kkrunchy_k7, image base 0x790000):
  // the v6 release2004 synth with the old rdtsc seeding (render 0x807ad4,
  // ProcessMIDI 0x807ecb, SetGlobals 0x808196, pool 64). The host runs `fldcw`
  // 0x103f (PC24 nearest) at 0x839dbf before the main-tune Start at 0x839eb4.
  // Bit-exact vs its own engine over the whole song (429.4 s) plus its tail
  // (fidelity/sweep.py renders >= 435 s).
  { "b8deaba64a37aafd4ffd96b292410c1bee47ce83c527e1048e3083380b03abbe",
    eras::release2004.with(DELTA_RDTSC_SEED, Era::Old).withHostFpu(HOSTFPU_PC24_NEAREST),
    "fr-041 debris" },

  // --- Werkkzeug1 v1200 player (no voice Note mod source) ------------------
  // Quite - ino (DiHALT 2010, pouet 55300): D3D9 CreateDevice without
  // FPU_PRESERVE -> CW 0x007f at setup (PC24 nearest). Its render entries run
  // PC64+chop, carried by eras::werkkzeug1 (docs/ACCURACY.md#render-time-chop). The
  // song is not in the repo.
  { "d7968953047585d7bbc44299aec44c3eb67c46b918510b2ce0f0ae3b6e51ea84",
    eras::werkkzeug1.withHostFpu(HOSTFPU_PC24_NEAREST), "ino (Quite, DiHALT 2010)" },
  // Dafunk "muddle in the artificial universe": host code byte-identical to ino
  // (0x1001000-0x1100000 except one title char); D3D9 CreateDevice flags
  // 0x40/0x20 without FPU_PRESERVE -> CW 0x007f at setup, render entries run
  // PC64+chop like ino's.
  { "6c485d9830e892387d6c1f97c287038e0bbe15760ee7bd97b10a5e9db5a77d03",
    eras::werkkzeug1.withHostFpu(HOSTFPU_PC24_NEAREST), "muddle in the artificial universe (Dafunk)" },

  // --- v6 Werkkzeug3 / tidex hybrids (eras::werkkzeug3) --------------------
  // V2/Groovemasta 04/elektrospack.v2m / demo #2716 (8f33b0abf340, Ronan ON)
  { "edd4c4bbcb9f30b0767402916961095648b8b797e299ac47b652b2961213897f", eras::werkkzeug3, "ELEKTROSPACK (Werkkzeug3 hybrid)" },
  // V2/Wayfinder/short stuff.v2m / demo #3940 (6447b96ad9d4, Ronan ON)
  { "9d80fd9ece718e2b5cfb4bbc9b8e987144e9f3611b0f69c684618c70aa7252f6", eras::werkkzeug3, "Short Stuff (Werkkzeug3 hybrid)" },
  // V2/Quickyman/tristar bp2008 - unsuspecting.v2m / demo #4824 (8f33b0abf340, Ronan ON)
  { "42b86a232715ead6dbd7e4d1e34e8ddc542b0acf405bcc462fb50ab1934f433c", eras::werkkzeug3, "tristar bp2008 - unsuspecting (Werkkzeug3 hybrid)" },
  // V2/Wayfinder/fr-052 platinum.v2m / demo #54286 (1a0732f9b106, Ronan OFF)
  { "f27703f59238bf4051e230bdfda1de5dcb37e42f414ae5e68e38c2bad33675d5", kWerkkzeug3NoRonan, "fr-052 platinum (Werkkzeug3 hybrid, no Ronan)" },
  // V2/Melwyn/fr-048 precision.v2m / demo #82694 (1a0732f9b106, Ronan OFF)
  { "b616826cd4144f47da6f38798a4b51ca3afe8e0d75520054f52720149130fe01", kWerkkzeug3NoRonan, "fr-048 precision (Werkkzeug3 hybrid, no Ronan)" },

  // --- v6 release2004 core, non-default host CW ----------------------------
  // kakiarts "applied mediocrity" (OpenGL host). The host never calls fldcw
  // around setup (only render/ProcessMIDI do, @0x41aa5b/0x41ae6f), so the
  // Win32 default CW 0x027f applies (PC53 nearest). Confidence moderate: a GL
  // ICD could change it. Ronan runs the public 1.5 core's LIGHT CC4 reset
  // (@0x418229), which eras::release2004 carries.
  { "2c38106b8b8b158b5e0b4bf9a536626180e0e1fa0c5429e8735907d27e8708d7",
    eras::release2004.withHostFpu(HOSTFPU_PC53_NEAREST), "kakiarts - applied mediocrity" },
};

inline bool lookupEraByDigest(const uint8_t digest[32], Era &out,
                              const char **labelOut = nullptr)
{
  for (const EraException &e : kEraExceptions) {
    if (hexEqualsDigest(e.sha256Hex, digest) && behaviorVersionValid(e.era.base)) {
      out = e.era;
      if (labelOut) *labelOut = e.label;
      return true;
    }
  }
  return false;
}

// labelOut (optional): set to the table entry's label on a hit, else nullptr.
inline Era resolveAutoEra(int detectedVersion, const void *rawV2m, size_t nospeechSize,
                          const char **labelOut = nullptr)
{
  if (labelOut) *labelOut = nullptr;
  if (rawV2m && nospeechSize > 0) {
    uint8_t digest[32];
    sha256(rawV2m, nospeechSize, digest);
    Era matched = Era::Auto();
    if (lookupEraByDigest(digest, matched, labelOut))
      return matched;
  }
  if (detectedVersion == 5)
    return eras::v5public;
  return Era::v(detectedVersion);
}

} // namespace detail
} // namespace v2redux

#endif // V2ERADB_H_
