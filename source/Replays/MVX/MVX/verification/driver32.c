/* 32-bit reference driver: runs the ORIGINAL objects. Mirrors mvxSystem_Thread's tick/render logic. */
typedef unsigned int u32; typedef unsigned char u8;
#define FC __attribute__((fastcall))
#define TC __attribute__((thiscall))
extern int FC drv_LoadMusic(char*,int);   extern void FC drv_MixerInit(void);
extern void FC drv_Render(float*,int);    extern void FC drv_Clip(float*,short*,int);
extern int *drv_ClipStart,*drv_ClipEnd; extern int drv_NumMachines; extern void **drv_Machines;
extern u8 *drv_MasterSeq,*drv_TPBSeq,*drv_BPMSeq;
extern int drv_NumMasterTicks,drv_MasterTick,drv_BPM,drv_TPB,drv_SamplesPerTick; extern u8 drv_MasterVolume;

static long sys3(long n,long a,long b,long c){ long r; __asm__ volatile("int $0x80":"=a"(r):"0"(n),"b"(a),"c"(b),"d"(c):"memory"); return r; }
static void wr(const void*p,u32 n){ const char*q=p; while(n){ long w=sys3(4,1,(long)q,n); if(w<=0) break; q+=w; n-=w; } }
static void mark(const char*m){ int n=0; while(m[n]) n++; sys3(4,2,(long)m,n); }
static unsigned char songbuf[8*1024*1024];
static float outbuf[1<<14]; static short shorts[1<<14];
static void hex(u32 v){ char b[11]="0x00000000\n"; for(int i=0;i<8;i++){ int nib=(v>>(28-4*i))&15; b[2+i]=nib<10?'0'+nib:'a'+nib-10; } sys3(4,2,(long)b,11); }
static void segv(int sig,void*si,void*uc){ (void)sig; mark("SEGV regs\n"); for(int i=0;i<24;i++) hex(*(u32*)((char*)uc+20+4*i)); { u32*sp=*(u32**)((char*)uc+20+4*7); mark("STACK\n"); for(int i=0;i<200;i++){ u32 w=sp[i]; if(w>=0x08048000u&&w<0x08060000u) hex(w);} } { unsigned char*p=*(unsigned char**)((char*)uc+20+4*14); mark("BYTES\n"); for(int i=-8;i<8;i++) hex(p[i]); } mark("addr:"); hex(*(u32*)((char*)si+12)); sys3(1,139,0,0); }
struct ksa{ void*h; u32 flags; void*restorer; u32 mask[2]; };
struct udesc{ u32 entry,base,limit,flags; };
static unsigned char fake_tib[256] __attribute__((aligned(16)));
static void setup_fs(void){
  static struct udesc d; d.entry=0xffffffffu; d.base=(u32)fake_tib; d.limit=0xfff; d.flags=1|(1u<<6); /* seg_32bit, useable */
  long r=sys3(243,(long)&d,0,0); if(r!=0) { mark("set_thread_area failed\n"); }
  unsigned sel=(d.entry<<3)|3; __asm__ volatile("movw %0,%%fs"::"r"((unsigned short)sel));
}
void _start(void){
  { static struct ksa a; a.h=(void*)segv; a.flags=4; sys3(174,11,(long)&a,0); __asm__ volatile("int $0x80"::"a"(174),"b"(11),"c"(&a),"d"(0),"S"(8)); }
  setup_fs();
  u32 hdr[2]; u32 got=0; char*h=(char*)hdr;
  while(got<8){ long r=sys3(3,0,(long)h+got,8-got); if(r<=0) break; got+=r; }
  u32 nticks_raw=hdr[0],size=hdr[1]; u32 nticks=nticks_raw; got=0;
  while(got<size){ long r=sys3(3,0,(long)songbuf+got,size-got); if(r<=0) break; got+=r; }
  mark("read ok\n"); drv_LoadMusic((char*)songbuf,size); mark("loaded\n"); drv_MixerInit(); mark("mixer init\n");
  if(nticks==0xdeadbeef){ for(int i=0;i<drv_NumMachines;i++){ hex(drv_ClipStart[i]); hex(drv_ClipEnd[i]); } sys3(1,0,0,0); }
  int nextTick=0; u32 lcg=12345; u32 ticks=0;
  u32 modeclip=nticks_raw&0x80000000u; nticks&=0x7fffffffu;
  while(ticks<nticks){
    lcg=lcg*1103515245u+12345u; int chunk=1+((lcg>>8)%1500); if(chunk>nextTick) chunk=nextTick;
    if(chunk>0){ drv_Render(outbuf,chunk); if(modeclip) { drv_Clip(outbuf,shorts,chunk*2); wr(shorts,chunk*2*2); } else wr(outbuf,chunk*2*4); nextTick-=chunk; }
    if(nextTick==0){
      for(int i=1;i<drv_NumMachines;i++){ void**vt=*(void***)drv_Machines[i]; ((void (TC*)(void*))vt[0])(drv_Machines[i]); }
      if(drv_MasterTick<drv_NumMasterTicks){
        if(drv_MasterSeq[drv_MasterTick]!=0xff) drv_MasterVolume=drv_MasterSeq[drv_MasterTick];
        if(drv_TPBSeq[drv_MasterTick]!=0xff) drv_TPB=drv_TPBSeq[drv_MasterTick];
        if(drv_BPMSeq[drv_MasterTick]!=0xff) drv_BPM=drv_BPMSeq[drv_MasterTick];
        drv_SamplesPerTick=0x285ff0/(drv_BPM*drv_TPB);
      }
      drv_MasterTick++; nextTick=drv_SamplesPerTick; ticks++;
    }
  }
  sys3(1,0,0,0);
}
