// v2eras -- THE behavior-delta ledger of the portable V2 player.
//
// Every known engine-behavior difference between the year-2000 synth (v2m
// format v0, fr08) and the 2004 synth (format v6, synth.asm) is one row
// here: at which format version the OLD behavior flipped to the NEW one, and
// how we know. Engine code never compares versions directly; it asks
// oldBehavior(DELTA_X, version).
//
// Evidence levels:
//   PROVEN   -- verified against a period binary (addresses in the row).
//   ANCHORED -- the parameter version tables (sounddef.h) imply the feature's
//               introduction version.
//   ASSUMED  -- no binary pins the flip; the value is a proxy, listed in the
//               threshold notes below.
//
// Some rows need no engine gate because the loader's canonical defaults make
// the modern code an exact no-op for old files ("default-handled"). They stay
// listed so the ledger is complete.

#ifndef V2ERAS_H_
#define V2ERAS_H_

#include <stdint.h>

// V2_VER_MIN / V2_VER_MAX: the compiled format-version range. Defined by
// v2redux.h, but this header is also pulled in stand-alone by the engine
// (v2core.cpp), so default them here too -- self-contained, no include cycle
// with the public header (which now includes US, for the Era type below).
#ifndef V2_VER_MIN
#define V2_VER_MIN 0
#endif
#ifndef V2_VER_MAX
#define V2_VER_MAX 6
#endif

namespace v2redux {

enum V2Delta {
  // --- engine-structure deltas (all proven at the endpoints) ---------------
  DELTA_ENV_CURVES = 0,    // env attackmul -11/128 + dec/rel via calcfreq x10
                           // (calcfreq2/x11 did not exist in 2000)
  DELTA_FRAME256,          // control frame 256 samples (2004: 128); implies
                           // volramp coeff 1/256 and env/LFO tick rate; LFO
                           // freq without the modern 0.5x compensation
  DELTA_ENV_CLAMP_SUSREL,  // the val<=2^-13 ->OFF clamp only in SUSTAIN/
                           // RELEASE (2004 added the DECAY runout check);
                           // -> v0 envs decay into subnormals while gated
  DELTA_OSC_BOXFILTER,     // tri/saw/pulse = 4x-oversampled numeric box
                           // filter (2004: analytic OSM convolution)
  DELTA_NOISE_LCG_MSVC,    // noise LCG x214013+2531011 (2004: x196314165+
                           // 907633515) + the 2000 16-bit float recurrence
  DELTA_NATIVE_FSIN,       // osc/LFO sine = native fsin (2004: fastsin poly)
  DELTA_NATIVE_FPATAN,     // overdrive waveshaper = native atan (2004:
                           // fastatan rational poly)
  DELTA_OSC_FREQ_CONST,    // osc base freq = baked 3185015.0 (2004: computed
                           // from fcoscbase at runtime; SR-flexible)
  DELTA_NO_DCOFFSET,       // fcdcoffset (2^-18 denormal bias) absent
                           // everywhere (SVF, voice mix, chorus in, delay/
                           // reverb in)
  DELTA_CRUSHER_SPLIT_GAIN1,// bitcrusher renders (in*gain1)*(32768/x) as two
                           // muls; 2004 folds gain1 into crush1 at set
  DELTA_PGMCHANGE_V0,      // PGM change: no same-program early-out + resets
                           // ctl7 (chan volume) to 127
  DELTA_TICK_BEFORE_SET,   // frame control order TICK then SET: sub-objects
                           // step with the PREVIOUS frame's params
  DELTA_SUBFRAME_RENDER,   // render in sub-frame chunks with trailing-edge
                           // control tick (mid-frame note-on voice/chorus
                           // phase + control-edge facets)
  DELTA_NO_VOICE_DCF,      // per-voice DC filter absent (voice = osc->flt->
                           // dist->volramp only)
  DELTA_NO_MASTER_DCF,     // master DC filter absent (mix -> lc/hc EQ direct)
  DELTA_NO_MOOG,           // VCF modes 6/7 (MoogL/H) alias to passthrough
  DELTA_KEYSYNC_OSC_ONLY,  // noteOn keysync has no full-resync path: ANY
                           // keysync != 0 only zeros the osc phase counters
                           // (SYNC_FULL collapses to SYNC_OSC; noise/LFO/
                           // filter state RESUMES on re-trigger)
  DELTA_RVB_E_FULLPREC,    // reverb set: e = sqr(64/(revtime+1)) with the
                           // quotient kept at full precision through the square
                           // and no SRfclinfreq factor (2004: SR flexibility,
                           // 1.0 at 44100). Derived from the oracle harness's
                           // default CW (PC64), which no demo host used, so
                           // an Era::hostFpu mode overrides this row for the
                           // global reverb.
  // --- feature-introduction deltas (anchored by the param tables) ----------
  DELTA_NO_COMP_BOOST,     // channel dcf1/comp/boost/dcf2 + global sum comp
                           // absent (no code in the v0 binary)
  DELTA_NO_AUX_BUSSES,     // AuxA/B busses absent (default-handled: rcv/send
                           // gains canonicalize to 0)
  DELTA_NO_RVB_LOWCUT,     // reverb low-cut stage absent (ENGINE-GATED, not
                           // default-handled: the canonical global defaults
                           // give pre-v4 files a NONZERO lowcut param, so the
                           // 2004 hpf stage would be a real extra filter)
  DELTA_CC6_HICUT,         // MIDI CC6 on channel 15 also sets the master high-cut
                           // hcfreq = sqr((val+1)/128). Present at v0 (fr08
                           // ProcessControlChange @0x40bded) and v5 (candytron
                           // ".FAKE 2 : Lowcut!"); removed in the 2004 asm.
  DELTA_RDTSC_SEED,        // osc-noise seed from rdtsc (0 under the pinned-rdtsc
                           // convention); 2004: fixed seed table {0xdeadbeef,
                           // 0xbaadf00d,0xd3adc0de}. NOT the LFO S&H seed: that
                           // is rdtsc (-> 0) in every era, v6 included. Old at v0 (fr08
                           // syOscInit/syLFOInit) and v5 (candytron syOscInit
                           // @0x41dc99). Independent of DELTA_NOISE_LCG_MSVC.
  DELTA_NO_FM_OSC,         // osc mode 5 (FM sine) absent: the 2000 oscjtab
                           // (fr08 image @0x40a565) maps modes 5/6/7 to OFF.
  DELTA_NO_CHAN_DCF,       // channel dcf1/dcf2 DC filters absent: the v5
                           // syChanProcess is comp -> boost -> dist/chorus ->
                           // sends with no DC filter stage.
  DELTA_POLY_16,           // voice pool is 16, not bigger. With DELTA_POLY_32
                           // this gives the pool size 16/32/64 (voicePoolSize()).
                           // A dense song saturating the period pool makes the
                           // old engine steal the oldest gate-off voice where a
                           // bigger pool opens a fresh one.
  DELTA_POLY_32,           // voice pool is 32, not 64 (the 2004 value).
  DELTA_CHANMOD_NO_VOICE_SRC, // the channel mod matrix applies only sources < 8
                           // (velocity, ctl1..7); voice-private sources >= 8
                           // (aenv/env2, lfo, note) are skipped. Old through v5:
                           // fr014 syChanSet @0x40fe39, fr019 @0x429900,
                           // candytron @0x41f741, kkrieger @0x449d8b, all
                           // `cmp al,8; jae`. The 2004 asm applies all sources.
                           // Same loop quirk: it runs on the CHANNEL struct, so
                           // source 0 (velocity) reads chan a1gain (`fld
                           // [ebp+4]`; fr-027 @0x40eb03, candytron @0x41f739);
                           // the v6 asm reads the voice velo.

  DELTA_NO_RONAN_CHANNEL,  // the channel-15 -> Ronan (speech vocal tract)
                           // routing. Old: ch15 is an ordinary music channel;
                           // the fr08 core inits Ronan but its render makes no
                           // Ronan calls. New (v5): ch15 -> ronanCBProcess.

  DELTA_SVF_NO_DCO_UNDO,   // SVF 2x-oversampled step adds fcdcoffset to input
                           // but omits the `- fcdcoffset` undo on `l` in step 1.
                           // PROVEN in v6 hybrid binaries (fr-052 @0x803c39,
                           // ELEKTROSPACK, Short Stuff): `fld [esi]; fadd dco`
                           // without `fsub dco` before `faddp st(4)`. Only
                           // observable when DELTA_NO_DCOFFSET is New (so
                           // dco != 0). In release2004 (synth.asm), `fsub dco`
                           // was added alongside the V2DCF DC blockers.

  DELTA_NO_MODSRC_NOTE,    // the voice mod-matrix has no "Note" source. OLD: the
                           // voice mod loop is `cmp al,8; jae X; ... X: and
                           // al,3; mov eax,[eax*4+tab]`, so sources 8..15 alias
                           // table[src&3] = AmpEG, EG2, LFO1, LFO2 (src 12 ->
                           // AmpEG, 13 -> EG2, 14 -> LFO1, 15 -> LFO2). NEW:
                           // src >= 12 is Note = 2*(note-48).
  DELTA_LFO_SH_LCG_MSVC,   // LFO sample&hold uses the MSVC LCG (214013/2531011) +
                           // low-16 extraction. Split from NOISE_LCG_MSVC: the
                           // brullwurfel build has the old LCG in the osc noise
                           // but the 2004 one in the LFO S&H.
  DELTA_RONAN_MEMSET_RESET, // Ronan's CC4 text-select reset zeroes the whole
                           // sequencer/DSP state (memset). Old: candytron `rep
                           // stosd` 0x5b dwords @0x1445d, kkrieger, 12dolls, ino,
                           // Werkkzeug3 hybrids, VSTi 1.0. New: the LIGHT reset
                           // of the public V2 1.5 core (applied mediocrity
                           // @0x418229): res[] defs re-pointed, "off" frames
                           // rebuilt at the current pitch, curp1=curp2=18,
                           // spos=4; wait4on/wait4off, framecount, scounter,
                           // cursyl, durfactor, invdur and filter state stay.
  DELTA_RONAN_POW_FIST,    // Ronan's phoneme-transition pow(x, rank1/rank2). Old:
                           // the fprem build (fyl2x; fld1; fld st1; fprem;
                           // f2xm1; faddp; fscale, truncating split). New: the
                           // fist build (fyl2x; fist round-to-nearest; fisub
                           // fraction at PC24; f2xm1; faddp at PC24; 2^int built
                           // directly).

  DELTA_COUNT
};

enum V2Evidence : unsigned char {
  EV_PROVEN = 0,  // period-binary verified threshold
  EV_ANCHORED,    // parameter tables imply it
  EV_ASSUMED      // documented guess (v1..v5 gap)
};

struct V2DeltaRow {
  unsigned char flipsAt;   // OLD behavior applies to versions < flipsAt
  V2Evidence evidence;
};

// The ledger. Order must match the V2Delta enum.
//
// Threshold notes:
//  - ENV_CURVES, FRAME256 (flipsAt 2, ANCHORED): the envelope remap happens at
//    the v1 -> v2 boundary and the frame-size halving is its structural root.
//    candytron (v5) has the modern side of both (attackmul -0.09375 @0x41dbd4,
//    frame 128).
//  - NO_COMP_BOOST (1) and NO_RVB_LOWCUT (4), ANCHORED: the parameters appear at
//    format v1 and v4 (sounddef.h); candytron has the code.
//  - Rows at 6, PROVEN: the v5 binary (candytron, and the byte-identical
//    genthree/_viruz2a.asm) still shows the old behavior, the 2004 synth.asm the
//    new one.
//  - OSC_BOXFILTER (3, PROVEN): flybye (v1) renders the 4x box (`mov cl,4; fldz`
//    @0x40e70a); fr014 (v3) and fr019 (v4) render the analytic OSM (utof23+fdiv;
//    pulse @0x40e6cf/0x428111, tri/saw @0x40e595/0x427fd9). The OSM at v3/v4
//    still advances the phase at freq<<2 (fr019 `shl esi,2`) because
//    FREQ_CONST is still old there, so renderTriSaw/renderPulse scale freq by 4
//    when old(FREQ_CONST), like renderSin_v0. The v4 FM carrier does the same
//    (fr019 @0x4282a7). FM modulation depth is 4.0 in v4 and v5 (fr019
//    @0x427e7c, candytron @0x41dbd0). v2 has no binary: assumed box.
//  - NOISE_LCG_MSVC, OSC_FREQ_CONST, TICK_BEFORE_SET, SUBFRAME_RENDER,
//    RVB_E_FULLPREC (5, PROVEN both sides; the threshold is a proxy): these follow the engine build date, not the
//    format version. (RVB_E_FULLPREC's old behavior was observed under the
//    harness default CW PC64, not a demo host; a host mode overrides it.) Old in flybye (v1: MSVC LCG @0x40e7dc, baked 3185015.0
//    @0x40e5c0, render driver @0x40ff83, syReverbSet @0x40f89e; fdivrp @0x40f8ab) and in the
//    early v5 builds fr-022 (LCG @0x40da0a, render driver @0x40f2ae, baked
//    3185015.0 @0x40d668, reverb set fdivrp @0x40ec86) and fr-027 (baked
//    3185015.0 @0x40d048, reverb set fdivrp @0x40e666). The reverb set in
//    flybye/fr-022/fr-027 has no SRfclinfreq fmuls (candytron @0x41f27d has
//    them); only that code shape is proven, the precision part is unobservable
//    under real hosts. LCG and FREQ_CONST are also old in fr014 (v3; sine advances freq<<2
//    @0x40e7a4) and fr019 (v4). New in candytron (LCG 0xbb38435 @0x41dff5,
//    SRfclinfreq @0x41f27d). brullwurfel (fr-028, 2002-09) is the transition
//    build (eras::brullwurfel): osc noise LCG/filter @0x403f02 and the osc phase
//    advance (shl edx,2 @0x403eb4/0x403f75) are still old; render driver
//    @0x40588f, reverb set @0x40517e and the LFO S&H LCG are already new. Format v5
//    straddles the flip; flipsAt 5 is the proxy for unknown v5 files, and the
//    early-v5 old-core songs (fr022_final, fr027) are named by eras::fr022
//    (DB entries), both whole-song bit-exact against their own engines.
//  - PGMCHANGE_V0 (4, PROVEN): v3 clears ctl7 to 127 (fr014 @0x41045d,
//    fr-022 party @0x41019d), v4 has the same-program early-out (fr019 @0x429f00).
//  - NO_FM_OSC (4, PROVEN): oscjtab mode 5 is OFF at v0 and v3, the fsin FM
//    renderer at v4 (fr019 @0x4282a1).
//  - POLY_16 (3, ASSUMED): pool 16 at v0 (fr08 @0x40b9e4) and v1 (flybye
//    @0x41000b); pool 32 at v3 (fr014 @0x410030). No v2 binary exists.
//  - NO_RONAN_CHANNEL (5, ASSUMED): absent at v0 (fr08 renders bit-exact with
//    Ronan off), present at v5 (candytron speech). No v1-v4 song uses ch15
//    speech.
//  Player::open(..., forceBehaviorVersion) overrides the version for research.
inline constexpr V2DeltaRow kDeltas[DELTA_COUNT] = {
  /* DELTA_ENV_CURVES         */ { 2, EV_ANCHORED },
  /* DELTA_FRAME256           */ { 2, EV_ANCHORED },
  /* DELTA_ENV_CLAMP_SUSREL   */ { 6, EV_PROVEN   }, // v5 state_dec: no LOWEST
                                                     // runout (binary @0x41e199)
  /* DELTA_OSC_BOXFILTER      */ { 3, EV_PROVEN   }, // tri/saw/pulse OSM rewrite at
                                                     // v3, NOT the build-date flip:
                                                     // fr014/fr019 (v3/v4) render the
                                                     // analytic OSM (utof23+fdiv,
                                                     // pulse @0x40e6cf/0x428111,
                                                     // trisaw @0x40e595) while flybye
                                                     // (v1) is the 4x box (mov cl,4;
                                                     // fldz @0x40e70a). DECOUPLED from
                                                     // NOISE_LCG/FREQ_CONST (those
                                                     // stay old at v3). v2 gap: no
                                                     // binary, box like its v1 neighbor.
  /* DELTA_NOISE_LCG_MSVC     */ { 5, EV_PROVEN   }, // old (baked 3185015.0): fr-022 @0x40d668, fr-027
                                                     // @0x40d048 (whole-song exact), flybye @0x40e5c0; new in
                                                     // candytron; build-date flip, see threshold notes
  /* DELTA_NATIVE_FSIN        */ { 6, EV_PROVEN   }, // v5 osc/LFO/FM = native
                                                     // fsin (binary @0x41dfc3/
                                                     // 0x41e43b/0x41e094)
  /* DELTA_NATIVE_FPATAN      */ { 6, EV_PROVEN   }, // v5 overdrive render =
                                                     // native fpatan @0x41e60b
  /* DELTA_OSC_FREQ_CONST     */ { 5, EV_PROVEN   }, // old in fr-022/fr-027 (whole-song exact), new in
                                                     // candytron; build-date flip, see threshold notes
  /* DELTA_NO_DCOFFSET        */ { 6, EV_PROVEN   }, // no 2^-18 constant in the
                                                     // whole v5 image/source
  /* DELTA_CRUSHER_SPLIT_GAIN1*/ { 6, EV_PROVEN   }, // v5 render = two muls
                                                     // @0x41e665; set unfolded
  /* DELTA_PGMCHANGE_V0       */ { 4, EV_PROVEN   }, // v3 sets ctl7=127 (fr014
                                                     // @0x41045d, fr-022 party
                                                     // @0x41019d); v4 has the
                                                     // same-program early-out
                                                     // (fr019 @0x429f00)
  /* DELTA_TICK_BEFORE_SET    */ { 5, EV_PROVEN   }, // old: flybye @0x40ff83, fr-022 @0x40f2ae, fr-027
                                                     // (whole-song exact); new: candytron
  /* DELTA_SUBFRAME_RENDER    */ { 5, EV_PROVEN   }, // old: flybye @0x40ff83, fr-022 @0x40f2ae, fr-027
                                                     // (whole-song exact); new: candytron
  /* DELTA_NO_VOICE_DCF       */ { 6, EV_PROVEN   }, // no DCF code in v5 at all
  /* DELTA_NO_MASTER_DCF      */ { 6, EV_PROVEN   }, // v5 master: moddel -> EQ
                                                     // -> comp, no DCF stage
  /* DELTA_NO_MOOG            */ { 6, EV_PROVEN   }, // v5 syFRTab modes 6/7 =
                                                     // bypass; no moog dist
  /* DELTA_KEYSYNC_OSC_ONLY   */ { 6, EV_PROVEN   }, // v5 noteOn: oks!=0 only
                                                     // zeros osc counters, no
                                                     // HARDSYNC path
  /* DELTA_RVB_E_FULLPREC     */ { 5, EV_PROVEN   }, // old by code shape (reverb set without the
                                                     // SRfclinfreq fmuls): flybye @0x40f8ab, fr-022
                                                     // @0x40ec86, fr-027 @0x40e666; new: candytron
                                                     // @0x41f27d. Only the shape is proven; the
                                                     // precision part is unobservable under real hosts
  /* DELTA_NO_COMP_BOOST      */ { 1, EV_ANCHORED },
  /* DELTA_NO_AUX_BUSSES      */ { 6, EV_PROVEN   }, // v5 osc jtab modes 6/7 =
                                                     // off, no aux bus code
  /* DELTA_NO_RVB_LOWCUT      */ { 4, EV_ANCHORED },
  /* DELTA_CC6_HICUT          */ { 6, EV_PROVEN   }, // v0 & v5 ch15-CC6 -> master
                                                     // hicut; 2004 dropped it
  /* DELTA_RDTSC_SEED         */ { 6, EV_PROVEN   }, // v0 & v5 rdtsc(->0); the
                                                     // fixed seed table is v6
  /* DELTA_NO_FM_OSC          */ { 4, EV_PROVEN   }, // oscjtab mode 5 = OFF at
                                                     // v0/v3 (fr08, fr014, fr-022
                                                     // party), fsin FM renderer
                                                     // at v4 (fr019 @0x4282a1)
  /* DELTA_NO_CHAN_DCF        */ { 6, EV_PROVEN   }, // v5 syChanProcess has no
                                                     // DC filters
  /* DELTA_POLY_16            */ { 3, EV_ASSUMED  }, // pool 16 at v0 (fr08
                                                     // @0x40b9e4) and v1 (flybye
                                                     // @0x41000b); 32 at v3
                                                     // (fr014 @0x410030); v2
                                                     // unobserved
  /* DELTA_POLY_32            */ { 6, EV_PROVEN   }, // pool 32 in fr-022
                                                     // (cmp dl,0x20 @0x40f322)
                                                     // and candytron @0x41f96a;
                                                     // 64 in the 2004 asm
  /* DELTA_CHANMOD_NO_VOICE_SRC */ { 6, EV_PROVEN }, // skipped through v5: fr014
                                                     // @0x40fe39, fr019
                                                     // @0x429900, candytron
                                                     // @0x41f741, kkrieger
                                                     // @0x449d8b, 12dolls
                                                     // @0x404192 (`cmp al,8;
                                                     // jae`); applied in v6
  /* DELTA_NO_RONAN_CHANNEL   */ { 5, EV_ASSUMED }, // absent at v0 (fr08), present
                                                     // at v5 (candytron); v1-v4
                                                     // unobserved
  /* DELTA_SVF_NO_DCO_UNDO    */ { 6, EV_PROVEN  }, // v6 hybrid SVF omits the
                                                     // `- fcdcoffset` undo on l;
                                                     // release2004 added it.
  /* DELTA_NO_MODSRC_NOTE     */ { 6, EV_PROVEN  }, // OLD (no Note source, src>=8
                                                     // -> table[src&3]): fr08
                                                     // (img 0xb00f), flybye
                                                     // (0xf16f), fr014 (0xf28d),
                                                     // fr019 (0x28d1f), candytron
                                                     // (0x1eb18), brullwurfel
                                                     // (0x4a2a), ino/Werkkzeug1
                                                     // v1200 player (@0x100794d,
                                                     // table @0x1019290). NEW
                                                     // (`cmp al,0xc; jae`, Note =
                                                     // 2*(note-48), 48.0 const):
                                                     // kkrieger (loop 0x809132,
                                                     // 48.0 @0x808070), 12dolls
                                                     // (img 0x3582, const
                                                     // 0x402480), v6 asm
                                                     // (`cmp al,12; jae .mnotvm`).
                                                     // v5 straddles: kkrieger2004
                                                     // forces New, werkkzeug1 Old.
  /* DELTA_LFO_SH_LCG_MSVC    */ { 5, EV_PROVEN   }, // old (MSVC LCG imul 0x343fd): flybye, fr-022 @0x40de67,
                                                     // fr-027; new: brullwurfel @0x404367, candytron @0x41e455
  /* DELTA_RONAN_MEMSET_RESET */ { 6, EV_PROVEN   }, // old (CC4 memsets the Ronan state):
                                                     // candytron `rep stosd` 0x5b
                                                     // dwords @0x1445d, kkrieger,
                                                     // 12dolls, ino, Werkkzeug3 (pinned
                                                     // in eras::werkkzeug3); new
                                                     // (light reset): applied mediocrity
                                                     // @0x418229 (+0x41807f off frames,
                                                     // curp=0x12, spos=4 @0x418274..80),
                                                     // VSTi 1.5, spark/spherical/scottie/
                                                     // tomato
  /* DELTA_RONAN_POW_FIST     */ { 6, EV_PROVEN   }, // old (fprem pow): candytron 0x12c73,
                                                     // kkrieger beta 0x456db, ino/muddle
                                                     // 0x3278b (file offsets; v5 builds);
                                                     // new (fist pow): applied mediocrity
                                                     // 0x417f06..0x417f71 (VA, base
                                                     // 0x3d0000; whole song bit-exact),
                                                     // byte-identical in 12dolls (file
                                                     // 0x20ce), VSTi 1.0/1.5, spark,
                                                     // spherical, scottie, tomato and
                                                     // the Werkkzeug3 hybrids (disasm
                                                     // census). v5 has both builds:
                                                     // v5public (the v5 Auto default)
                                                     // takes the fist, kkrieger2004
                                                     // keeps fprem.
};

// Does the OLD (pre-flip) behavior apply at this behavior version?
//
// The V2_VER_MIN/MAX clamps are what make single-version builds fold every
// gate to a compile-time constant: with MIN==MAX the engine's
// behaviorVersion is itself a constexpr (see v2core), so this whole function
// evaluates at compile time and dead branches vanish.
constexpr bool oldBehavior(V2Delta d, int behaviorVersion)
{
  return (kDeltas[d].flipsAt <= V2_VER_MIN) ? false
       : (kDeltas[d].flipsAt > V2_VER_MAX)  ? true
       : behaviorVersion < (int)kDeltas[d].flipsAt;
}

// The era voice-pool size, composed from the two POLY rows (the ledger's
// first value-typed difference: 16 in 2000/2001, 32 in 2002/2003, 64 in
// 2004). Engine arrays stay sized for 64; the ALLOCATOR never scans past
// this bound, which is provably equivalent to a smaller pool (voices that
// are never allocated keep chanmap == -1, and every other voice loop skips
// those). Constant-folds exactly like the boolean gates.
constexpr int voicePoolSize(int behaviorVersion)
{
  return oldBehavior(DELTA_POLY_16, behaviorVersion) ? 16
       : oldBehavior(DELTA_POLY_32, behaviorVersion) ? 32
       : 64;
}

static_assert(kDeltas[DELTA_POLY_16].flipsAt <= kDeltas[DELTA_POLY_32].flipsAt,
              "voice pool growth must be monotonic (16 -> 32 -> 64)");

// COUPLING: the 2000 oscillator block is one convention, not independent
// rows. The baked freq constant is ~SRfcobasefrq/4 BECAUSE the v0 renderers
// advance the phase counter 4x per output sample (tri/saw/pulse box loop,
// sine freq<<2). If these rows flipped at different versions, pitch would
// shift by two octaves in the gap. Future evidence must move them together
// (or decouple them with code, not just data).
//
// The sine evaluation is decoupled from this convention: candytron (v5)
// evaluates the sine with native fsin (DELTA_NATIVE_FSIN, old until v6) but
// advances 1x on the runtime freq, so renderSin_v0 derives its step from
// DELTA_OSC_FREQ_CONST. BOXFILTER is decoupled too: fr014 (v3) has the analytic
// OSM tri/saw/pulse renderers next to a sine that still advances freq<<2
// (@0x40e7a4 `shl edx,2`), so BOXFILTER flips at v3 and FREQ_CONST at 5.

#if V2_VER_MIN == 0 && V2_VER_MAX == 6
// ledger sanity for the default full-range build. These probe oldBehavior at
// EXPLICIT versions (1/3/...), so they only hold when the compiled range spans
// those versions -- a restricted-range build clamps oldBehavior and the probes
// no longer reflect the pure ledger. Hence the full-range guard (moved inside
// it so single-version builds, e.g. -DV2_VER_MIN=6, still compile).
static_assert(!oldBehavior(DELTA_OSC_BOXFILTER, 3), "v3 tri/saw/pulse are analytic OSM (fr014/fr019)");
static_assert(oldBehavior(DELTA_OSC_BOXFILTER, 1), "v1 tri/saw/pulse are the 4x box (flybye)");
static_assert(oldBehavior(DELTA_OSC_FREQ_CONST, 3), "v3 sine still advances freq<<2 (fr014 @0x40e7a4)");
static_assert(oldBehavior(DELTA_ENV_CURVES, 0), "v0 must get old env curves");
static_assert(oldBehavior(DELTA_ENV_CURVES, 1), "v1 assumed old env curves");
static_assert(!oldBehavior(DELTA_ENV_CURVES, 2), "v2+ gets modern env curves");
static_assert(oldBehavior(DELTA_NO_AUX_BUSSES, 5), "aux busses are v6");
static_assert(!oldBehavior(DELTA_NO_AUX_BUSSES, 6), "v6 has aux busses");
static_assert(!oldBehavior(DELTA_CRUSHER_SPLIT_GAIN1, 6), "v6 folds gain1");
static_assert(oldBehavior(DELTA_CRUSHER_SPLIT_GAIN1, 0), "v0 splits gain1");
// candytron (v5) anchors
static_assert(oldBehavior(DELTA_CRUSHER_SPLIT_GAIN1, 5), "v5 splits gain1");
static_assert(oldBehavior(DELTA_NATIVE_FSIN, 5), "v5 uses native fsin");
static_assert(!oldBehavior(DELTA_NATIVE_FSIN, 6), "v6 uses fastsin");
static_assert(oldBehavior(DELTA_NO_MOOG, 5), "v5 has no moog modes");
static_assert(oldBehavior(DELTA_NO_DCOFFSET, 5), "v5 has no dcoffset");
static_assert(!oldBehavior(DELTA_OSC_BOXFILTER, 5), "v5 osc is OSM already");
static_assert(oldBehavior(DELTA_NO_FM_OSC, 0), "v0 has no FM osc mode");
static_assert(!oldBehavior(DELTA_NO_FM_OSC, 5), "v5 has the FM osc mode");
// voice-pool endpoints (flybye/fr-022/candytron disassembly + 2004 asm)
static_assert(voicePoolSize(0) == 16, "v0 pool is 16 (fr08)");
static_assert(voicePoolSize(1) == 16, "v1 pool is 16 (flybye)");
static_assert(voicePoolSize(5) == 32, "v5 pool is 32 (fr-022 AND candytron)");
static_assert(voicePoolSize(6) == 64, "v6 pool is 64 (synth.asm)");
// channel mod source filter: v3..v5 skip voice-private sources, v6 applies all
static_assert(oldBehavior(DELTA_CHANMOD_NO_VOICE_SRC, 3), "v3 channel mods skip src>=8 (fr014); src 0 = chan a1gain");
static_assert(oldBehavior(DELTA_CHANMOD_NO_VOICE_SRC, 4), "v4 channel mods skip src>=8 (fr019); src 0 = chan a1gain");
static_assert(oldBehavior(DELTA_CHANMOD_NO_VOICE_SRC, 5), "v5 channel mods skip src>=8 (candytron/kkrieger); src 0 = chan a1gain");
static_assert(!oldBehavior(DELTA_CHANMOD_NO_VOICE_SRC, 6), "v6 channel mods apply all sources; src 0 = voice velocity");
// voice Note mod source: absent through v5 (default), present in v6
static_assert(oldBehavior(DELTA_NO_MODSRC_NOTE, 5), "v5 default has no Note mod source");
static_assert(!oldBehavior(DELTA_NO_MODSRC_NOTE, 6), "v6 has the Note mod source");
#endif

// behavior version a Player resolves to: forced override (research knob) or
// the detected file version; rejects out-of-compiled-range requests.
// With V2_VER_MIN == V2_VER_MAX the only accepted value is that constant,
// which is what lets engine gates constant-fold (see v2core).
inline bool behaviorVersionValid(int v)
{
  return v >= V2_VER_MIN && v <= V2_VER_MAX;
}

// ---------------------------------------------------------------------------
// Era -- the engine-identity coordinate
// ---------------------------------------------------------------------------
//
// The v2m FORMAT VERSION read from a file is a LOSSY proxy for the engine
// build that rendered it: it is the score, not the orchestra. Most ledger
// rows track the format version faithfully, but a few flip mid-version on the
// build-DATE timeline that the format cannot see (the flipsAt-5 ASSUMED
// cluster, and the kkrieger transcendental cluster below). For those, the
// caller must supply the missing coordinate.
//
// An Era is exactly that coordinate: a format-version BASELINE plus a SPARSE
// per-row override of the ledger. Era::Auto() resolves a file through the
// sha256_nospeech table in v2eradb.h (known builds, with their traced host
// FPU mode), else the format-version default (Era::v(detected), except v5 ->
// eras::kkrieger2004). A caller who knows the
// build provenance names a profile from the `eras::` catalog, or refines one
// with .with(). base < 0 is the auto/modern sentinel (no period gating).
//
// Representation is two 64-bit masks (DELTA_COUNT <= 64), so a constexpr Era --
// every `eras::` entry is one -- folds every gate at compile time, even across
// a multi-version compiled range (no longer needs V2_VER_MIN == V2_VER_MAX).
static_assert(DELTA_COUNT <= 64, "Era override masks are 64-bit");

// Host x87 setup mode (NOT a ledger row). The original synth's synthInit /
// calcNewSampleRate and the GLOBAL instances' set calls (global reverb, global
// mod-delay, sum compressor, run from the demo's Reset -> synthSetGlobals) ran
// under the demo HOST's x87 control word, not the synth's own PC24-nearest.
// Traced per demo image (the image's own code run under each CW):
//   HOSTFPU_DEFAULT      -- today's math (== PC24 nearest for everything except
//                           the six global-reverb gain words, see below)
//   HOSTFPU_PC24_NEAREST -- CW 0x007f (fr08, fr019). Port default math already
//                           matches EXCEPT (a) the global reverb e = sqr(64/
//                           (rt+1)), which is then computed as if
//                           DELTA_RVB_E_FULLPREC were New (global reverb only),
//                           and (b) the boost-EQ sin constant: calcNewSampleRate
//                           multiplies (1/sr)*150*2pi in the 150-first builds
//                           (kkrieger 0x808220, fr-044, ino, candytron,
//                           brullwurfel, fr-024, fr-029), which under PC24 gives
//                           fsincos arg 0x3caf1308 / sin 0x3caf0f9f; the port's
//                           2pi-first order (as fr-041 0x805af4, 12dolls and the
//                           public synth.asm) gives ...1307 / ...9e. 44100 Hz
//                           only. old(DELTA_NO_DCOFFSET) is a proxy for 150-first,
//                           right for every DB entry today; 12dolls (v5
//                           kkrieger2004 build, 2pi-first) is the known exception,
//                           harmless since its host is PC53_NEAREST. Traced from
//                           kkrieger.bin / ino.bin run at CW 0x007f; neither fr08 (no boost
//                           channel: V2Boost::set never called) nor fr019
//                           (boost 24/30/39/51/84/96/99, bit-identical output
//                           with or without it) discriminates it.
//   HOSTFPU_PC24_DOWN    -- CW 0x143f, PC24 round-down (candytron, kkrieger;
//                           v5 "lin" code variant). Table-driven.
//   HOSTFPU_PC53_CHOP    -- CW 0x1e3f, PC53 chop (fr014, flybye; v1/v3 no-lin
//                           code variant). Table-driven.
//   HOSTFPU_PC53_NEAREST -- CW 0x027f, PC53 round-to-nearest (12dolls; v5
//                           "lin" code variant, Win32 CRT default when the
//                           host runs no D3D / fldcw). Table-driven.
// Scope: setup-time arithmetic only (never the render path). Tables
// (src/v2hostfpu_tables.h, generated by toolkit/gen_hostfpu_tables.py) are valid
// at 44100 Hz and for the matching code variant; outside that domain the engine
// falls back to default math. Per-channel FX set calls run inside ProcessMIDI
// (PC24 nearest) and are never affected -- except in the werkkzeug1/ino build,
// whose ProcessMIDI entry (ino.bin 0x10089b7) sets (CW&0xf0ff)|0x0f3f = PC64+chop;
// that is modelled by Era::renderFpu = RENDERFPU_PC64_CHOP (docs/ACCURACY.md#render-time-chop).
// Not baked into any eras:: profile.
enum HostFpu : uint8_t {
  HOSTFPU_DEFAULT = 0,
  HOSTFPU_PC24_NEAREST,
  HOSTFPU_PC24_DOWN,
  HOSTFPU_PC53_CHOP,
  HOSTFPU_PC53_NEAREST,
};

// Render-time x87 control word (ProcessMIDI + Render). Distinct from HostFpu:
// that models the host CW the SET-TIME code (init/SetGlobals) inherited; this
// is the CW the synth entry points themselves leave the x87 in while rendering.
// Every build but ino/werkkzeug1 runs render at the host's own PC24-nearest-
// equivalent math the port already reproduces (RENDERFPU_PC24_NEAREST, default,
// no behaviour change). ino's ProcessMIDI/Render entries (ino.bin 0x10086c3/
// 0x10089b7) set (CW&0xf0ff)|0x0f3f = PC64+chop and never restore it.
//   RENDERFPU_PC24_CHOP -- CW 0x0c3f. Reproduced bit-exactly (SSE round-toward-
//                          zero scope + RZ-aware helpers; see vm::g_rz).
//   RENDERFPU_PC64_CHOP -- CW 0x0f3f (ino). Register-carried intermediates run
//                          at a 64-bit mantissa with chop and are rounded to
//                          float only at the asm's m32 stores. Needs the
//                          register type vm::xr: bit-exact where it is x87
//                          long double (x86 GCC/Clang), an approximation
//                          where it is double (MSVC, ARM; ino: max|d| 4.32e-7). Only valid on
//                          eras::werkkzeug1's behavior: any other era requesting
//                          it renders as PC24_CHOP (renderFpuPc64Valid /
//                          effectiveRenderFpu). Only the routines
//                          ported to the xr path are exact; the rest still
//                          run as PC24 chop (see docs/ACCURACY.md#render-time-chop).
//                          Baked into eras::werkkzeug1.
enum RenderFpu : uint8_t {
  RENDERFPU_PC24_NEAREST = 0,
  RENDERFPU_PC24_CHOP,
  RENDERFPU_PC64_CHOP,
};

// Ronan (speech synth) BUILD code shape (NOT a ledger row, NOT the host CW):
// the operand/precision shape of the x87 code in the demo's own Ronan, which
// differs between builds and applies at every call site (init, tick, CC4).
// RONAN_SHAPE_BRULLWURFEL is the exception: it selects a different routine.
//   RONAN_SHAPE_DEFAULT  -- candytron, kkrieger: register values kept across
//                           stores, db2lin x FLOAT 1/6
//   RONAN_SHAPE_12DOLLS  -- 12 dolls (2005): stored floats re-read in
//                           ResDef::set / frequency lerp, db2lin x DOUBLE 1/6
//   RONAN_SHAPE_BRULLWURFEL -- not a Ronan shape: selects the brullwurfel disk's
//                           own ch15 speech routine (phoneme sequencer + speech
//                           filter @0x405701), used instead of Ronan. Only has
//                           an effect when DELTA_NO_RONAN_CHANNEL is old. On
//                           Auto a caller-set shape overrides the table, so
//                           asking 12DOLLS on b1 drops the speech.
enum RonanShape : uint8_t {
  RONAN_SHAPE_DEFAULT = 0,
  RONAN_SHAPE_12DOLLS,
  RONAN_SHAPE_BRULLWURFEL,
};

struct Era {
  enum Behavior { Old = 0, New = 1 }; // pre-flip vs post-flip behavior

  int      base;       // format-version baseline 0..6 (-1 = auto/modern)
  uint64_t overridden; // bit d set => row d is forced, ignoring base
  uint64_t forcedNew;  // bit d => the forced value (1 = NEW/post-flip)
  HostFpu  hostFpu;    // host x87 setup mode (see HostFpu); not a ledger row
  RonanShape ronanShape = RONAN_SHAPE_DEFAULT; // Ronan build code shape; not a ledger row
  RenderFpu renderFpu = RENDERFPU_PC24_NEAREST; // render-time x87 CW; not a ledger row

  static constexpr Era v(int formatVersion) {
    return { formatVersion, 0u, 0u, HOSTFPU_DEFAULT };
  }
  static constexpr Era Auto() { return { -1, 0u, 0u, HOSTFPU_DEFAULT }; }
  constexpr bool isAuto() const { return base < 0; }

  // Derive a new era with one ledger row pinned to Old/New. Chainable.
  constexpr Era with(V2Delta d, Behavior b) const {
    return { base,
             overridden | ((uint64_t)1 << (unsigned)d),
             b == New ? (forcedNew |  ((uint64_t)1 << (unsigned)d))
                      : (forcedNew & ~((uint64_t)1 << (unsigned)d)),
             hostFpu, ronanShape, renderFpu };
  }

  // Derive a new era with the host x87 setup mode set. Chainable.
  constexpr Era withHostFpu(HostFpu m) const {
    return { base, overridden, forcedNew, m, ronanShape, renderFpu };
  }

  // Derive a new era with the Ronan build shape set. Chainable.
  constexpr Era withRonanShape(RonanShape s) const {
    return { base, overridden, forcedNew, hostFpu, s, renderFpu };
  }

  // Derive a new era with the render-time x87 CW mode set. Chainable.
  constexpr Era withRenderFpu(RenderFpu r) const {
    return { base, overridden, forcedNew, hostFpu, ronanShape, r };
  }

  // Does the OLD (pre-flip) behavior apply for row d? Forced rows answer from
  // the masks; the rest fall back to the format-version proxy.
  constexpr bool old(V2Delta d) const {
    return (overridden >> (unsigned)d & 1u) ? !(forcedNew >> (unsigned)d & 1u)
                                            : oldBehavior(d, base);
  }

  // Era voice-pool size (16/32/64), honoring any POLY overrides.
  constexpr int poolSize() const {
    return old(DELTA_POLY_16) ? 16 : old(DELTA_POLY_32) ? 32 : 64;
  }

  // Behavioral equality: two Auto eras are equal; two concrete eras are equal
  // iff every ledger row resolves to the same Old/New behavior (ignoring
  // redundant explicit overrides) and the host FPU mode matches.
  constexpr bool operator==(const Era &o) const {
    if (hostFpu != o.hostFpu) return false;
    if (ronanShape != o.ronanShape) return false;
    if (renderFpu != o.renderFpu) return false;
    if (isAuto() || o.isAuto()) return isAuto() == o.isAuto();
    for (int d = 0; d < DELTA_COUNT; d++)
      if (old((V2Delta)d) != o.old((V2Delta)d)) return false;
    return true;
  }
  constexpr bool operator!=(const Era &o) const { return !(*this == o); }
};

// The catalog: each entry is ONE disassembled period binary. The clean cases
// are just Era::v(version) (no overrides => byte-identical to the proxy). The
// straddlers carry the rows the format version cannot express.
namespace eras {
  inline constexpr Era fr08      = Era::v(0); // year-2000 (fr08)
  inline constexpr Era flybye    = Era::v(1); // fr-013
  inline constexpr Era fr014     = Era::v(3);
  inline constexpr Era fr019     = Era::v(4);
  inline constexpr Era candytron = Era::v(5); // fr-030, late-v5 modern core

  // Early-v5 old core: fr-022 final (ein.schlag) and fr-027 (out of the blue)
  // are format-v5 files whose demos still run the 2000-2001 synth core. The
  // five build-date rows stay Old (MSVC noise LCG, baked osc freq constant,
  // TICK before SET, sub-frame render, full-precision reverb e); everything
  // else is candytron's. Both songs render whole-song bit-exact (max|d| 0 up to
  // the denormal tail) against their own engines with exactly this set
  // (fidelity/sweep.py). Host CW 0x007f (PC24 nearest).
  inline constexpr Era fr022 = candytron.with(DELTA_NOISE_LCG_MSVC,  Era::Old)
                                        .with(DELTA_LFO_SH_LCG_MSVC, Era::Old)
                                        .with(DELTA_OSC_FREQ_CONST,  Era::Old)
                                        .with(DELTA_TICK_BEFORE_SET, Era::Old)
                                        .with(DELTA_SUBFRAME_RENDER, Era::Old)
                                        .with(DELTA_RVB_E_FULLPREC,  Era::Old);

  // brullwurfel (fr-028, 2002-09): the transition build. Render driver (TICK/SET
  // order, sub-frame; @0x40588f = candytron @0x41f8c2), reverb set (fmul
  // [0x408034] @0x40517e) and LFO S&H LCG (0xbb38435 @0x404367 = candytron
  // @0x41e455) are already the candytron ones; the osc noise (old MSVC LCG +
  // filter @0x403f02 = fr-022 @0x40da08) and the osc phase advance (shl edx,2
  // @0x403eb4/0x403f75, fmul [0x408030] @0x403be6) are still the old core.
  // ch15 -> Ronan routing OFF (NO_RONAN_CHANNEL old): the disk's render loop calls
  // its ch15 routine (0x405701: one autonomous two-pole stage that always
  // outputs 0 plus three input-driven sections in parallel, not the port's
  // Ronan) only when the song-table flag byte (@0x408048[i], bit 0, copied to
  // [0x55ee70] @0x401c9e) is set -- which is the case for song b1 alone. Every
  // other disk song renders without it, which is what "old" reproduces. Song b1
  // adds RONAN_SHAPE_BRULLWURFEL (v2eradb.h).
  inline constexpr Era brullwurfel = candytron.with(DELTA_NOISE_LCG_MSVC,   Era::Old)
                                              .with(DELTA_OSC_FREQ_CONST,   Era::Old)
                                              .with(DELTA_NO_RONAN_CHANNEL, Era::Old);

  // kkrieger-beta (2004-04): a format-v5 file rendered by a near-v6 engine.
  // PROVEN by disasm of the unpacked binary (image base 0x7c0000):
  //   NATIVE_FSIN   -> New : sine osc AND FM both call the fastsin POLY
  //                          @0x808178 (Horner, double coeffs 0x8080a8/b0/b8,
  //                          no `fsin`). This is what makes the FM render as
  //                          renderFMSin (float scheme) and ends the ch15
  //                          silence -- the proven 30s corr 0.44 -> 0.9995 fix.
  //   NATIVE_FPATAN -> New : per-sample overdrive = the fastatan POLY @0x808128
  //                          (rational, coeffs 0x8080c8..0x808110, `fdiv`, no
  //                          `fpatan`; the two native fpatan in the synth are
  //                          the era-independent pi/4 const + set-time odGain2).
  //   CRUSHER_SPLIT_GAIN1 -> New : gain1 folded into crush1 at set (verified in
  //                          12 dolls @0x402f7d and all 59 v5 fastsin binaries).
  //   CC6_HICUT     -> New : ch15 CC6 master-hicut hack already removed in all
  //                          59 v5 kkrieger2004/Werkkzeug1 binaries.
  //   NO_MODSRC_NOTE -> New : voice mod src >= 12 is the Note source (kkrieger
  //                          loop 0x809132 `cmp al,0xc; jae`, 48.0 @0x808070;
  //                          12dolls img 0x3582). Older v5 builds alias it.
  //                          The Note source is present in kkrieger and 12dolls but
  //                          absent in ino's Werkkzeug1 v1200 player
  //                          (eras::werkkzeug1). The 59-binary catalogue was NOT
  //                          checked for the Note branch or for the render CW
  //                          (`or ax,0x0f3f` vs 0x3f), so Auto for unknown v5
  //                          stays kkrieger2004.
  // Everything else stays v5: NO_DCOFFSET old (no 2^-18 bias in the synth
  // render), POLY_32 old (pool 32), CHANMOD_NO_VOICE_SRC old (skip src>=8).
  // So NOT a v6 engine -- forcing v6 would wrongly inject the DC bias and grow
  // the pool to 64.
  inline constexpr Era kkrieger2004 = Era::v(5)
                                        .with(DELTA_NATIVE_FSIN,        Era::New)
                                        .with(DELTA_NATIVE_FPATAN,      Era::New)
                                        .with(DELTA_CRUSHER_SPLIT_GAIN1, Era::New)
                                        .with(DELTA_CC6_HICUT,          Era::New)
                                        .with(DELTA_NO_MODSRC_NOTE,     Era::New);

  // Werkkzeug1 v1200 player runtime (theprodukkt, 2004), proven on Quite "ino"
  // (DiHALT 2010, pouet 55300): kkrieger2004's synth minus the Note mod source
  // (src 12..15 alias AmpEG/EG2/LFO1/LFO2; ino.bin @0x100794d, table @0x1019290).
  // Rewriting ino's src-12 mods to src 8 makes its synth bit-identical to
  // kkrieger's. Its render/ProcessMIDI entries set the x87 CW
  // (saved&0xf0ff)|0x0f3f = PC64 + chop (ino.bin 0x10086c3/0x10089b7), a property
  // of the Werkkzeug1 v1200 player build, so the profile carries
  // RENDERFPU_PC64_CHOP (docs/ACCURACY.md#render-time-chop).
  inline constexpr Era werkkzeug1 =
      kkrieger2004.with(DELTA_NO_MODSRC_NOTE, Era::Old).withRenderFpu(RENDERFPU_PC64_CHOP);

  // Default for a format-v5 file with no DB entry: the kkrieger 2004 engine with
  // the fist Ronan pow, as in the public tools (VSTi 1.0/1.5) and the third-party
  // v5 Ronan binaries scanned (12dolls file 0x20ce, hn2009y, ...). The fprem pow
  // (kkrieger2004) only exists in Farbrausch's internal 2003-04 builds (candytron,
  // kkrieger beta) and ino/Werkkzeug1 (muddle), which have DB entries or their own eras. Host CW and
  // Ronan shape are DB-entry properties (v2eradb.h; 12dolls uses this profile).
  inline constexpr Era v5public = kkrieger2004.with(DELTA_RONAN_POW_FIST, Era::New);

  // Werkkzeug3 / tidex / fr-048 / fr-052 / ELEKTROSPACK / Short Stuff (2005-2008):
  // a format-v6 file rendered by an intermediate v6 hybrid engine (pre-Moog,
  // pre-DCF, POLY=32). PROVEN by disassembly + 180s deterministic x86 oracle A/B
  // across all 3 canonical hybrid clusters (1a0732f9b106, 8f33b0abf340,
  // 6447b96ad9d4):
  //   - v6 format (AuxA/B), fastsin/fastatan, folded crusher, fcdcoffset (14
  //     sites), voice-private channel mods, DECAY runout, no CC6 hicut.
  //   - POLY=32, NO Moog ladder, NO voice/chan/master DCF, rdtsc noise/LFO seeds.
  //   - KEYSYNC_OSC_ONLY: noteOn zeroes osc phase counters only (no SYNC_FULL
  //     path; proven at fr-052 @0x804362, ELEKTROSPACK @0x4034e8, Short Stuff
  //     @0x40389c).
  //   - SVF_NO_DCO_UNDO: SVF 2x step adds +fcdcoffset to input but omits the
  //     `- fcdcoffset` undo on `l` (proven at fr-052 @0x803c39, ELEKTROSPACK
  //     @0x402d60, Short Stuff @0x403114).
  // Ronan is enabled by default (ELEKTROSPACK, Short Stuff, Unsuspecting); for
  // no-Ronan builds (fr-052: platinum, fr-048: Precision) compose with
  // `.with(DELTA_NO_RONAN_CHANNEL, Era::Old)`.
  inline constexpr Era werkkzeug3 = Era::v(6)
                                      .with(DELTA_POLY_32,          Era::Old)
                                      .with(DELTA_NO_MOOG,          Era::Old)
                                      .with(DELTA_NO_VOICE_DCF,     Era::Old)
                                      .with(DELTA_NO_CHAN_DCF,      Era::Old)
                                      .with(DELTA_NO_MASTER_DCF,    Era::Old)
                                      .with(DELTA_RDTSC_SEED,       Era::Old)
                                      .with(DELTA_KEYSYNC_OSC_ONLY, Era::Old)
                                      .with(DELTA_SVF_NO_DCO_UNDO,  Era::Old)
                                      .with(DELTA_RONAN_MEMSET_RESET, Era::Old);

  inline constexpr Era release2004 = Era::v(6); // 2004 synth.asm
}

// ---- human-readable names (display only; no effect on rendering) -----------

// Name of the host x87 setup mode. The CW values are the traced ones (see
// HostFpu above); HOSTFPU_DEFAULT is the port's own math, which has no CW.
inline const char *hostFpuName(HostFpu m)
{
  switch (m) {
  case HOSTFPU_DEFAULT:      return "default (port math)";
  case HOSTFPU_PC24_NEAREST: return "PC24 round-nearest (CW 0x007f)";
  case HOSTFPU_PC24_DOWN:    return "PC24 round-down (CW 0x143f)";
  case HOSTFPU_PC53_CHOP:    return "PC53 chop (CW 0x1e3f)";
  case HOSTFPU_PC53_NEAREST: return "PC53 round-nearest (CW 0x027f)";
  }
  return "unknown";
}

// Name of the render-time x87 CW mode (see RenderFpu).
inline const char *renderFpuName(RenderFpu r)
{
  switch (r) {
  case RENDERFPU_PC24_NEAREST: return "PC24 round-nearest (port math)";
  case RENDERFPU_PC24_CHOP:    return "PC24 chop (CW 0x0c3f)";
  case RENDERFPU_PC64_CHOP:    return "PC64 chop (CW 0x0f3f)";
  }
  return "unknown";
}

// Name of the Ronan build code shape (see RonanShape).
inline const char *ronanShapeName(RonanShape s)
{
  switch (s) {
  case RONAN_SHAPE_DEFAULT: return "default";
  case RONAN_SHAPE_12DOLLS: return "12dolls";
  case RONAN_SHAPE_BRULLWURFEL: return "brullwurfel";
  }
  return "unknown";
}

// Name of the eras:: catalog profile `e` equals, IGNORING hostFpu and ronanShape
// (both are shown separately; see hostFpuName/ronanShapeName) (compare with
// Era::operator==, i.e. by effective behavior). Static string, never null.
//   - Auto -> "auto".
//   - The first match in this fixed order wins: candytron, kkrieger2004,
//     v5public, werkkzeug1, werkkzeug3, "werkkzeug3 (no Ronan)", fr08,
//     flybye, fr014, fr019, fr022, brullwurfel, release2004 (candytron is first so that in a reduced build,
//     where the catalog collapses, candytron files still report "candytron").
//     fr08/flybye/fr014/fr019/candytron/release2004 are plain
//     Era::v(0/1/3/4/5/6), so Era::v(5) IS eras::candytron (the catalog cannot
//     tell them apart) and reports "candytron"; Era::v(6) reports "release2004".
//     A format-v5 file's *default* era is v5public, not candytron.
//   - A plain Era::v(2) (no profile exists for it) -> "v2 (format baseline)".
//   - Anything else (extra .with() overrides) -> "custom".
inline const char *eraProfileName(const Era &e)
{
  if (e.isAuto()) return "auto";
  const Era b = e.withHostFpu(HOSTFPU_DEFAULT).withRonanShape(RONAN_SHAPE_DEFAULT);
  if (b == eras::candytron) return "candytron";   // first: in a reduced build the catalog collapses onto it
  if (b == eras::kkrieger2004) return "kkrieger2004";
  if (b == eras::v5public) return "v5public";
  if (b == eras::werkkzeug1) return "werkkzeug1";
  if (b == eras::werkkzeug3) return "werkkzeug3";
  if (b == eras::werkkzeug3.with(DELTA_NO_RONAN_CHANNEL, Era::Old))
    return "werkkzeug3 (no Ronan)";
  if (b == eras::fr08) return "fr08";
  if (b == eras::flybye) return "flybye";
  if (b == eras::fr014) return "fr014";
  if (b == eras::fr019) return "fr019";
  if (b == eras::fr022) return "fr022";
  if (b == eras::brullwurfel) return "brullwurfel";
  if (b == eras::release2004) return "release2004";
  if (e.overridden == 0u && e.base == 2) return "v2 (format baseline)";
  return "custom";
}

// RENDERFPU_PC64_CHOP is only valid for the behavior it was proven on: the xr
// code paths hardcode werkkzeug1's rows (v5 "no dc bias", FM depth, OSM,
// NATIVE_FSIN, noise, chanmod, ...) and were verified against ino alone. So the
// mode is honoured only when EVERY ledger row resolves like eras::werkkzeug1
// (hostFpu/ronanShape are not xr inputs). Any other era requesting PC64_CHOP
// renders as RENDERFPU_PC24_CHOP -- same chop CW family, the proven PC24 paths
// -- instead of silently running v5 xr code on, say, a v1 song. See
// docs/ACCURACY.md#render-time-chop.
inline constexpr bool renderFpuPc64Valid(const Era &e)
{
  if (e.isAuto()) return false;
  for (int d = 0; d < DELTA_COUNT; d++)
    if (e.old((V2Delta)d) != eras::werkkzeug1.old((V2Delta)d)) return false;
  return true;
}

// The mode the engine actually renders `e` with (PC64_CHOP degrades to PC24_CHOP
// where renderFpuPc64Valid() is false).
inline constexpr RenderFpu effectiveRenderFpu(const Era &e)
{
  return (e.renderFpu == RENDERFPU_PC64_CHOP && !renderFpuPc64Valid(e)) ? RENDERFPU_PC24_CHOP
                                                                         : e.renderFpu;
}

#if V2_VER_MIN == 0 && V2_VER_MAX == 6
static_assert(renderFpuPc64Valid(eras::werkkzeug1), "werkkzeug1 is the proven PC64 era");
static_assert(!renderFpuPc64Valid(eras::kkrieger2004), "PC64 chop is werkkzeug1-only");
static_assert(!eras::kkrieger2004.old(DELTA_CRUSHER_SPLIT_GAIN1), "kkrieger2004 folds crusher gain1");
static_assert(!eras::kkrieger2004.old(DELTA_CC6_HICUT), "kkrieger2004 dropped ch15 CC6 hicut");
static_assert(eras::kkrieger2004.old(DELTA_CHANMOD_NO_VOICE_SRC), "kkrieger2004 skips src>=8 chan mods");
static_assert(!eras::kkrieger2004.old(DELTA_NO_MODSRC_NOTE), "kkrieger2004 has the Note mod source");
static_assert(eras::werkkzeug1.old(DELTA_NO_MODSRC_NOTE), "werkkzeug1 has no Note mod source");
static_assert(eras::werkkzeug1 != eras::kkrieger2004, "werkkzeug1 differs from kkrieger2004");
static_assert(eras::werkkzeug1.renderFpu == RENDERFPU_PC64_CHOP, "werkkzeug1 renders PC64+chop");
static_assert(!eras::werkkzeug3.old(DELTA_NO_MODSRC_NOTE), "werkkzeug3 has the Note mod source");
static_assert(!eras::release2004.old(DELTA_NO_MODSRC_NOTE), "release2004 has the Note mod source");
static_assert(eras::werkkzeug3.poolSize() == 32, "werkkzeug3 pool is 32");
static_assert(eras::fr022.old(DELTA_NOISE_LCG_MSVC) && eras::fr022.old(DELTA_OSC_FREQ_CONST) &&
              eras::fr022.old(DELTA_TICK_BEFORE_SET) && eras::fr022.old(DELTA_SUBFRAME_RENDER) &&
              eras::fr022.old(DELTA_RVB_E_FULLPREC), "fr022 is the old-core candytron");
static_assert(eras::fr022 != eras::candytron, "fr022 differs from candytron");
static_assert(eras::fr022.old(DELTA_LFO_SH_LCG_MSVC), "fr022 LFO S&H is the old MSVC LCG");
static_assert(eras::brullwurfel.old(DELTA_NOISE_LCG_MSVC) && eras::brullwurfel.old(DELTA_OSC_FREQ_CONST) &&
              !eras::brullwurfel.old(DELTA_LFO_SH_LCG_MSVC) && !eras::brullwurfel.old(DELTA_TICK_BEFORE_SET) &&
              !eras::brullwurfel.old(DELTA_SUBFRAME_RENDER) && !eras::brullwurfel.old(DELTA_RVB_E_FULLPREC) &&
              eras::brullwurfel.old(DELTA_NO_RONAN_CHANNEL),
              "brullwurfel: old osc noise + freq const + no ch15 Ronan, candytron render driver/reverb/LFO S&H");
static_assert(eras::brullwurfel != eras::candytron && eras::brullwurfel != eras::fr022,
              "brullwurfel is its own build");
static_assert(eras::candytron.old(DELTA_RONAN_POW_FIST) && eras::kkrieger2004.old(DELTA_RONAN_POW_FIST) &&
              eras::werkkzeug1.old(DELTA_RONAN_POW_FIST), "v5 Ronan builds use the fprem pow");
static_assert(!eras::werkkzeug3.old(DELTA_RONAN_POW_FIST) && !eras::release2004.old(DELTA_RONAN_POW_FIST),
              "v6 Ronan builds use the fist pow");
static_assert(eras::werkkzeug3.old(DELTA_NO_MOOG), "werkkzeug3 has no moog");
static_assert(eras::werkkzeug3.old(DELTA_NO_VOICE_DCF), "werkkzeug3 has no voice DCF");
static_assert(eras::werkkzeug3.old(DELTA_NO_CHAN_DCF), "werkkzeug3 has no chan DCF");
static_assert(eras::werkkzeug3.old(DELTA_NO_MASTER_DCF), "werkkzeug3 has no master DCF");
static_assert(eras::werkkzeug3.old(DELTA_RDTSC_SEED), "werkkzeug3 uses rdtsc seeds");
static_assert(eras::werkkzeug3.old(DELTA_KEYSYNC_OSC_ONLY), "werkkzeug3 keysync is osc-only");
static_assert(eras::werkkzeug3.old(DELTA_SVF_NO_DCO_UNDO), "werkkzeug3 SVF omits -fcdcoffset undo");
static_assert(!eras::werkkzeug3.old(DELTA_NO_DCOFFSET), "werkkzeug3 injects fcdcoffset");
static_assert(!eras::werkkzeug3.old(DELTA_NO_AUX_BUSSES), "werkkzeug3 has v6 aux busses");
static_assert(!eras::werkkzeug3.old(DELTA_CHANMOD_NO_VOICE_SRC), "werkkzeug3 applies all chan mod srcs");
static_assert(!eras::werkkzeug3.old(DELTA_NO_RONAN_CHANNEL), "werkkzeug3 enables Ronan by default");
static_assert(eras::werkkzeug3.old(DELTA_RONAN_MEMSET_RESET), "werkkzeug3 Ronan CC4 memsets");
static_assert(!eras::release2004.old(DELTA_RONAN_MEMSET_RESET), "release2004 Ronan CC4 is the light reset");
static_assert(eras::candytron.old(DELTA_RONAN_MEMSET_RESET) && eras::kkrieger2004.old(DELTA_RONAN_MEMSET_RESET),
              "v5 Ronan CC4 memsets");
static_assert(!eras::release2004.old(DELTA_SVF_NO_DCO_UNDO), "release2004 SVF undoes fcdcoffset");
static_assert(Era::v(6).with(DELTA_NO_MOOG, Era::New) == Era::v(6), "Era::operator== checks effective behavior");
static_assert(eras::werkkzeug3 != eras::release2004, "werkkzeug3 differs behaviorally from release2004");
#endif

} // namespace v2redux

#endif // V2ERAS_H_
