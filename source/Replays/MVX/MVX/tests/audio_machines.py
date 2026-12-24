"""Sampler / Grain / GrainDLS vs the ORIGINAL x86 code. Both sides use a byte-copy stand-in for ACM and the same fake gm.dls."""
import sys,os,struct,math,random,subprocess,numpy as np
HERE=os.path.dirname(os.path.abspath(__file__)); sys.path.insert(0,HERE)
import gensong as G
REF=os.environ.get('MVX_REF',os.path.join(HERE,'..','verification','ref32')); NEW=os.environ.get('MVX_NEW',os.path.join(HERE,'..','build','mvx_test64_fake'))
os.makedirs('/tmp/mvxsys',exist_ok=True)
def pcm(n,seed=1,f=0.013):
    r=random.Random(seed); return b''.join(struct.pack('<h',int(12000*math.sin(i*f*6.283)+r.randint(-3000,3000))) for i in range(n))
FMT=lambda rate=44100: struct.pack('<HHIIHHHH',0x31,1,rate,rate//2,65,0,2,320)      # 20-byte GSM610WAVEFORMAT
def sampler_prefix(samples):          # samples: list of (slot,rate,pcmbytes)
    b=bytes([len(samples)])
    for slot,rate,data in samples:
        b+=bytes([slot])+struct.pack('<II',len(data),len(data)//2)+FMT(rate)+data
    return b
def grain_prefix(n,loop,compressed,rate=44100):
    data=pcm(n,3)
    h=bytearray(FMT(rate)); h+=bytes([loop,1 if compressed else 0])
    if not compressed: return bytes(h)+struct.pack('<I',n)+data
    return bytes(h)+struct.pack('<I',len(data))+struct.pack('<I',n)+data
def dls_file(offset,n):
    data=pcm(n,5,0.02)
    open('/tmp/mvxsys\\drivers\\gm.dls','wb').write(bytes(offset)+struct.pack('<I',len(data))+data)
def run(exe,blob):
    env=dict(os.environ,MVX_SYSTEM_DIR='/tmp/mvxsys')
    p=subprocess.run([exe],input=blob,capture_output=True,env=env); return p.returncode,np.frombuffer(p.stdout,'<f4')
def cmp(name,songb,nt):
    blob=G.pack(songb,nt); r1,a=run(REF,blob); r2,b=run(NEW,blob)
    if r1 or r2 or a.size!=b.size: print(f'{name:36s} FAIL rc {r1}/{r2} size {a.size}/{b.size}'); return False
    same=(np.isnan(a)==np.isnan(b)).all() and (a.view(np.uint32)==b.view(np.uint32)).all()
    d=np.abs(a[~np.isnan(a)]-b[~np.isnan(b)]); pk=float(np.nanmax(np.abs(a))) if a.size else 0
    print(f'{name:36s} {"EXACT" if same else "DIFF "} peak {pk:.3g}  max|diff| {d.max() if d.size else 0:.2g}  ({a.size} floats)'); return same
nv=lambda rng,i: 0 if rng.random()<0.55 else (0xff if rng.random()<0.08 else (rng.randint(2,5)<<4)|rng.randint(1,12))
def sampler_spec(tr,nsamp):
    sp={}
    for t in range(tr):
        sp[5*t]=nv; sp[5*t+1]=G.rrange(0,nsamp-1); sp[5*t+2]=G.rrange(0,255)
        sp[5*t+3]=G.pick(0xff,0,9,0xed); sp[5*t+4]=lambda rng,i: rng.choice([0xff,0,40,128,255,rng.randint(0,255)])
    return sp
def grain_spec(tr):
    sp={0:G.rrange(1,40),1:G.rrange(0,255),2:G.rrange(0,255),3:G.rrange(80,255),4:G.rrange(0,100),5:G.rrange(0,255),
        6:G.rrange(0,120),7:G.rrange(0,120),8:G.rrange(60,255),9:G.rrange(0,120),10:G.rrange(0,120),
        11:G.rrange(0,100),12:G.rrange(0,120),13:G.rrange(60,255),14:G.rrange(0,120),15:G.rrange(0,120)}
    for t in range(tr): sp[16+t]=nv
    return sp
def dls_spec(tr):
    sp={0:G.rrange(1,40),1:G.rrange(0,255),2:G.rrange(0,255),3:G.rrange(80,255),4:G.rrange(0,100),5:G.rrange(0,255),6:G.rrange(0,255),
        7:G.rrange(0,120),8:G.rrange(0,120),9:G.rrange(60,255),10:G.rrange(0,120),11:G.rrange(0,120),
        12:G.rrange(0,100),13:G.rrange(0,120),14:G.rrange(60,255),15:G.rrange(0,120),16:G.rrange(0,120)}
    for t in range(tr): sp[17+t]=nv
    return sp
if __name__=='__main__':
    ok=True; NT=10
    for seed in (1,2,3):
        smp=[(0,44100,pcm(4000,1)),(1,22050,pcm(2500,2,0.03)),(3,44100,pcm(6000,3,0.007))]
        for tr in (1,2):
            s=G.song([('sampler',tr,{'prefix':sampler_prefix(smp),'spec':sampler_spec(tr,2)})],[(1,0,255)],[1,0],NT,seed=seed); ok&=cmp(f'sampler tr{tr} seed{seed}',s,NT)
    for seed in (1,2,3):
        for loop in (0,1,2):
            for comp in (False,True):
                tr=2
                s=G.song([('grain',tr,{'prefix':grain_prefix(3000,loop,comp),'spec':grain_spec(tr)})],[(1,0,255)],[1,0],NT,seed=seed)
                ok&=cmp(f'grain loop{loop} {"cmp" if comp else "raw"} seed{seed}',s,NT)
    dls_file(100,5000)
    for seed in (1,2,3):
        for flags in (0,1,2,4,5,6):
            hdr=bytes([flags,60])+struct.pack('<III',100,1000,4000)
            s=G.song([('graindls',2,{'prefix':hdr,'spec':dls_spec(2)})],[(1,0,255)],[1,0],NT,seed=seed)
            ok&=cmp(f'graindls flags{flags} seed{seed}',s,NT)
    print('\nALL EXACT' if ok else '\nDIFFERENCES FOUND')
