/* Freestanding 32-bit stubs so the ORIGINAL x86 MVX objects can run on Linux for reference output */
typedef unsigned int u32;

static void dbg_hex(unsigned v){ char b[11]="0x00000000\n"; for(int i=0;i<8;i++){ int nib=(v>>(28-4*i))&15; b[2+i]=nib<10?'0'+nib:'a'+nib-10; } long r; __asm__ volatile("int $0x80":"=a"(r):"0"(4),"b"(2),"c"(b),"d"(11):"memory"); }
static unsigned char *arena;
static u32 arena_pos;
static void *bump(u32 n){
  if(!arena){ long r; u32 a[6]={0,256u<<20,3,0x22,(u32)-1,0};
    __asm__ volatile("int $0x80":"=a"(r):"0"(192),"b"(0),"c"(a[1]),"d"(3),"S"(0x22),"D"(-1)); /* mmap2(0,256MB,RW,PRIVATE|ANON,-1,0) ebp=0 */
    arena=(unsigned char*)r; } void*p=&arena[arena_pos]; arena_pos=(arena_pos+n+15u)&~15u; return p; }
void *op_new(u32 n);      void *op_new(u32 n){ return bump(n); }
void *op_newa(u32 n);    void *op_newa(u32 n){ return bump(n); }
void op_del(void*p,u32 n);  void op_del(void*p,u32 n){(void)p;(void)n;}
void op_dela(void*p);    void op_dela(void*p){(void)p;}

void *my_memset(void*d,int c,u32 n); 
void *my_memset(void*d,int c,u32 n){ __asm__ volatile("rep stosb":"+D"(d),"+c"(n):"a"(c):"memory"); return d-0; }
void *my_memcpy(void*d,const void*s,u32 n); 
void *my_memcpy(void*d,const void*s,u32 n){ void*r=d; __asm__ volatile("rep movsb":"+D"(d),"+S"(s),"+c"(n)::"memory"); return r; }

double my_floor(double x); 
double my_floor(double x){
  unsigned short cw,cw2; double r;
  __asm__ volatile("fnstcw %0":"=m"(cw)); cw2=(cw&~0x0c00)|0x0400; __asm__ volatile("fldcw %0"::"m"(cw2));
  __asm__ volatile("frndint":"=t"(r):"0"(x)); __asm__ volatile("fldcw %0"::"m"(cw)); return r; }

double c_sin(double x){ double r; __asm__("fsin":"=t"(r):"0"(x)); return r; }
double c_cos(double x){ double r; __asm__("fcos":"=t"(r):"0"(x)); return r; }
double c_atan(double x){ double r; __asm__("fld1\n\tfpatan":"=t"(r):"0"(x):"st(1)"); return r; }
double c_sqrt(double x){ double r; __asm__("sqrtsd %1,%0":"=x"(r):"x"(x)); return r; }
double c_pow(double x,double y){
  double t,n,f;
  if (y==0.0) return 1.0;
  if (x==0.0) return y>0?0.0:1e308*10;
  int neg=0;
  if (x<0.0){ double yi=my_floor(y); if (yi!=y) return 0.0/0.0*0; /* nan-ish */ neg = (((long long)y)&1); x=-x; }
  __asm__("fyl2x":"=t"(t):"0"(x),"u"(y):"st(1)");
  __asm__("frndint":"=t"(n):"0"(t));
  f=t-n;
  __asm__("f2xm1":"=t"(f):"0"(f));
  f+=1.0;
  __asm__("fscale\n\tfstp %%st(1)":"=t"(f):"0"(f),"u"(n):"st(1)");
  return neg?-f:f;
}
double c_fmod(double x,double y){ double r; __asm__("1: fprem\n\tfnstsw %%ax\n\ttest $0x400,%%ax\n\tjnz 1b\n\tfstp %%st(1)":"=t"(r):"0"(x),"u"(y):"ax","st(1)"); return r; }
long long c_ftol(double x){ long long r; __asm__("fisttpll %0":"=m"(r):"t"(x):"st"); return r; }

/* ---------------- test doubles for the Windows services used by Sampler / Grain / GrainDLS ---------------- */
#define SC __attribute__((stdcall))
static int sc3(int n,int a,int b,int c){ int r; __asm__ volatile("int $0x80":"=a"(r):"0"(n),"b"(a),"c"(b),"d"(c):"memory"); return r; }
/* "ACM": the stored 'compressed' bytes are already PCM, so conversion is a copy */
unsigned SC fake_acmDriverEnum(void*cb,unsigned a,unsigned b){ return 0; }
unsigned SC fake_acmDriverOpen(unsigned*ph,void*id,unsigned f){ *ph=1; return 0; }
unsigned SC fake_acmDriverClose(unsigned h,unsigned f){ return 0; }
unsigned SC fake_acmMetrics(void*h,unsigned m,unsigned*out){ *out=0x30; return 0; }
unsigned SC fake_acmFormatEnumA(unsigned h,void*d,void*cb,unsigned a,unsigned b){ return 0; }
unsigned SC fake_acmStreamOpen(unsigned*phs,unsigned had,void*src,void*dst,void*flt,unsigned cb,unsigned inst,unsigned fl){ *phs=1; return 0; }
unsigned SC fake_acmStreamPrepareHeader(unsigned hs,unsigned*h,unsigned f){ return 0; }
unsigned SC fake_acmStreamClose(unsigned hs,unsigned f){ return 0; }
unsigned SC fake_acmStreamConvert(unsigned hs,unsigned*h,unsigned f){
  unsigned char*src=(unsigned char*)h[3]; unsigned sl=h[4]; unsigned char*dst=(unsigned char*)h[7]; unsigned dl=h[8];
  unsigned n=sl<dl?sl:dl; for(unsigned i=0;i<n;i++) dst[i]=src[i]; h[5]=n; h[9]=n; return 0; }
/* file API on raw Linux syscalls; "system directory" is /tmp (files are named like /tmp\drivers\gm.dls) */
unsigned SC win_GetSystemDirectoryA(char*b,unsigned sz){ const char*d="/tmp/mvxsys"; unsigned n=0; while(d[n]){ b[n]=d[n]; n++; } b[n]=0; return n; }
int SC win_CreateFileA(const char*p,unsigned acc,unsigned sh,void*sa,unsigned disp,unsigned fl,int tmpl){ int fd=sc3(5,(int)p,0,0); return fd<0?-1:fd; }
int SC win_SetFilePointer(int h,long pos,long*hi,unsigned m){ return sc3(19,h,pos,0); }
int SC win_ReadFile(int h,void*buf,unsigned n,unsigned*got,void*ov){ int r=sc3(3,h,(int)buf,n); if(got) *got=r<0?0:r; return r==(int)n; }
int SC win_CloseHandle(int h){ return sc3(6,h,0,0)==0; }
