import struct,random,sys
TAB=bytes.fromhex('05000e0302000a01030 00a00 03001101 03000900 05020101 01010300 01010300 05000d01 00050800 1d011001 05001101 08000300'.replace(' ',''))
ID={'master':0,'drum':1,'disto':2,'sweep':3,'filter':4,'delay':5,'comp':6,'sweepb':7,'flange':8,'eq':9,'shaper':0x0f,'reverb':0x10,
    'bandsaw':0x11,'sampler':0x12,'glitch':0x13,'monsta':0x14,'grain':0x15,'freeverb':0x16,'graindls':0x17,'chorus':0x18,'comb':0x19}
HASTRACKS={0x6,0x7,0xf,0x10,0x11,0x12,0x13,0x14,0x15,0x16,0x17,0x18,0x19}
def rowsize(mid,ntr):
    g,t=TAB[2*mid],TAB[2*mid+1]
    return g+t*(ntr if mid in HASTRACKS else 1), g, t
def machine_blob(mid,nticks,ntr,rng,clip=(0,0xffff),maxval=127,noteval=None,fixed=None,spec=None,prefix=b''):
    rs,g,t=rowsize(mid,ntr)
    cols=[]
    for j in range(rs):
        col=[]
        for i in range(nticks):
            if spec and j in spec: v=spec[j](rng,i)
            elif fixed and j in fixed: v=fixed[j]
            elif i>0 and rng.random()<0.45: v=0xff
            else: v=rng.randint(0,maxval)
            col.append(v)
        cols.append(col)
    b=struct.pack('<HHHB',clip[0],clip[1],nticks,ntr)+prefix
    for col in cols: b+=bytes(col)
    return b
def song(machines,conns,order,nticks,bpm=125,tpb=4,seed=1,vol=128,**kw):
    """machines: list of (name,ntracks[,kwargs]) for indices 1..; master is index 0"""
    rng=random.Random(seed)
    n=len(machines)+1
    ids=[0]+[ID[m[0]] for m in machines]
    hdr=b'MVX1'+bytes([bpm,tpb])+struct.pack('<i',nticks)+bytes([n])
    body=bytes(ids)+bytes(order)+bytes([len(conns)])+b''.join(bytes(c) for c in conns)
    # master
    ms=[vol]+[0xff]*(nticks-1); tp=[0xff]*nticks; bp=[0xff]*nticks
    body+=struct.pack('<H',nticks)+bytes(ms)+bytes(tp)+bytes(bp)
    for m in machines:
        name,ntr=m[0],m[1]; opts=m[2] if len(m)>2 else {}
        body+=machine_blob(ID[name],nticks,ntr,rng,**opts)
    return hdr+body
def pack(songb,nticks):
    return struct.pack('<II',nticks,len(songb))+songb
if __name__=='__main__':
    s=song([('bandsaw',2)],[(1,0,255)],[1,0],8,seed=3)
    open('t_bandsaw.bin','wb').write(pack(s,8))

# --- per-machine sane parameter domains -------------------------------------------------------
def note(rng,i,pnone=0.6,poff=0.08):
    r=rng.random()
    if i==0 and r<0.5: return 0x41+rng.randint(0,11)          # start with a note
    if r<pnone: return 0
    if r<pnone+poff: return 0xff
    return (rng.randint(2,5)<<4)|rng.randint(1,12)
def pick(*vals): return lambda rng,i: rng.choice(vals)
def rrange(lo,hi): return lambda rng,i: rng.randint(lo,hi)
def spec_for(name,ntr):
    sp={}
    if name=='sweep': sp={0:pick(0,2,4),1:pick(0,2,3,4),5:pick(0,1,2,3,4),10:note}
    if name=='sweepb':
        sp={1:pick(0,2,4),2:pick(0,2,3,4),0xb:pick(0,1,2,3,4)}
        for t in range(ntr): sp[0x11+t]=note
    if name=='bandsaw':
        sp={7:pick(0,1,2,3,4)}
        for t in range(ntr): sp[0xd+t]=note
        sp[0]=rrange(100,156); sp[1]=rrange(110,146)
    if name=='drum':
        for c in (14,15,16): sp[c]=lambda rng,i: 0 if rng.random()<0.6 else rng.randint(40,250)
        for c in (2,4,8,10,12): sp[c]=rrange(20,250)
    return sp

def fx_spec(name):
    sp={}
    if name=='chorus': sp={7:rrange(1,6),5:rrange(10,120),6:rrange(2,200),2:rrange(20,200),3:rrange(10,200)}
    if name=='glitch': sp={0:pick(1,2,3,4),1:rrange(1,20),2:rrange(1,40),3:pick(0,1),4:rrange(0,8),5:rrange(1,30),6:rrange(1,250),7:rrange(1,60)}
    if name=='delay': sp={4:rrange(1,120),5:rrange(1,120)}
    if name=='comb': sp={0:rrange(1,100)}
    if name=='comp': sp={1:rrange(1,100)}
    if name=='filter': sp={0:pick(0,1,2,3,4,5)}
    return sp

def monsta_spec(ntr):
    sp={0:rrange(1,8),1:pick(0,1,2,3,4,5),4:pick(0,1,2,3,4,5),7:pick(0,1,2,3,4,5),3:rrange(0x70,0x90),6:rrange(0x70,0x90),9:rrange(0x70,0x90),
        0xb:pick(0,1,2,3,4,5,6),0xc:rrange(30,200),0xd:rrange(5,100),0x1b:pick(0,0,0,3,10),0x1c:rrange(0,255)}
    for t in range(ntr): sp[0x1d+t]=note
    return sp
