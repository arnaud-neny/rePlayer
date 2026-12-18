// v2math -- project-owned transcendentals for the portable V2 player.
//
// WHY OWNED: libm differs per OS/version, so any libm call in the audio path
// makes renders host-tinted. These implementations are fixed C++ with
// hardcoded constants (provenance: test/gen_constants.py), giving
// bit-identical results on every IEEE-754 host.
//
// WHY THIS SHAPE: the original synths run the x87 with PC=24 (24-bit
// significand rounding on every arithmetic op) but compute transcendentals
// (f2xm1/fyl2x/fsin/fpatan) at ~64-bit internal precision. Each function here
// mirrors one asm kernel's ROUNDING STRUCTURE: high-precision (double) core,
// with explicit float32 roundings exactly where the asm rounds at PC=24.
// Mirrored kernels (synth.asm:355-408 + the year-2000 binary):
//   pow2f    <- asm pow2: fprem | f2xm1 | faddp(24-bit) | fscale(exact)
//   powf24   <- asm pow:  fyl2x(64-bit) feeding the pow2 tail
//   oscfreqi <- syOscChgPitch freq tail: fmul fci12 | pow2 | fmul base | fistp
//   atanf24 / odGain2 <- fld1;fpatan (64-bit) [+ fdiv 24-bit]
//   sinf24   <- fsin (v0 sine osc/LFO; host x87 fsin was vendor-dependent --
//               this is the one place "bit-exact to history" never existed)
//
// Accuracy: double cores are accurate to ~2^-55 (vs the x87's ~2^-64), so the
// float32-rounded results match the x87's in all but ties closer than 2^-30
// ULP -- expected a handful of 1-ULP flips per song, identical on every host,
// covered by the published epsilon.
//
// Allowed <math.h> usage (exact / correctly-rounded BY DEFINITION, therefore
// deterministic everywhere): ldexp(f), frexp, trunc(f), floor(f), fmod(f),
// sqrt(f), fabs(f), lrint(f). No approximating libm calls (exp/log/sin/...).

#ifndef V2MATH_H_
#define V2MATH_H_

#include <math.h>
#include <stdint.h>
#include <fenv.h>
#include <float.h>
#ifdef _MSC_VER
#include <intrin.h>
#pragma fenv_access(on)   // fesetround is used below (RneScope) and in v2core.cpp
#define V2_COMPILER_BARRIER() _ReadWriteBarrier()
#else
#define V2_COMPILER_BARRIER() asm volatile("" ::: "memory")
#endif

namespace v2redux {
namespace vm {
// --- RZ render mode (Era::renderFpu chop) ----------------------------------
// g_rz is set by the synth entry points (RenderFpuScope in v2core.cpp) while
// the SSE rounding mode is round-toward-zero, emulating the x87 under CW
// 0x0c3f (PC24 + chop). Everything below is a no-op when g_rz is false.
//  * mulf24/addf24: (float)(double op) -- exact under RZ, since
//    trunc24(trunc53(x)) == trunc24(x); the Veltkamp/TwoSum forms need RNE.
//  * the double cores (exp2/log2/sin/cos/atan) are accuracy-engineered for RNE
//    and run under an RneScope (lrint also follows the mode).
inline thread_local bool g_rz = false;
// --- xr: the "x87 register" type (RENDERFPU_PC64_CHOP) ------------------------
// ino's render CW is PC64 + chop: every value that stays in an x87 register
// between two m32 stores carries a 64-bit mantissa, truncated at every op.
// xr is that register: long double where it IS the x87 80-bit format (x86
// GCC/Clang, LDBL_MANT_DIG==64) -- the compiler emits the same fadd/fmul under
// the same CW, bit-exact -- and double elsewhere (MSVC x64, ARM, or
// -DV2_FORCE_XR_DOUBLE: an approximation of the 64-bit mantissa; measured on
// ino over 405 s: max|d| 4.3e-7, 0.34% of the finite samples differ). The xr code paths do arithmetic in xr
// and cast to float only where the asm stores m32 (fstp dword): the cast is a
// chop under RZ, like the store.
#if (defined(__GNUC__) || defined(__clang__)) && (defined(__i386__) || defined(__x86_64__)) && LDBL_MANT_DIG == 64 && !defined(V2_FORCE_XR_DOUBLE)
typedef long double xr;
#define V2_XR_EXACT 1
inline unsigned short x87GetCw() { unsigned short cw; asm volatile("fnstcw %0" : "=m"(cw) :: "memory"); return cw; }
inline void x87SetCw(unsigned short cw) { asm volatile("fldcw %0" :: "m"(cw) : "memory"); }
inline void x87ClearEx() { asm volatile("fnclex" ::: "memory"); }
inline unsigned short x87Status() { unsigned short sw; asm volatile("fnstsw %0" : "=m"(sw) :: "memory"); return sw; }
#else
typedef double xr;
#define V2_XR_EXACT 0
// No x87 here. The reverb's fstsw UE test (any m32 store that went tiny+inexact
// since fnclex) is emulated with the C99 sticky underflow flag, which the
// double->float stores raise the same way (tininess is judged after rounding
// instead of before, a difference at the exact denormal boundary only).
inline unsigned short x87GetCw() { return 0; }
inline void x87SetCw(unsigned short) {}
inline void x87ClearEx() { V2_COMPILER_BARRIER(); feclearexcept(FE_UNDERFLOW); V2_COMPILER_BARRIER(); }
inline unsigned short x87Status() { V2_COMPILER_BARRIER(); return fetestexcept(FE_UNDERFLOW) ? 0x10 : 0; }
#endif
struct RneScope {            // run a double core under round-to-nearest
  int old; bool on;
  RneScope() : old(0), on(g_rz) { if (on) { old = fegetround(); fesetround(FE_TONEAREST); V2_COMPILER_BARRIER(); } }
  ~RneScope() { if (on) { V2_COMPILER_BARRIER(); fesetround(old); } }
};

// ---------------------------------------------------------------------------
// generated constants (test/gen_constants.py, decimal 60-digit)
// ---------------------------------------------------------------------------

// 2^(k/32), k=0..31, double-double
static const double kExp2Tab[32][2] = {
  { 1.0, 0.0 },
  { 1.0218971486541166, 5.109225028973444e-17 },
  { 1.0442737824274138, 8.551889705537965e-17 },
  { 1.0671404006768237, -7.899853966841582e-17 },
  { 1.0905077326652577, -3.046782079812471e-17 },
  { 1.1143867425958924, 1.0410278456845571e-16 },
  { 1.1387886347566916, 8.912812676025408e-17 },
  { 1.1637248587775775, 3.8292048369240935e-17 },
  { 1.189207115002721, 3.982015231465646e-17 },
  { 1.215247359980469, -7.712630692681488e-17 },
  { 1.241857812073484, 4.658027591836937e-17 },
  { 1.2690509571917332, 2.667932131342186e-18 },
  { 1.2968395546510096, 2.5382502794888315e-17 },
  { 1.3252366431597413, -2.8587312100388614e-17 },
  { 1.3542555469368927, 7.70094837980299e-17 },
  { 1.383909881963832, -6.770511658794786e-17 },
  { 1.4142135623730951, -9.667293313452913e-17 },
  { 1.4451808069770467, -3.0237581349939873e-17 },
  { 1.4768261459394993, -3.483994556892796e-17 },
  { 1.5091644275934228, -1.016455327754295e-16 },
  { 1.5422108254079407, 7.949834809697621e-17 },
  { 1.5759808451078865, -1.0136916471278304e-17 },
  { 1.6104903319492543, 2.4707192569797888e-17 },
  { 1.645755478153965, -1.0125679913674773e-16 },
  { 1.681792830507429, 8.199010020581497e-17 },
  { 1.718619298122478, -1.851380418263111e-17 },
  { 1.7562521603732995, 2.960140695448873e-17 },
  { 1.7947090750031072, 1.8227458427912087e-17 },
  { 1.8340080864093424, 3.283107224245627e-17 },
  { 1.8741676341103, -6.122763413004143e-17 },
  { 1.9152065613971474, -1.0619946056195963e-16 },
  { 1.9571441241754002, 8.960767791036668e-17 },
};

// 2^t - 1 = sum c[n] t^n  (c[n] = ln2^n / n!), |t| <= 1/64
static const double kExp2m1C[7] = {
  0.6931471805599453,    // ln2^1/1!
  0.24022650695910072,   // ln2^2/2!
  0.05550410866482158,   // ln2^3/3!
  0.009618129107628477,  // ln2^4/4!
  0.0013333558146428443, // ln2^5/5!
  0.0001540353039338161, // ln2^6/6!
  1.5252733804059841e-05,// ln2^7/7!
};

// log2(1 + j/32), j=0..32, double-double
static const double kLog2Tab[33][2] = {
  { 0.0, 0.0 },
  { 0.044394119358453436, 1.3338680039226223e-18 },
  { 0.0874628412503394, 6.765321226991275e-18 },
  { 0.12928301694496647, -1.147571414337692e-17 },
  { 0.16992500144231237, -1.0448980122780218e-17 },
  { 0.20945336562894978, -1.747801539116594e-18 },
  { 0.2479275134435855, 3.8662183541602335e-18 },
  { 0.28540221886224837, -2.726283638197372e-17 },
  { 0.32192809488736235, -3.717019964142682e-19 },
  { 0.3575520046180837, 1.8984820907705057e-17 },
  { 0.3923174227787603, -1.6328502208352762e-17 },
  { 0.42626475470209796, -1.9932012137193316e-17 },
  { 0.45943161863729726, -3.8053583859449705e-19 },
  { 0.4918530963296747, -1.0820682119194486e-17 },
  { 0.5235619560570128, 3.838472289082233e-17 },
  { 0.5545888516776374, -1.2269989151629687e-17 },
  { 0.5849625007211562, -5.224490061390109e-18 },
  { 0.6147098441152082, -2.2208024293925304e-17 },
  { 0.6438561897747247, -7.434039928285364e-19 },
  { 0.6724253419714956, -2.6214744450027748e-17 },
  { 0.7004397181410922, -2.2038346320583612e-17 },
  { 0.7279204545631992, -2.476475356878588e-17 },
  { 0.7548875021634686, -1.5673470184170328e-17 },
  { 0.7813597135246596, -7.522378350087652e-19 },
  { 0.8073549220576041, 4.4407139084295174e-17 },
  { 0.8328900141647416, 5.415287952402795e-17 },
  { 0.8579809951275721, 3.2653869625311436e-17 },
  { 0.8826430493618412, 2.2296523086165164e-17 },
  { 0.9068905956085185, 4.991495917345345e-17 },
  { 0.9307373375628862, 4.094087911381388e-17 },
  { 0.9541963103868752, -3.7239566747188146e-17 },
  { 0.9772799234999164, 3.395815896151496e-17 },
  { 1.0, 0.0 },
};

static const double kTwoOverLn2 = 2.8853900817779268;

// Taylor coeffs for |t| <= pi/4: sin t = t + t^3*(S0 + S1 t^2 + ...),
// cos t = 1 + t^2*(C0 + C1 t^2 + ...)
static const double kSinC[8] = {
  -0.16666666666666666,   //-1/3!
  0.008333333333333333,   // 1/5!
  -0.0001984126984126984, //-1/7!
  2.7557319223985893e-06, // 1/9!
  -2.505210838544172e-08, //-1/11!
  1.6059043836821613e-10, // 1/13!
  -7.647163731819816e-13, //-1/15!
  2.8114572543455206e-15, // 1/17!
};
static const double kCosC[8] = {
  -0.5,                   //-1/2!
  0.041666666666666664,   // 1/4!
  -0.001388888888888889,  //-1/6!
  2.48015873015873e-05,   // 1/8!
  -2.755731922398589e-07, //-1/10!
  2.08767569878681e-09,   // 1/12!
  -1.1470745597729725e-11,//-1/14!
  4.779477332387385e-14,  // 1/16!
};

// atan(j/8), j=0..8, double-double
static const double kAtanTab[9][2] = {
  { 0.0, 0.0 },
  { 0.12435499454676144, -3.1253241424539383e-18 },
  { 0.24497866312686414, 1.0698755618734451e-17 },
  { 0.35877067027057225, -2.4623815582638635e-17 },
  { 0.4636476090008061, 2.2698777452961687e-17 },
  { 0.5585993153435624, -5.4556305485916264e-18 },
  { 0.6435011087932844, 1.5834785051444286e-17 },
  { 0.7188299996216245, -2.1478388444456983e-17 },
  { 0.7853981633974483, 3.061616997868383e-17 },
};

static const double kPiHi = 3.141592653589793;
static const double kPiO2Hi = 1.5707963267948966, kPiO2Lo = 6.123233995736766e-17;
// Cody-Waite 3-part pi/2 (33+33+rest bits) for sin range reduction
static const double kPio2A = 1.5707963267341256;
static const double kPio2B = 6.077100506303966e-11;
static const double kPio2C = 2.0222662487959506e-21;
static const double kTwoOverPi = 0.6366197723675814;

// fci12 -- the asm's `dd 0.083333333333` (a 24-bit float that is NOT 1/12;
// see synth_core.cpp v2_fci12). Must be float so oscfreqi multiplies the
// same value the asm loads with `fmul dword`.
static const float kFci12 = 0.083333333333f;

// ---------------------------------------------------------------------------
// double-precision cores (~2^-55)
// ---------------------------------------------------------------------------

// 2^r for r in (-1, 1): table 2^(k/32) (double-double) * poly(2^t-1), |t|<=1/64
inline double exp2Core(double r)
{
  RneScope rne_;
  int k = (int)lrint(r * 32.0);            // -32..32
  double t = r - (double)k * 0.03125;      // exact (Sterbenz)
  double q = t * (kExp2m1C[0] + t * (kExp2m1C[1] + t * (kExp2m1C[2] +
             t * (kExp2m1C[3] + t * (kExp2m1C[4] + t * (kExp2m1C[5] +
             t * kExp2m1C[6]))))));        // 2^t - 1
  int kk = k + 32;                         // 0..64
  const double *T = kExp2Tab[kk & 31];
  double m = T[0] + (T[0] * q + (T[1] + T[1] * q));
  return ldexp(m, (kk >> 5) - 1);          // exact scale
}

// log2(x) for finite double x > 0, absolute error ~2^-55
inline double log2CoreD(double x)
{
  RneScope rne_;
  int ex;
  double m = frexp(x, &ex);       // m in [0.5, 1)
  m *= 2.0;
  ex -= 1;                                 // m in [1, 2)
  int j = (int)lrint((m - 1.0) * 32.0);    // 0..32
  double Tj = 1.0 + (double)j * 0.03125;   // exact
  double s = (m - Tj) / (m + Tj);          // |s| <= ~1/128
  double s2 = s * s;
  // series terms are literals (1/3, 1/5, 1/7 rounded to nearest): under
  // -frounding-math a literal division is not folded and would run in whatever
  // mode the caller has (the RZ render scope).
  double p = kTwoOverLn2 * s * (1.0 + s2 * (0.3333333333333333 + s2 * (0.2 +
             s2 * 0.14285714285714285)));  // 2*atanh(s)/ln2
  return (double)ex + (kLog2Tab[j][0] + (p + kLog2Tab[j][1]));
}
// the same for a finite float x > 0
inline double log2Core(float xf) { return log2CoreD((double)xf); }

inline double sinPoly(double t)            // |t| <= pi/4
{
  double w = t * t;
  return t + t * w * (kSinC[0] + w * (kSinC[1] + w * (kSinC[2] + w * (kSinC[3] +
         w * (kSinC[4] + w * (kSinC[5] + w * (kSinC[6] + w * kSinC[7])))))));
}
inline double cosPoly(double t)            // |t| <= pi/4
{
  double w = t * t;
  return 1.0 + w * (kCosC[0] + w * (kCosC[1] + w * (kCosC[2] + w * (kCosC[3] +
         w * (kCosC[4] + w * (kCosC[5] + w * (kCosC[6] + w * kCosC[7])))))));
}

// sin(x) for float-origin x (synth feeds |x| < ~few*2pi; reduction good to
// |x| ~ 1e6), absolute error ~2^-55
inline double sinCore(double x)
{
  RneScope rne_;
  int n = (int)lrint(x * kTwoOverPi);
  double t = x - (double)n * kPio2A;
  t -= (double)n * kPio2B;
  t -= (double)n * kPio2C;                 // x - n*pi/2, |t| <= pi/4
  switch (n & 3) {
  default:
  case 0: return sinPoly(t);
  case 1: return cosPoly(t);
  case 2: return -sinPoly(t);
  case 3: return -cosPoly(t);
  }
}

// fsin; fmul g -- the year-2000 sine oscillator (syOscRender @0x40a646): the
// unrounded 64-bit fsin result feeds the gain multiply. Computed as one double
// product rounded to float: matches the x87 single float32 rounding except at
// near-ties (sinCore is ~2^-55 accurate vs x87's 2^-64; the product is rounded
// to 53 then 24 bits). Verified empirically against the binaries.
inline float sinMulf24(float x, float g) { return (float)((double)g * sinCore((double)x)); }

// cos(x) = sin(x + pi/2): same reduction, quadrant shifted by one. Computed
// directly (no pi/2 add) so it shares sinCore's determinism / accuracy.
inline double cosCore(double x)
{
  RneScope rne_;
  int n = (int)lrint(x * kTwoOverPi);
  double t = x - (double)n * kPio2A;
  t -= (double)n * kPio2B;
  t -= (double)n * kPio2C;                 // x - n*pi/2, |t| <= pi/4
  switch ((n + 1) & 3) {
  default:
  case 0: return sinPoly(t);
  case 1: return cosPoly(t);
  case 2: return -sinPoly(t);
  case 3: return -cosPoly(t);
  }
}

inline double atan01(double a)             // 0 <= a <= 1 (callers hold the RneScope)
{
  int j = (int)lrint(a * 8.0);             // 0..8
  double c = (double)j * 0.125;            // exact
  double t = (a - c) / (1.0 + a * c);      // |t| <= 1/16
  double w = t * t;
  // -1/3, 1/5, -1/7, 1/9, -1/11 as nearest-rounded literals (see log2Core)
  double p = t + t * w * (-0.3333333333333333 + w * (0.2 + w * (-0.14285714285714285 +
             w * (0.1111111111111111 + w * (-0.09090909090909091)))));
  return kAtanTab[j][0] + (p + kAtanTab[j][1]);
}

inline double atanCore(double x)           // any finite x
{
  RneScope rne_;                           // covers 1.0/a and the pi/2 recombination too
  double a = fabs(x);
  double r;
  if (a > 1.0)
    r = kPiO2Hi - (atan01(1.0 / a) - kPiO2Lo);
  else
    r = atan01(a);
  return x < 0.0 ? -r : r;
}

// ---------------------------------------------------------------------------
// asm-kernel mirrors (float32 roundings exactly where the x87 rounds at PC=24)
// ---------------------------------------------------------------------------

// asm pow2 (synth.asm:388): 2^y. fprem splits y; f2xm1+faddp produce the
// 24-bit-rounded mantissa; fscale is an exact power-of-2 scale.
inline float pow2f(float y)
{
  float yi = truncf(y);                    // fprem/fscale integer part
  double r = (double)y - (double)yi;       // exact, in (-1, 1)
  float m24 = (float)exp2Core(r);          // the faddp PC=24 rounding
  return ldexpf(m24, (int)yi);             // exact (single rounding if subnormal)
}

// --- xr (PC64 chop) transcendental/convert helpers ---------------------------
// The asm's pow2 tail (fld1; fld st1; fprem; f2xm1; faddp; fscale; fstp st1)
// at a 64-bit mantissa. Where xr is the x87 long double the real instructions
// run (bit-exact incl. the chop rounding of f2xm1/faddp, same CPU family as the
// oracle); elsewhere a double core approximates it (~2^-53 relative).
// The portable (double) models of the x87 sequences, always compiled so
// test/mathcheck can compare them against the real instructions on x86.
inline double xrPow2Dbl(double d)
{
  RneScope rne_;                           // exp2Core's contract: run under RNE
  double di = trunc(d);
  return ldexp(exp2Core(d - di), (int)di);
}
inline double xrAtanDbl(double y) { return atanCore(y); } // the port's own core, never libm

inline xr xrPow2(xr x)
{
#if V2_XR_EXACT
  xr r = x;
  asm volatile("fld1\n\tfld %%st(1)\n\tfprem\n\tf2xm1\n\tfaddp\n\tfscale\n\tfstp %%st(1)"
               : "+t"(r) :: "st(1)", "st(2)");
  return r;
#else
  return (xr)xrPow2Dbl((double)x);
#endif
}

// fldpi at the current RC (chop: the round-down 64-bit pi, ...C234).
inline xr xrPi()
{
#if V2_XR_EXACT
  xr r; asm volatile("fldpi" : "=t"(r)); return r;
#else
  return (xr)3.14159265358979323846264338327950288L;
#endif
}

// fld1; fpatan: atan(y) at register width (chop).
inline xr xrAtan(xr y)
{
#if V2_XR_EXACT
  xr r = y;
  asm volatile("fld1\n\tfpatan" : "+t"(r) :: "st(1)");
  return r;
#else
  return (xr)xrAtanDbl((double)y);
#endif
}

// fmod at register width: fprem's exact remainder (fmod is exact, so fmodl and
// fprem agree; the long double overload is named explicitly, not left to C++
// overload resolution).
inline xr xrFmod(xr x, xr y)
{
#if V2_XR_EXACT
  return fmodl(x, y);
#else
  return fmod(x, y);
#endif
}

// fistp under RC=chop: truncation; out of range / NaN -> integer indefinite.
inline int32_t xrFistp(xr v)
{
  if (!(v > (xr)-2147483649.0 && v < (xr)2147483648.0))
    return (int32_t)0x80000000;
  return (int32_t)v;
}

// fsqrt at the x87 register width (chop under the render CW).
inline xr xrSqrt(xr v)
{
#if V2_XR_EXACT
  xr r = v;
  asm volatile("fsqrt" : "+t"(r));
  return r;
#else
  return (xr)sqrt((double)v);
#endif
}

// fcos at the x87 register width (unrounded under the render CW).
inline xr xrFcos(xr v)
{
#if V2_XR_EXACT
  xr r = v;
  asm volatile("fcos" : "+t"(r));
  return r;
#else
  return (xr)cosCore((double)v);
#endif
}

// fldl2e at the current RC (chop: the round-down 64-bit log2(e)).
inline xr xrL2e()
{
#if V2_XR_EXACT
  xr r; asm volatile("fldl2e" : "=t"(r)); return r;
#else
  return (xr)1.4426950408889634073599246810018921L;
#endif
}

// fyl2x: y * log2(x) at register width (the asm pow's first half).
inline xr xrFyl2x(xr y, xr x)
{
#if V2_XR_EXACT
  xr r = x;
  asm volatile("fyl2x" : "+t"(r) : "u"(y) : "st(1)");
  return r;
#else
  return y * (xr)log2CoreD((double)x);
#endif
}

// asm pow (synth.asm:399): base^e via fyl2x (64-bit) feeding the pow2 tail.
inline float powf24(float base, float e)
{
  double t = (double)e * log2Core(base);   // fyl2x
  double ti = trunc(t);
  float m24 = (float)exp2Core(t - ti);
  return ldexpf(m24, (int)ti);
}

// fistp (round-to-nearest-even, the x87 default mode). Out-of-range/NaN
// stores the INTEGER INDEFINITE 0x80000000 on the x87 -- lrintf is UB there,
// so mirror the exact semantics explicitly (extreme pitches CAN overflow the
// 32-bit osc freq; determinism requires the same defined result everywhere).
inline int32_t fistp(float x)
{
  float r = rintf(x);                      // RNE, exact
  if (!(r >= -2147483648.0f && r < 2147483648.0f))
    return (int32_t)0x80000000;            // x87 integer indefinite (also NaN)
  return (int32_t)r;
}

// syOscChgPitch freq tail (one x87 sequence in the asm; see synth_core.cpp
// v2_oscfreq): round( 2^((pitch+note-60) * fci12) * basefreq )
inline int32_t oscfreqi(float pno, float base)
{
  float t = pno * kFci12;                  // fmul dword (24-bit)
  float m = pow2f(t);                      // pow2 tail
  return fistp(m * base);                  // fmul (24-bit) + fistp
}

// fld1; fpatan -- the year-2000 native atan (overdrive waveshaper)
inline float atanf24(float x) { return (float)atanCore((double)x); }

// fld1; fpatan; fmul g -- the year-2000 overdrive render (syDistRenderMono
// @0x40ab88). fpatan's 64-bit result stays UNROUNDED in the register when the
// fmul consumes it, so the x87 rounds the product to float32 once; going
// through atanf24() first double-rounds. This helper matches the x87 except at
// near-ties (atanCore ~2^-55 vs x87 2^-64; product rounded to 53 then 24 bits).
// Verified empirically against the genuine binary.
inline float atanMulf24(float x, float g) { return (float)((double)g * atanCore((double)x)); }

// fsin -- the year-2000 native sine (osc sine / LFO). Host fsin was
// CPU-vendor-dependent; this fixed implementation is the portable reference.
inline float sinf24(float x) { return (float)sinCore((double)x); }

// fcos -- deterministic stand-in for the set-time x87 fcos (boost-EQ coeff);
// libm cos is not correctly-rounded, so it differs per arch/vendor.
inline float cosf24(float x) { return (float)cosCore((double)x); }

// dist OVERDRIVE setup tail (asm .mode1, synth.asm:1831-1838):
// gain2 = (param1/128) / atan(gain1); fpatan full precision, fdiv rounds.
inline float odGain2(float p1g, float gain1)
{
  return (float)((double)p1g / atanCore((double)gain1));
}


// ---------------------------------------------------------------------------
// single-rounding float ops with a double (qword) operand
// ---------------------------------------------------------------------------
// The asm does `fmul/fadd qword [const]` on the x87 at PC=24: the EXACT result
// of (float op double) is rounded ONCE to 24 bits. Writing it as
// (float)((double)a OP c) rounds twice (to 53 bits, then 24) and is wrong
// whenever the double lands exactly on a float midpoint while the exact value
// does not (measured: 33 of 251M fastatan inputs, <=2 ULP).
//
// These helpers compute the exact result as an unevaluated sum s+e of doubles
// (error-free transforms, plain double +,-,* only -- no fma, no long double, no
// fenv), then round once: (float)s is correct unless s is exactly a float
// midpoint and e != 0, in which case the neighbour on e's side is chosen.
// Requires round-to-nearest-even double arithmetic without excess precision
// (SSE2 / aarch64 / MSVC x64; not x87 FPU codegen). Overflow and denormals
// are handled; non-finite inputs fall through to (float)s.
//
// Overflow/denormal handling follows IEEE *float* (8-bit exponent), not the x87
// register's 15-bit exponent: a result beyond FLT_MAX rounds to inf here, where
// the real FPU would hold it unrounded until stored. Irrelevant for the call
// sites' ranges (fastatan/fastsin operands are far from either end). A result
// at or past the FLT_MAX/2^128 midpoint (2^128 - 2^103) rounds to inf, below it
// to FLT_MAX; the midpoint itself ties to even, i.e. inf.

namespace detail {
inline uint64_t d2u(double d) { union { double d; uint64_t u; } x; x.d = d; return x.u; }

// round the exact value s+e (|e| <= half ulp of s) to float, once.
inline float roundOnce(double s, double e)
{
  float f = (float)s;
  if (!(e > 0.0 || e < 0.0)) return f; // exact (or NaN): nothing to fix
  double fd = (double)f;
  if (fd == s) return f;               // s representable; e is below tie range
  double as = fabs(s);
  // (float)s overflowed to inf: only the exact FLT_MAX/2^128 midpoint can still
  // round back to FLT_MAX (when e pulls it below); any other |s| beyond range
  // is already past the midpoint, so the bit-pattern test below must not run.
  if (f == INFINITY || f == -INFINITY)
    if (as != 340282356779733661637539395458142568448.0) return f;  // 2^128 - 2^103
  bool mid;
  if (as < 1.17549435082228751e-38)    // float denormal range: grid is 2^-149
  {
    double t = ldexp(as, 149);
    mid = (t - floor(t)) == 0.5;
  }
  else                                 // normal: double has 29 more bits than float
    mid = (d2u(s) & 0x1FFFFFFFull) == 0x10000000ull;
  if (!mid) return f;
  if (e > 0.0) return fd < s ? nextafterf(f, INFINITY) : f;  // want upper neighbour
  return fd > s ? nextafterf(f, -INFINITY) : f;              // want lower neighbour
}
} // namespace detail

// round_to_float(a * c) with a single rounding
inline float mulf24(float a, double c)
{
  if (g_rz) return (float)((double)a * c);   // RZ: trunc(trunc53(x)) == trunc24(x)
  // Veltkamp split: c = ch + cl, ch has <=26 bits, cl <=26 bits, so a*ch and
  // a*cl (24-bit a) are each exact in double.
  double t = c * 134217729.0;          // 2^27+1
  double ch = t - (t - c);
  double cl = c - ch;
  double p1 = (double)a * ch, p2 = (double)a * cl;
  double s = p1 + p2;                  // Fast2Sum: |p1| >= |p2| holds (ch dominates)
  double e = p2 - (s - p1);
  return detail::roundOnce(s, e);
}

// round_to_float(a + c) with a single rounding
inline float addf24(float a, double c)
{
  if (g_rz) return (float)((double)a + c);
  double ad = (double)a;
  double s = ad + c;                   // TwoSum
  double bb = s - ad;
  double e = (ad - (s - bb)) + (c - bb);
  return detail::roundOnce(s, e);
}

} // namespace vm
} // namespace v2redux

#endif // V2MATH_H_
