// ronan -- portable port of the V2 speech synthesizer (fork of the original ronan.cpp).
//
// "ronan heisst in wirklichkeit lisa. ich war nur zu faul zum renamen." --kb
//
// Changes vs the original original:
//  - the three MSVC __asm helpers are replaced by v2math owned kernels
//    (fistp, the agner-fog pow via log2/exp2 cores, exp via exp2 core) and
//    libm cos by a cos built on the same Cody-Waite reduction as vm::sinCore
//    -- no approximating libm in the audio path
//  - all file-scope mutable state moved into syWRonan (per-instance,
//    multi-instance requirement): the samplerate block `g`, the post-EQ
//    coefficient set d_peq1, SetFrame's static scratch, Process's static
//    deltaframe. The decoded phoneme table stays file-scope: it is CONSTANT
//    data (idempotently re-decoded from rawphonemes on every init).
//  - guarded by V2_RONAN (default on, v2redux.h) instead of RONAN
//
// STATUS: WORKING (2026-06-06). The earlier "audibly off" voice was a single
// porting bug: reset() (called by a CC4 text-select mid-song) must, in the memset
// builds (candytron, kkrieger, 12dolls, ino, Werkkzeug3, VSTi 1.0), zero the
// whole sequencer/DSP state like the original memset(workspace,0) -- it was only
// resetting curp/spos, leaving wait4on stuck, so the phoneme sequencer lagged
// the candytron binary by one syllable for the entire song. Fixed (see reset()).
// The public V2 1.5 core (release2004, VSTi 1.5, applied mediocrity) has a LIGHT
// CC4 reset instead (era row DELTA_RONAN_MEMSET_RESET): reset(false).
// Verified vs the candytron speech oracle (the generic oracle's ch15 solo + synthSetLyrics):
// ch15 speech solo corr 0.99966 (rms 0.0016), whole-song josie corr 0.99916
// (rms 0.0090 = the music-bed eps floor). V2_RONAN defaults to 1 (speech songs
// route ch15 through the vocal tract; with it OFF that channel leaks raw noise);
// build a speech-silent variant with -DV2_RONAN=0.
//
// The phoneme-transition pow(x, rank1/rank2) exists in two builds (era row
// DELTA_RONAN_POW_FIST): the fprem/fscale pow (candytron, kkrieger, ino; sFPow)
// and the fist pow (public V2 1.5 core, 12dolls, VSTi, Werkkzeug3 hybrids;
// sFPowFist), selected per instance by ronanCBSetFistPow.
//
// Render arithmetic is a per-instance mode (ronanCBSetRenderMode): PC24 nearest
// (N24) everywhere except eras::werkkzeug1 (ino, muddle), whose render CW is
// PC64+chop: there the Xr policy runs the render-time code on x87 register values
// (docs/ACCURACY.md#render-time-chop), bit-exact vs the Werkkzeug1 player.

#include "v2redux.h" // V2_RONAN

#if V2_RONAN

#include "v2core.h"  // portable type aliases (sF32, sU32, ...)
#include "v2math.h"

#include <math.h>    // fabsf, trunc, nearbyint, ldexp, nextafterf: exact; no approximating libm calls
#include <string.h>  // memset (reset())

namespace Ronan
{
using namespace v2redux;

	int mystrnicmp1(const char *a, const char *b)
	{
		sInt l=0;
		while (*a && *b)
			if ((*a++ | 0x20)!=(*b++ | 0x20))
				return 0;
			else
				l++;
		return *a?0:l;
	}

	static const sF32 PI = 3.1415926535897932384626433832795f;

	#include "phonemtab.h"

	// decoded phoneme table: constant data, written with identical values on
	// every ronanCBInit (delta-decode of rawphonemes) -- safe to share across
	// instances, all mutable STATE lives in syWRonan.
	static Phoneme phonemes[NPHONEMES];

	static const char *nix="";

	static const struct syldef
	{
		char syl[4];
		sS8  ptab[4];
	} syls[] = {
		{"sil",{50,-1,-1,-1}},
		{"ng",{38,-1,-1,-1}},
		{"th",{57,-1,-1,-1}},
		{"sh",{55,-1,-1,-1}},
		{"dh",{12,51,13,-1}},
		{"zh",{67,51,67,-1}},
		{"ch",{ 9,10,-1,-1}},
		{"ih",{25,-1,-1,-1}},
		{"eh",{16,-1,-1,-1}},
		{"ae",{ 1,-1,-1,-1}},
		{"ah",{60,-1,-1,-1}},
		{"oh",{39,-1,-1,-1}},
		{"uh",{42,-1,-1,-1}},
		{"ax",{ 0,-1,-1,-1}},
		{"iy",{17,-1,-1,-1}},
		{"er",{19,-1,-1,-1}},
		{"aa",{ 4,-1,-1,-1}},
		{"ao",{ 5,-1,-1,-1}},
		{"uw",{61,-1,-1,-1}},
		{"ey",{ 2,25,-1,-1}},
		{"ay",{28,25,-1,-1}},
		{"oy",{41,25,-1,-1}},
		{"aw",{45,46,-1,-1}},
		{"ow",{40,46,-1,-1}},
		{"ia",{26,27,-1,-1}},
		{"ea",{ 3,27,-1,-1}},
		{"ua",{43,27,-1,-1}},
		{"ll",{35,-1,-1,-1}},
		{"wh",{63,-1,-1,-1}},
		{"ix",{ 0,-1,-1,-1}},
		{"el",{34,-1,-1,-1}},
		{"rx",{53,-1,-1,-1}},
		{"h",{24,-1,-1,-1}},
		{"p",{47,48,49,-1}},
		{"t",{56,58,59,-1}},
		{"k",{31,32,33,-1}},
		{"b",{ 6, 7, 8,-1}},
		{"d",{11,14,15,-1}},
		{"g",{21,22,23,-1}},
		{"m",{36,-1,-1,-1}},
		{"n",{37,-1,-1,-1}},
		{"f",{20,-1,-1,-1}},
		{"s",{54,-1,-1,-1}},
		{"v",{62,51,62,-1}},
		{"z",{66,51,68,-1}},
		{"l",{34,-1,-1,-1}},
		{"r",{52,-1,-1,-1}},
		{"w",{63,-1,-1,-1}},
		{"q",{51,-1,-1,-1}},
		{"y",{65,-1,-1,-1}},
		{"j",{29,30,51,30}},
		{" ",{18,-1,-1,-1}},
	};
	#define NSYLS (sizeof(syls)/sizeof(syldef))

	// ---- owned transcendental helpers (replace the original __asm) -------------

	// the original sFtol: x87 fistp (round to nearest even)
	static inline sInt sFtol(const sF32 f) { return vm::fistp(f); }

	// the original sFPow (agner-fog x87 pow: fyl2x feeding a 2^frac*2^int split).
	// Same structure on the v2math double cores; base <= 0 returns 0 like the
	// asm's ftst/jz zero path (ronan never passes negatives).
	static sF64 sFPow(sF64 a, sF64 b)
	{
		if (!(a > 0.0)) return 0.0;
		double t = b * vm::log2Core((float)a);
		double ti = trunc(t);
		return ldexp(vm::exp2Core(t - ti), (int)ti);
	}

	// the FIST build's pow (DELTA_RONAN_POW_FIST new; applied mediocrity
	// 0x417f06..0x417f71, byte-identical in 12dolls, VSTi 1.0/1.5, spark, ...):
	// fyl2x; fist (round to nearest under the PC24-nearest render CW); fisub
	// (the fraction, rounded at PC24); f2xm1; fld1; faddp (PC24); 2^ti built
	// directly. Only meaningful under the N24 render policy. The fist rounds to
	// nearest whatever the host's rounding mode (RneScope covers the whole
	// function, the b*log2 multiply included).
	static sF64 sFPowFist(sF64 a, sF64 b)
	{
		if (!(a > 0.0)) return 0.0;
		vm::RneScope rne;
		double t = b * vm::log2Core((float)a);
		double ti = nearbyint(t);
		double fr = (double)(sF32)(t - ti);
		return ldexp((double)(sF32)vm::exp2Core(fr), (int)ti);
	}

	// ---- x87 rounding policies ------------------------------------------------
	// The demo's Ronan is x87 code. Per op it rounds to the control word's
	// precision: R() after every fadd/fsub/fmul/fdiv, St() on a store to a
	// float. Transcendentals (fcos, f2xm1, fprem, fscale) are not rounded,
	// except that the 1+f2xm1 faddp is. Render/ProcessMIDI run PC24 nearest
	// (N24; PC64+chop = Xr for eras::werkkzeug1, whose ProcessMIDI sets the same
	// CW 0x0f3f as render, so the CC4 reset and CC5 pow run under Xr too); the init-time code (SetSR, ronanCBInit's d_peq1 and "off" frames)
	// inherits the demo host's CW: candytron/kkrieger = 0x143f = PC24 round-
	// DOWN (D24), 12dolls = 0x027f = PC53 nearest (N53).
	// Rounding (N24/D24/N53/Xr) and code SHAPE are independent. Shape is a property
	// of the Ronan BUILD (Era::ronanShape), not of the CW, and holds at every
	// call site of that build (init, tick, CC4). The one coupling: render mode Xr
	// (eras::werkkzeug1 only) implies shape ShXr, whatever ronanShape says; the
	// other modes pick ShReg/ShSto from ronanShape:
	//   ShReg     (RONAN_SHAPE_DEFAULT: candytron, kkrieger) keeps register
	//     values across stores (lerp -> fmul pitch, 1-b2 / -rr in ResDef::set)
	//     and multiplies db2lin by the FLOAT 1/6 (0x3e2aaaab);
	//   ShSto     (RONAN_SHAPE_12DOLLS) re-reads the stored floats there and
	//     multiplies by the DOUBLE 1/6 (disassembled: ResDef::set @0x401a1b,
	//     db2lin @0x401aa6, one SetFrame @0x401b3b for init/tick/CC4).
	// (SetSR's fmul -0.5 is not a shape trait: multiplying by -0.5 is exact at
	// any precision, so it reads the same whether or not the quotient was stored.)
	// Under PC24 the store/register distinction vanishes (R == St); only the
	// 1/6 constant differs there.
	//
	// ---- render policies and code shapes ---------------------------------------
	// A policy P is the arithmetic the Ronan code runs under; every routine that
	// does arithmetic is templated on it, so a new x87 mode is one more policy
	// (+ shape), not a copy of the routines. P provides
	//   T          the type of a value held in a register between stores
	//   R(v)       rounding of an arithmetic result (fadd/fsub/fmul/fdiv)
	//   St(v)      the store to a float (fst/fstp dword)
	//   D(v)       the store to a double and reload (fstp qword; pow/exp args)
	//   Pi()       the constant pi (init-time code)
	//   Log2e()    fldl2e
	//   Cos(v)     fcos, unrounded
	//   Pow2(v)    2^v: the pow(2,.) tail, unrounded (db2lin, resonator exp)
	//   Exp(v)     e^(v*ln2) result as exp() hands it back (ResDef::set's r)
	//   Pow(a,b)   a^b (the phoneme-transition curve); a==0 -> 0
	//   PowFist    the same in the fist build (DELTA_RONAN_POW_FIST new); only N24
	//              has one, the others alias Pow
	//   Ftoi(v)    float -> int conversion (fistp: round or chop)
	//   RankFar(d) the |rank difference| > 8 test selecting the second target
	// N24/D24/N53 work on double and share the DblOps defaults; Xr works on the
	// x87 register type (vm::xr).
	// Shape is the code shape of the Ronan BUILD, independent of the policy:
	//   lerpReg  the frequency lerp stays in the register into the pitch fmul
	//            (else it is stored to a float first)
	//   setReg   ResDef::set's 1-b2 / -rr use the register values (else the
	//            stored b / c are re-read)
	//   Inv6()   the multiplier of db2lin: float 0x3e2aaaab or the double 1/6
	// (literals: no run-time divide under RZ)
	struct ShReg { static const bool lerpReg=true,  setReg=true;  static double Inv6() { return 0.1666666716337204; } };
	struct ShSto { static const bool lerpReg=false, setReg=false; static double Inv6() { return 0.16666666666666666; } };
	// the Werkkzeug1 build (ino, muddle; used with the Xr policy): the frequency
	// lerp is stored as a float before the pitch fmul (SetFrame @0x1005760),
	// ResDef::set keeps b2 / rr in registers (@0x10056bf), db2lin multiplies by
	// the float 1/6.
	struct ShXr  { static const bool lerpReg=false, setReg=true;  static double Inv6() { return 0.1666666716337204; } };

	static const double kLog2e = 1.4426950408889634074;

	template<class Self> struct DblOps
	{
		typedef double T;
		static double D(double v) { return v; }
		static double Log2e() { return kLog2e; }
		static double Cos(double v) { return vm::cosCore(v); }
		// the asm's 2^x tail (pow(2,x) / exp): fprem split, f2xm1, faddp (rounded
		// to the CW precision), fscale (exact)
		static double Pow2(double t)
		{
			double ti=trunc(t);
			return ldexp(Self::R(vm::exp2Core(t-ti)),(int)ti);
		}
		static double Exp(double t) { return Pow2(t); }
		static double Pow(double a, double b) { return sFPow(a,b); }
		static double PowFist(double a, double b) { return sFPowFist(a,b); }
		static sInt Ftoi(double v) { return sFtol((sF32)v); }
		static bool RankFar(double d) { return fabsf((sF32)d)>8.0f; }
	};

	struct N24 : DblOps<N24> { static double R(double v) { return (double)(sF32)v; }
	             static sF32 St(double v) { return (sF32)v; }
	             static double Pi() { return (double)PI; } };
	struct D24 : DblOps<D24> {
		static double R(double v) { return (double)St(v); }
		static sF32 St(double v)
		{
			sF32 f=(sF32)v;
			if ((double)f>v) f=nextafterf(f,-INFINITY);
			return f;
		}
		static double Pi() { return 3.141592502593994; /* pi chopped to float, 0x40490fda; literal */ }
	};
	struct N53 : DblOps<N53> { static double R(double v) { return v; }
	             static sF32 St(double v) { return (sF32)v; }
	             static double Pi() { return 3.14159265358979323846; } };
	// PC64+chop (RENDERFPU_PC64_CHOP, the Werkkzeug1 render CW, docs/ACCURACY.md
	// #render-time-chop): the asm keeps 64-bit register values between m32 stores
	// and truncates (fistp, every op). The helpers are the real x87 instructions
	// where V2_XR_EXACT, so the arithmetic is the binary's own.
	struct Xr {
		typedef vm::xr T;
		static T R(T v) { return v; }               // every op already runs at xr width
		static sF32 St(T v) { return (sF32)v; }     // fstp dword: a chop under RZ
		static T D(T v) { return (T)(double)v; }    // fstp qword; fld qword
		static T Pi() { return vm::xrPi(); }
		static T Log2e() { return vm::xrL2e(); }
		static T Cos(T v) { return vm::xrFcos(v); }
		// the 2^x tail (fld1/fprem/f2xm1/faddp/fscale) at 64 bits; db2lin's pow(2,.)
		// @0x100278b (fyl2x with x=2 gives y exactly) and the exp @0x1002766
		static T Pow2(T v) { return vm::xrPow2(v); }
		// exp() @0x1002766 returns a float-rounded r (fstp/fld dword)
		static T Exp(T v) { return (T)(sF32)vm::xrPow2(v); }
		// pow @0x100278b: fyl2x feeding the pow2 tail; base==0 -> 0 (ftst/je)
		static T Pow(T a, T b) { return a==(T)0 ? a : vm::xrPow2(vm::xrFyl2x(b,a)); }
		// aliases Pow on purpose: the fist build never runs under PC64+chop (its
		// pow is the PC24-nearest one), and Werkkzeug1 (ino, muddle) is the fprem pow
		static T PowFist(T a, T b) { return Pow(a,b); }
		// fistp under chop: truncation
		static sInt Ftoi(T v) { return vm::xrFistp(v); }
		static bool RankFar(T d) { sS32 r=vm::xrFistp(d); return (r<0?-r:r)>8; }
	};

	// filter type 1: 2-pole resonator (coefficient set needs the per-instance
	// samplerate constants -- passed in, the original read file-scope `g`).
	// Mirrors the asm @0x4141e9 op for op (see exp2P/cos notes): r=e^(fcm*bw)
	// from t=round(x*log2e); fcos stays unrounded into the fmul by r.
	struct ResDef
	{
		sF32 a,b,c;  // coefficients

		template<class P,class S>
		void set(sF32 f, sF32 bw, sF32 gain, sF32 fcminuspi_sr, sF32 fc2pi_sr)
		{
			typedef typename P::T T;
			T x=P::D(P::R((T)fcminuspi_sr*(T)bw));
			T r=P::Exp(P::R(x*P::Log2e()));
			T rr=P::R(r*r);
			c=P::St(-rr);
			T y=P::R((T)fc2pi_sr*(T)f);
			T bb=P::R(P::Cos(y)*r);
			T b2=bb*(T)2.0;              // fadd st,st: exact in the register
			b=P::St(b2);                 // fst dword [eax+4]
			// candytron @0x41421b: 1 - b2 - (-rr) on the REGISTER values (not the
			// stored floats); 12dolls @0x401a73 re-reads the stored b / c.
			// Identical under PC24 (R == store rounding).
			T t1=P::R((T)1.0-(S::setReg?b2:(T)b));
			T t2=P::R(t1-(S::setReg?-rr:(T)c));
			a=P::St(P::R(t2*(T)gain));
		}
	};

	struct Resonator
	{
		ResDef *def;
		sF32 p1, p2; // delay buffers

		inline void setdef(ResDef &a_def) { def=&a_def; }

		// returns the register value (unrounded under a PC64 policy); p1 is the store
		template<class P> typename P::T tick(sF32 in)
		{
			typedef typename P::T T;
			// asm @0x414231: (c*p2 + b*p1) + a*in
			T x=P::R(P::R(P::R((T)def->c*(T)p2)+P::R((T)def->b*(T)p1))+P::R((T)def->a*(T)in));
			p2=p1;
			p1=P::St(x);
			return x;
		}
	};

	// asm @0x414258: ((b-a)*x)+a, every op rounded
	// flerpR = the value left in st0 on return (the caller keeps using the
	// register: db2lin's fsub 70, the frequency's fmul pitch); flerpP = fstp float
	template<class P> static typename P::T flerpR(sF32 a,sF32 b,sF32 x)
	{ typedef typename P::T T; return P::R(P::R(P::R((T)b-(T)a)*(T)x)+(T)a); }
	template<class P> static sF32 flerpP(sF32 a,sF32 b,sF32 x)
	{ return P::St(flerpR<P>(a,b,x)); }
	static const sF32 f4=3200;
	static const sF32 f5=4000;
	static const sF32 f6=6000;
	static const sF32 bn=100;
	static const sF32 b4=200;
	static const sF32 b5=500;
	static const sF32 b6=800;

	struct syVRonan
	{
		ResDef rdef[7]; // nas,f1,f2,f3,f4,f5,f6;
		sF32 a_voicing;
		sF32 a_aspiration;
		sF32 a_frication;
		sF32 a_bypass;
	};

	// the arithmetic of the render-time code (tick, CC4 reset's "off" frames, CC5
	// pitch, process; CC4/CC5 arrive via ProcessMIDI, whose CW equals render's,
	// ino: both 0x0f3f): the policy it runs under (set per instance by
	// ronanCBSetRenderMode). A mode with its own policy (+ shape) is one more value here and one more case in
	// syWRonan::withRender.
	//   RONAN_RENDER_N24  PC24 nearest (every era but werkkzeug1)
	//   RONAN_RENDER_XR   PC64 + chop (eras::werkkzeug1): the Xr policy, ShXr shape
	enum RonanRender { RONAN_RENDER_N24 = 0, RONAN_RENDER_XR = 1 };

	struct syWRonan : syVRonan
	{
		syVRonan newframe;

		Resonator res[7];  // 0:nas, 1..6: 1..6

		sF32 lastin2;

		// settings
		const char *texts[64];
		sF32  pitch;
		sInt  framerate;

		// noise
		sU32 nseed;
		sF32 nout;

		// phonem seq
		sInt framecount;  // frame rate divider
		sInt spos;        // pos within syl definition (0..3)
		sInt scounter;    // syl duration divider
		sInt cursyl;      // current syl
		sInt durfactor;   // duration modifier
		sF32 invdur;      // 1.0 / current duration
		const char *baseptr; // pointer to start of text
		const char *ptr;  // pointer to text
		sInt curp1, curp2;  // current/last phonemes

		// sync
		sInt wait4on;
		sInt wait4off;

		// post EQ
		sF32 hpb1, hpb2;
		Resonator peq1;

		// per-instance samplerate block (the original file-scope `g`)
		sU32 samplerate;
		sF32 fcminuspi_sr;
		sF32 fc2pi_sr;

		// per-instance post-EQ coefficient set (the original static d_peq1)
		ResDef d_peq1;

		// the demo host's x87 mode for the init-time code (HostFpu)
		sInt hostfpu;
		sInt started; // set at the first tick/ctl: init-time state is then frozen
		sInt shape;   // RonanShape: the Ronan BUILD's code shape (Era::ronanShape)
		sInt lightreset; // CC4 text-select does the light reset (!DELTA_RONAN_MEMSET_RESET)
		sInt fistpow;    // the phoneme-transition pow is the fist build's (DELTA_RONAN_POW_FIST new)
		sInt rendermode; // RonanRender: the arithmetic of the render-time code

		template<class P> void setSR(sInt sr)
		{
			samplerate=(sU32)sr;
			// asm @0x4144c4: fpatan -> pi; fmul 4; fadd st,st; fdivp sr; fst
			// float; fmul -0.5 -- every op under the host CW
			double two_pi=P::R(P::R(P::Pi())*2.0);
			double q=P::R(two_pi/(double)sr);
			fc2pi_sr=P::St(q);                       // fst dword [0x6a9f08]
			fcminuspi_sr=P::St(P::R(q*-0.5));        // fmul on the REGISTER, not the stored float
		}
		template<class P,class S> void framesOff()
		{
			SetFrameS<P,S>(phonemes[18],phonemes[18],0,*this); // off
			SetFrameS<P,S>(phonemes[18],phonemes[18],0,newframe); // off
		}
		// (re)run the init-time arithmetic under the host's CW, in the binary's
		// order: SetSR, the "off" frames reset() leaves, d_peq1. The off frames
		// are built by the init reset() while the pitch global is still 0 (it is
		// set to 1 only afterwards @0x414564), so they are rebuilt with pitch=0;
		// once Ronan is live (started) they are NOT touched: only the constants.
		template<class P,class S> void initP()
		{
			setSR<P>((sInt)samplerate);
			if (!started)
			{
				sF32 sv=pitch; pitch=0;
				framesOff<P,S>();
				pitch=sv;
			}
			d_peq1.template set<P,S>(12000,4000,2.0f,fcminuspi_sr,fc2pi_sr);
		}
		// Rounding from the host CW (init only); shape from the build, orthogonal.
		// HOSTFPU_PC53_CHOP (fr014/flybye) is NOT modelled for Ronan: no corpus
		// demo runs Ronan's init under PC53 chop, so it (like DEFAULT and
		// PC24_NEAREST, which ARE exact) takes the N24 path -- an approximation
		// for CHOP only.
		template<class S> void initHostS()
		{
			if (hostfpu==HOSTFPU_PC24_DOWN) initP<D24,S>();
			else if (hostfpu==HOSTFPU_PC53_NEAREST) initP<N53,S>();
			else initP<N24,S>();
		}
		void initHost()
		{
			if (shape==RONAN_SHAPE_12DOLLS) initHostS<ShSto>(); else initHostS<ShReg>();
		}

		// asm @0x41426b: 2^(((lerp)-70)*(float)(1/6)) -- a multiply by the
		// float constant 0x3e2aaaab, not a divide by 6
		template<class P,class S> sF32 db2lin(sF32 db1, sF32 db2, sF32 x)
		{
			typedef typename P::T T;
			T e=P::R(P::R(flerpR<P>(db1,db2,x)-(T)70.0)*(T)S::Inv6());
			return P::St(P::Pow2(P::D(e)));
		}

		// P = the CW the caller runs under (N24 at render time, the host CW at init)
		template<class P,class S>
		void SetFrameS(const Phoneme &p1s, const Phoneme &p2s, const sF32 x, syVRonan &dest)
		{
			// (the original keeps p1/p2 + the pointer tables static; locals here --
			// same values, per-instance/thread safe)
			Phoneme p1,p2;

			const sF32 * const p1f[]={&p1.fnf,&p1.f1f,&p1.f2f,&p1.f3f,&f4    ,&f5     ,&f6};
			const sF32 * const p1b[]={&bn    ,&p1.f1b,&p1.f2b,&p1.f3b,&b4    ,&b5     ,&b6};
			const sF32 * const p1a[]={&p1.a_n,&p1.a_1,&p1.a_2,&p1.a_3,&p1.a_4,&p1.a_56,&p1.a_56};

			const sF32 * const p2f[]={&p2.fnf,&p2.f1f,&p2.f2f,&p2.f3f,&f4    ,&f5     ,&f6};
			const sF32 * const p2b[]={&bn    ,&p2.f1b,&p2.f2b,&p2.f3b,&b4    ,&b5     ,&b6};
			const sF32 * const p2a[]={&p2.a_n,&p2.a_1,&p2.a_2,&p2.a_3,&p2.a_4,&p2.a_56,&p2.a_56};

			p1=p1s;
			p2=p2s;

			for (sInt i=0; i<7; i++)
				dest.rdef[i].template set<P,S>(P::St(P::R((S::lerpReg?flerpR<P>(*p1f[i],*p2f[i],x):(typename P::T)flerpP<P>(*p1f[i],*p2f[i],x))*(typename P::T)pitch)),
				                 flerpP<P>(*p1b[i],*p2b[i],x),
				                 db2lin<P,S>(*p1a[i],*p2a[i],x),fcminuspi_sr,fc2pi_sr);

			dest.a_voicing=db2lin<P,S>(p1.a_voicing,p2.a_voicing,x);
			dest.a_aspiration=db2lin<P,S>(p1.a_aspiration,p2.a_aspiration,x);
			dest.a_frication=db2lin<P,S>(p1.a_frication,p2.a_frication,x);
			dest.a_bypass=db2lin<P,S>(p1.a_bypass,p2.a_bypass,x);
		}

		#define NOISEGAIN 0.25f
		// returns the register value (nout is the store)
		template<class P> typename P::T noise()
		{
			typedef typename P::T T;
			union { sU32 i; sF32 f; } val;

			// random...
			nseed=(nseed*196314165)+907633515;

			// convert to float between 2.0 and 4.0
			val.i=(nseed>>9)|0x40000000;

			// slight low pass filter...
			T n=P::R(P::R((T)val.f-(T)3.0f)+P::R((T)0.75f*(T)nout));
			nout=P::St(n);
			return P::R(n*(T)NOISEGAIN);
		}

		// one phoneme-sequencer frame (the render-time tick): P the arithmetic of
		// the render mode, S the build's code shape
		template<class P,class S> void tickFrame()
		{
			if (wait4off || wait4on) return;

			if (!ptr) return;

			if (framecount<=0)
			{
				framecount=framerate;
				// let current phoneme expire
				if (scounter<=0)
				{
					// set to next phoneme
					spos++;
					if (spos >=4 || syls[cursyl].ptab[spos]==-1)
					{
						// go to next syllable

						if ((ptr==0) || (ptr[0]==0)) // empty text: silence!
						{
							durfactor=1;
							framecount=1;
							cursyl=NSYLS-1;
							spos=0;
							ptr=baseptr;
						}
						else if (*ptr=='!') // wait for noteon
						{
							framecount=0;
							scounter=0;
							wait4on=1;
							ptr++;
							return;
						}
						else if (*ptr=='_') // noteoff
						{
							framecount=0;
							scounter=0;
							wait4off=1;
							ptr++;
							return;
						}

						if (*ptr && *ptr!='!' && *ptr!='_')
						{
							durfactor=0;
							while (*ptr>='0' && *ptr<='9') durfactor=10*durfactor+(*ptr++ - '0');
							if (!durfactor) durfactor=1;

							sInt fs,len=1,len2;
							for (fs=0; fs<(sInt)NSYLS-1; fs++)
							{
								const syldef &s=syls[fs];
								if ((len2=mystrnicmp1(s.syl,ptr)))
								{
									len=len2;
									break;
								}
							}
							cursyl=fs;
							spos=0;
							ptr+=len;
						}
					}

					curp1=curp2;
					curp2=syls[cursyl].ptab[spos];
					scounter=P::Ftoi(P::R((typename P::T)phonemes[curp2].duration*(typename P::T)durfactor));
					if (!scounter) scounter=1;
					invdur=1.0f/((sF32)scounter*framerate);
				}
				scounter--;
			}

			framecount--;
			typedef typename P::T T;
			const Phoneme &p1=phonemes[curp1];
			const Phoneme &p2=phonemes[curp2];
			T x0=P::R(P::R((T)(scounter*framerate+framecount))*(T)invdur);
			T y=P::R((T)p1.rank/(T)p2.rank);
			sF32 x=P::St(pow<P>(P::D(x0),P::D(y)));
			SetFrameS<P,S>(p2,P::RankFar(P::R((T)p2.rank-(T)p1.rank))?p2:p1,x,newframe);
		}

		// the phoneme-transition / CC5 pow of the build, under policy P
		template<class P> typename P::T pow(typename P::T a, typename P::T b) const
		{
			return fistpow ? P::PowFist(a,b) : P::Pow(a,b);
		}

		// THE render-time dispatch point: calls f(P(),S()) with the policy and
		// shape of the render mode and build. A new x87 mode (RonanRender) adds
		// one case here.
		template<class F> void withRender(F f)
		{
			if (rendermode==RONAN_RENDER_XR) f(Xr(),ShXr());
			else if (shape==RONAN_SHAPE_12DOLLS) f(N24(),ShSto());
			else f(N24(),ShReg());
		}

		// the render-time "off" frames (the memset CC4 reset) at the current pitch
		void framesOffRender()
		{
			withRender([this](auto p, auto s){ framesOff<decltype(p),decltype(s)>(); });
		}

		void tick()
		{
			withRender([this](auto p, auto s){ tickFrame<decltype(p),decltype(s)>(); });
		}

		// CC5: pitch = 2^((val-64)/128), the same pow as the phoneme transition
		// (applied mediocrity call @0x418675)
		void setPitchCtl(sU32 val)
		{
			withRender([this,val](auto p, auto){
				typedef decltype(p) P; typedef typename P::T T;
				pitch=P::St(pow<P>((T)2.0f,(T)((val-64.0f)/128.0f)));
			});
		}

		// the vocal tract over len samples (mono in buf[2*i], written to both
		// channels): P the arithmetic of the render mode. Values the asm keeps in
		// x87 registers are T; every m32 store is P::St.
		template<class P> void processP(sF32 *buf, sU32 len)
		{
			typedef typename P::T T;
			syVRonan deltaframe; // per-call scratch (the original keeps it static)

			// prepare interpolation
			{
				sF32 *src1=(sF32*)this;
				sF32 *src2=(sF32*)&newframe;
				sF32 *dest=(sF32*)&deltaframe;
				T mul=P::R((T)1.0f/(T)len);
				for (sU32 i=0; i<(sizeof(syVRonan)/sizeof(sF32)); i++)
					dest[i]=P::St(P::R(P::R((T)src2[i]-(T)src1[i])*mul));
			}

			for (sU32 i=0; i<len; i++)
			{
				// interpolate all values
				{
					sF32 *src=(sF32*)&deltaframe;
					sF32 *dest=(sF32*)this;
					for (sU32 j=0; j<(sizeof(syVRonan)/sizeof(sF32)); j++)
						dest[j]=P::St(P::R((T)dest[j]+(T)src[j]));
				}

				sF32 in=buf[2*i];

				// add aspiration noise
				T nz=P::R(noise<P>()*(T)a_aspiration);
				in=P::St(P::R(P::R((T)in*(T)a_voicing)+nz));

				// process complete input signal with f1/nasal filters
				sF32 o0=P::St(res[0].template tick<P>(in));
				sF32 out=P::St(P::R(res[1].template tick<P>(in)+(T)o0));

				// differentiate input signal, add frication noise
				sF32 lin=in;
				T nz2=P::R(noise<P>()*(T)a_frication);
				in=P::St(P::R(P::R(nz2+(T)in)-(T)lastin2));
				lastin2=lin;

				// process diff/fric input signal with f2..f6 and bypass (phase inverted)
				for (sInt r=2; r<7; r++)
					out=P::St(P::R(res[r].template tick<P>(in)-(T)out));

				T o1=P::R(P::R(P::R((T)in*(T)a_bypass)-(T)out)-(T)hpb1);

				// high pass filter
				hpb1=P::St(P::R(P::R((T)0.012f*o1)+(T)hpb1));
				T o2=P::R(o1-(T)hpb2);
				sF32 o2f=P::St(o2);
				hpb2=P::St(P::R(P::R((T)0.012f*o2)+(T)hpb2));

				// EQ
				buf[2*i]=buf[2*i+1]=P::St(P::R(peq1.template tick<P>(o2f)-(T)o2f));
			}
		}

		void process(sF32 *buf, sU32 len)
		{
			withRender([&](auto p, auto){ processP<decltype(p)>(buf,len); });
		}

		// full=true: the init reset and the memset builds' CC4 text-select (see
		// DELTA_RONAN_MEMSET_RESET). full=false: the public V2 1.5 light reset.
		void reset(bool full)
		{
			if (!full)
			{
				// Light reset (applied mediocrity @0x418229): the res[] defs are
				// never zeroed, so only the "off" frames are rebuilt (at the
				// CURRENT pitch) and curp/spos set. wait4on/wait4off, framecount,
				// scounter, cursyl, durfactor, invdur and the filter state are
				// left as they are: a wait4on set by a leading "!" before the CC4
				// survives it, so the first note-on only clears that stale flag.
				framesOffRender();
				curp1=curp2=18;
				spos=4;
				return;
			}

			// The memset reset (candytron/kkrieger/12dolls/ino/werkkzeug3/VSTi 1.0:
			// candytron `rep stosd` 0x5b dwords @0x1445d) zeroes ALL sequencer
			// + DSP state (wait4on/wait4off, framecount/scounter/spos, the filter
			// delay lines, baseptr/ptr, ...). A CC4
			// text-select calls reset() mid-song and must clear wait4on, else the
			// phoneme sequencer stays stalled and the speech lags by a syllable.
			// In the original, texts/pitch/framerate/the samplerate block/d_peq1
			// are file-scope, so its memset leaves them intact. Here they live
			// inside syWRonan (per-instance), so they are saved and restored
			// around the memset to reproduce that.
			const char *sv_texts[64];
			for (sInt i=0; i<64; i++) sv_texts[i]=texts[i];
			sF32 sv_pitch=pitch; sInt sv_framerate=framerate;
			sU32 sv_sr=samplerate; sF32 sv_fcm=fcminuspi_sr, sv_fc2=fc2pi_sr;
			ResDef sv_peq=d_peq1; sInt sv_hf=hostfpu, sv_st=started, sv_sh=shape, sv_lr=lightreset, sv_fp=fistpow, sv_rm=rendermode;

			memset((void*)this, 0, sizeof(*this));

			for (sInt i=0; i<64; i++) texts[i]=sv_texts[i];
			pitch=sv_pitch; framerate=sv_framerate;
			samplerate=sv_sr; fcminuspi_sr=sv_fcm; fc2pi_sr=sv_fc2; d_peq1=sv_peq; hostfpu=sv_hf; started=sv_st; shape=sv_sh; lightreset=sv_lr; fistpow=sv_fp; rendermode=sv_rm;

			for (sInt i=0; i<7; i++) res[i].setdef(rdef[i]);
			peq1.setdef(d_peq1);
			// a CC4 text-select resets under the render policy with the current pitch; the init
			// reset's frames are rebuilt by initHost() (host CW, pitch 0)
			framesOffRender();
			curp1=curp2=18;
			spos=4;
		}
	};

} // namespace Ronan

using namespace Ronan;

extern "C" void __stdcall ronanCBSetSR(syWRonan *wsptr,sInt sr)
{
	wsptr->setSR<N24>(sr);
}

// the Ronan build's code shape (RonanShape, Era::ronanShape); re-runs the init
// arithmetic like ronanCBSetHostFpu. Same call-order contract.
extern "C" void __stdcall ronanCBSetShape(syWRonan *wsptr,sInt shape)
{
	wsptr->shape=shape;
	wsptr->initHost();
}

// the arithmetic of the render-time code (tick, CC4 reset's "off" frames, CC5
// pitch, process; ProcessMIDI and render share the CW): nonzero = PC64+chop (Xr policy, eras::werkkzeug1 at xr64() time), 0 = PC24 nearest.
// Pure per-instance flag; the init-time code is unaffected.
extern "C" void __stdcall ronanCBSetRenderMode(syWRonan *wsptr,sInt xr)
{
	wsptr->rendermode=xr?RONAN_RENDER_XR:RONAN_RENDER_N24;
}

// CC4 text-select reset flavor: nonzero = the light reset (DELTA_RONAN_MEMSET_RESET
// new), 0 = the memset reset. Pure flag; the init reset is always the full one.
extern "C" void __stdcall ronanCBSetLightReset(syWRonan *wsptr,sInt light)
{
	wsptr->lightreset=light;
}

// phoneme-transition pow flavor: nonzero = the fist build (DELTA_RONAN_POW_FIST
// new), 0 = the fprem build. Pure flag; only the N24 render policy has a fist pow.
extern "C" void __stdcall ronanCBSetFistPow(syWRonan *wsptr,sInt fist)
{
	wsptr->fistpow=fist;
}

// the demo host's x87 mode (HostFpu) for the init-time arithmetic; re-runs it.
// Call after synthInit, before anything renders (mirrors synthSetHostFpu).
extern "C" void __stdcall ronanCBSetHostFpu(syWRonan *wsptr,sInt mode)
{
	wsptr->hostfpu=mode;
	wsptr->initHost();
}

extern "C" void __stdcall ronanCBInit(syWRonan *wsptr)
{
	// convert phoneme table to a usable format (constant result; see above)
	const sS8 *ptr=(const sS8*)rawphonemes;
	sS32 val=0;
	for (sInt f=0; f<(PTABSIZE/NPHONEMES); f++)
	{
		sF32 *dest=((sF32*)phonemes)+f;
		for (sInt p=0; p<NPHONEMES; p++)
		{
			*dest=multipliers[f]*(sF32)(val+=*ptr++);
			dest+=PTABSIZE/NPHONEMES;
		}
	}

	// NOTE re-init: in the binary pitch is a global OUTSIDE the workspace, so a
	// second init would see the stale pitch (1.0) when it builds the off frames;
	// the port always builds them with pitch 0 (first-init behaviour).
	wsptr->started=0;
	wsptr->reset(true); // init always zeroes the state first

	wsptr->framerate=3;
	wsptr->pitch=1.0f;

	if (!wsptr->texts[0])
		wsptr->baseptr=wsptr->ptr=nix;
	else
		wsptr->baseptr=wsptr->ptr=wsptr->texts[0];

	wsptr->lastin2=0;

	wsptr->initHost(); // setSR + off frames (pitch 0) + d_peq1 under the host CW
}

extern "C" void __stdcall ronanCBTick(syWRonan *wsptr)
{
	wsptr->started=1;
	wsptr->tick();
}

extern "C" void __stdcall ronanCBNoteOn(syWRonan *wsptr)
{
	wsptr->wait4on=0;
}

extern "C" void __stdcall ronanCBNoteOff(syWRonan *wsptr)
{
	wsptr->wait4off=0;
}

extern "C" void __stdcall ronanCBSetCtl(syWRonan *wsptr,sU32 ctl, sU32 val)
{
	wsptr->started=1;
	// controller 4, 0-63			: set text #
	// controller 4, 64-127		: set frame rate
	// controller 5					: set pitch
	switch (ctl)
	{
	case 4:
		if (val<63)
		{
			wsptr->reset(!wsptr->lightreset);

			if (wsptr->texts[val])
				wsptr->ptr=wsptr->baseptr=wsptr->texts[val];
			else
				wsptr->ptr=wsptr->baseptr=nix;
		}
		else
			wsptr->framerate=val-63;
		break;
	case 5:
		wsptr->setPitchCtl(val);
		break;

	}
}

extern "C" void __stdcall ronanCBProcess(syWRonan *wsptr,sF32 *buf, sU32 len)
{
	wsptr->process(buf,len);
}

// the engine's speech blob is 64KB ("that should be enough" --synth.asm);
// the real state must fit it
static_assert(sizeof(syWRonan) <= 64*1024, "syWRonan exceeds the engine blob");

extern "C" void* __stdcall synthGetSpeechMem(void *a_pthis);

extern "C" void __stdcall synthSetLyrics(void *a_pthis,const char **a_ptr)
{
	syWRonan *wsptr=(syWRonan*)synthGetSpeechMem(a_pthis);
	for (sInt i=0; i<64; i++) wsptr->texts[i]=a_ptr[i];
	wsptr->baseptr=wsptr->ptr=wsptr->texts[0];
}

#endif // V2_RONAN
