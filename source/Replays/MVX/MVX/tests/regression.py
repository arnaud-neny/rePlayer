"""Differential regression: ORIGINAL x86 code (run as a 32-bit reference build) vs. this x64 port."""
import sys,os,subprocess,numpy as np
HERE=os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0,HERE)
import gensong
REF=os.environ.get('MVX_REF',os.path.join(HERE,'..','verification','ref32')); NEW=os.environ.get('MVX_NEW',os.path.join(HERE,'..','build','mvx_test64'))
def run(exe,blob):
    p=subprocess.run([exe],input=blob,capture_output=True); return p.returncode,np.frombuffer(p.stdout,dtype='<f4')
def cmp(songb,nticks):
    blob=gensong.pack(songb,nticks); r1,a=run(REF,blob); r2,b=run(NEW,blob)
    if r1 or r2 or a.size!=b.size: return ('FAIL',f'rc {r1}/{r2} sizes {a.size}/{b.size}',0,0)
    na=np.isnan(a); nb=np.isnan(b)
    if (na!=nb).any(): return ('FAIL','NaN mismatch',0,0)
    ia=np.isinf(a); ib=np.isinf(b)
    if (ia!=ib).any() or (a[ia]!=b[ib]).any(): return ('FAIL','inf mismatch',0,0)
    m=~(na|ia); d=np.abs(a[m].astype(np.float64)-b[m]); 
    exact=bool(a[m].view(np.uint32).tolist()==b[m].view(np.uint32).tolist()) if m.any() else True
    peak=float(np.abs(a[m]).max()) if m.any() else 0.0
    return ('EXACT' if exact else ('CLOSE' if (d<=1e-6*np.maximum(np.abs(a[m]),1e-3)+1e-9).all() else 'FAIL'),f'peak {peak:.3g}, max|diff| {d.max() if d.size else 0:.2g}',a.size,int(na.sum()))
GEN={'drum':1,'sweep':1,'sweepb':2,'bandsaw':2,'monsta':2}
FX=['comp','delay','disto','filter','flange','eq','shaper','reverb','glitch','freeverb','chorus','comb']
def spec(name,ntr):
    if name=='monsta': return gensong.monsta_spec(ntr)
    if name in GEN: return gensong.spec_for(name,ntr)
    return gensong.fx_spec(name)
if __name__=='__main__':
    SEEDS=range(1,9); bad=0; rows=[]
    for g,tr in GEN.items():
        res=[cmp(gensong.song([(g,tr,{'spec':spec(g,tr)})],[(1,0,255)],[1,0],12,seed=s),12) for s in SEEDS]
        rows.append((g,res))
    for fx in FX:
        res=[cmp(gensong.song([('bandsaw',2,{'spec':gensong.spec_for('bandsaw',2)}),(fx,1,{'spec':spec(fx,1)})],[(1,2,255),(2,0,255)],[1,2,0],10,seed=s),10) for s in SEEDS]
        rows.append((fx,res))
    print(f'{"machine":10s} {"runs":>5s} {"exact":>6s} {"close":>6s} {"FAIL":>5s}')
    for n,res in rows:
        ex=sum(r[0]=='EXACT' for r in res); cl=sum(r[0]=='CLOSE' for r in res); fl=sum(r[0]=='FAIL' for r in res); bad+=fl
        print(f'{n:10s} {len(res):5d} {ex:6d} {cl:6d} {fl:5d}'+('' if fl==0 else '   '+'; '.join(r[1] for r in res if r[0]=="FAIL")[:90]))
    # same machines with the FULL parameter range (0..254): branches that need values > 0x7f (e.g. EQ boost) only run here
    print('\nfull parameter range (0..254):')
    for g,tr in GEN.items():
        res=[cmp(gensong.song([(g,tr,{'spec':spec(g,tr),'maxval':254})],[(1,0,255)],[1,0],12,seed=s),12) for s in SEEDS]
        ex=sum(r[0]=='EXACT' for r in res); fl=sum(r[0]=='FAIL' for r in res); bad+=fl; print(f'  {g:10s} {ex}/{len(res)} exact')
    for fx in FX:
        res=[cmp(gensong.song([('bandsaw',2,{'spec':gensong.spec_for('bandsaw',2)}),(fx,1,{'spec':spec(fx,1),'maxval':254})],[(1,2,255),(2,0,255)],[1,2,0],10,seed=s),10) for s in SEEDS]
        ex=sum(r[0]=='EXACT' for r in res); fl=sum(r[0]=='FAIL' for r in res); bad+=fl; print(f'  {fx:10s} {ex}/{len(res)} exact')
    # kitchen sink
    ms=[('drum',1),('sweep',1),('sweepb',2),('bandsaw',2),('monsta',2),('filter',1),('disto',1),('chorus',1),('delay',1),('freeverb',1),('reverb',1),('eq',1),('comp',1),('flange',1),('shaper',1),('glitch',1),('comb',1)]
    conns=[(1,6,200),(2,6,200),(3,7,255),(4,7,180),(5,12,255),(6,8,255),(7,9,255),(8,10,200),(9,11,255),(10,13,255),(11,13,160),(12,14,255),(13,15,255),(14,16,255),(15,16,100),(16,17,255),(17,0,255),(12,0,100)]
    order=list(range(1,18))+[0]
    print('\nkitchen-sink (17 machines, 18 connections):')
    for s in range(1,6):
        machines=[(n,t,{'spec':spec(n,t)}) for n,t in ms]
        r=cmp(gensong.song(machines,conns,order,16,seed=s,vol=150),16)
        bad+=r[0]=='FAIL'; print(f'  seed {s}: {r[0]:5s} {r[1]}  ({r[2]} floats, {r[3]} NaN)')
    print('\nTOTAL FAILURES:',bad); sys.exit(1 if bad else 0)
