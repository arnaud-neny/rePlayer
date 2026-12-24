import struct
def load(path):
    d=open(path,'rb').read()
    machine,nsec,ts,symptr,nsyms,opt,flags=struct.unpack_from('<HHIIIHH',d,0)
    secs=[]
    for i in range(nsec):
        o=20+opt+i*40
        name=d[o:o+8].rstrip(b'\0').decode()
        vs,va,rs,rp,relp,lnp,nrel,nln,ch=struct.unpack_from('<IIIIIIHHI',d,o+8)
        secs.append(dict(i=i+1,name=name,size=rs,ptr=rp,relptr=relp,nrel=nrel,ch=ch,data=d[rp:rp+rs] if rp else b'' ))
    # symbols
    syms=[];so=symptr+nsyms*18
    i=0
    while i<nsyms:
        o=symptr+i*18
        nm=d[o:o+8]
        if nm[:4]==b'\0\0\0\0':
            off=struct.unpack_from('<I',nm,4)[0]; e=d.index(b'\0',so+off); name=d[so+off:e].decode('latin-1')
        else: name=nm.rstrip(b'\0').decode('latin-1')
        val,sec,typ,sc,naux=struct.unpack_from('<IhHBB',d,o+8)
        syms.append(dict(idx=i,name=name,val=val,sec=sec,type=typ,sc=sc,naux=naux))
        i+=1+naux
    for s in secs:
        rels=[]
        for k in range(s['nrel']):
            o=s['relptr']+k*10
            va,si,t=struct.unpack_from('<IIH',d,o); rels.append((va,si,t))
        s['rels']=rels
    return dict(secs=secs,syms=syms,raw=d,symptr=symptr,nsyms=nsyms)
