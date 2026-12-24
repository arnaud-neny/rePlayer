#!/usr/bin/env python3
"""
Convert any known .mvm container variant to the canonical layout MVXLibrary reads, so even the ORIGINAL x86 library can load it.

    python3 mvm_upgrade.py in.mvm                       analyse: print the detected variant and the machine table
    python3 mvm_upgrade.py in.mvm out.mvm               convert
    python3 mvm_upgrade.py in.mvm out.mvm --bypass-empty   also turn machines WITHOUT tick data into a Filter in mode 0 (a bit-exact pass-through
                                                        in the original), which is what this port does for them. Needed for the original library:
                                                        it would run such machines on uninitialised memory (a Delay with time 0 divides by zero).

Variants (they differ only in block headers; the machine columns are identical)
    master : [u16 ticks][vol x ticks][tpb x ticks]([bpm x ticks])         2 or 3 sequences
    machine: [u16 clipStart][u16 clipEnd][u16 ticks][u8 tracks][columns]  7-byte header   |   [u16 ticks][columns]  legacy
    + some files have their trailing zero bytes stripped; they are restored (a bounded amount, same rule as the C++ loader).
This is a transcription of src/mvxSongFormat.cpp; tests/ cross-checks the two byte for byte.
"""
import sys, struct

TAB = bytes.fromhex('05000e0302000a0103000a00030011010300090005020101010103000101030005000d01000508001d0110010500110108000300')
NAMES = {0:'Master',1:'Drum',2:'Disto',3:'Sweep',4:'Filter',5:'Delay',6:'Comp',7:'Sweep_B',8:'Flange',9:'EQ',0xf:'Shaper',0x10:'Reverb',
         0x11:'BandSaw',0x12:'Sampler',0x13:'Glitch',0x14:'Monsta',0x15:'Grain',0x16:'Freeverb',0x17:'GrainDLS',0x18:'Chorus',0x19:'Comb'}
LEGACY_IDS = {1, 2, 3, 4, 5, 8, 9}
TRACK_LIMITED = {7, 0x11, 0x12, 0x14, 0x15, 0x17}
MAX_SONG = 256 << 20
MAX_LEFTOVER = 16

class SongError(Exception): pass

def stride(mid, tracks): return TAB[2*mid] + TAB[2*mid+1] * tracks

class Reader:
    def __init__(s, d): s.d = d; s.n = len(d)
    def at(s, i): return s.d[i] if i < s.n else 0
    def u16(s, i): return s.at(i) | (s.at(i+1) << 8)
    def u32(s, i): return s.at(i) | (s.at(i+1) << 8) | (s.at(i+2) << 16) | (s.at(i+3) << 24)
    def padded(s, off, ln):
        part = s.d[off:off+ln] if off < s.n else b''
        return part + bytes(ln - len(part))

def make_plan(r, n, ids, p0, seqs, legacy, max_end):
    p = p0; master_begin = p; mt = r.u16(p); p += 2 + seqs * mt
    if p > max_end: return None
    machines = []
    for i in range(1, n):
        mid = ids[i]; hdr = p
        if legacy:
            if mid not in LEGACY_IDS: return None
            ticks = r.u16(p); tracks = 1; p += 2
        else:
            ticks = r.u16(p+4); tracks = r.at(p+6); p += 7
        if p > max_end: return None
        if mid in TRACK_LIMITED and tracks > 10: return None
        body = p
        st = stride(mid, 1) if mid in LEGACY_IDS else stride(mid, tracks)
        rows = st * ticks
        if mid == 0x12:
            q = p + 1
            for _ in range(r.at(p)):
                if r.at(q) >= 10: return None
                q += 0x1d + r.u32(q+1)
                if q > max_end: return None
            p = q + rows
        elif mid == 0x15:
            n2 = r.u32(p+0x16); p += (0x1a + 2*n2 if r.at(p+0x15) == 0 else 0x1e + n2) + rows
        elif mid == 0x17: p += 0x0e + rows
        else: p += rows
        if p > max_end: return None
        machines.append((mid, hdr, ticks, tracks, body, p))
    return dict(master_begin=master_begin, master_ticks=mt, end=p, machines=machines)

VARIANTS = [(3, False), (2, False), (2, True), (3, True)]            # preference order on ties

def normalize(d, bypass_empty=False):
    """Returns (canonical_bytes, info). Raises SongError if the song cannot be loaded safely."""
    size = len(d)
    if size < 14 or size > MAX_SONG: raise SongError('file size out of range')
    r = Reader(d); n = d[10]
    if n < 1 or 11 + 2*n + 1 > size: raise SongError('bad machine count / header')
    ids = list(d[11:11+n]); order = list(d[11+n:11+2*n]); nc = d[11+2*n]; p0 = 11 + 2*n + 1 + 3*nc
    if p0 > size: raise SongError('connection list runs past end of file')
    if d[4] == 0 or d[5] == 0: raise SongError('BPM or TPB is 0')
    if ids[0] != 0: raise SongError('machine 0 is not the master')
    for i in range(n):
        if i > 0 and not ((1 <= ids[i] <= 9) or (0x0f <= ids[i] <= 0x19)): raise SongError(f'machine {i}: unknown id {ids[i]:#x}')
        if order[i] >= n: raise SongError('machine order index out of range')
    for c in range(nc):
        s, t = d[11+2*n+1+3*c], d[11+2*n+2+3*c]
        if s >= n or t >= n: raise SongError('connection index out of range')
    max_end = size + min(max(16384, size // 10), 64 << 20)
    song_len = r.u32(6)
    def plausible(pl):
        ok = lambda t: t <= 1 or t == song_len
        return ok(pl['master_ticks']) and all(ok(m[2]) for m in pl['machines'])
    best = None
    for vi, (seqs, legacy) in enumerate(VARIANTS):
        pl = make_plan(r, n, ids, p0, seqs, legacy, max_end)
        if pl is None: continue
        if pl['end'] >= size: cost = pl['end'] - size
        else: cost = size - pl['end']
        plaus = plausible(pl)
        if cost > MAX_LEFTOVER and not plaus: continue
        if best is None or (plaus and not best[3]) or (plaus == best[3] and cost < best[0]): best = (cost, vi, pl, plaus)
    if best is None: raise SongError('does not fit any known .mvm container variant')
    cost, vi, pl, _ = best; seqs, legacy = VARIANTS[vi]
    out = bytearray(d[:p0]); mt = pl['master_ticks']
    out += struct.pack('<H', mt) + r.padded(pl['master_begin'] + 2, mt * 2)
    out += r.padded(pl['master_begin'] + 2 + mt * 2, mt) if seqs == 3 else bytes([0xff]) * mt
    ids = bytearray(ids); empty = []
    for k, (mid, hdr, ticks, tracks, body, end) in enumerate(pl['machines']):
        idx = k + 1
        if bypass_empty and ticks == 0 and mid not in (0x12, 0x15, 0x17):
            ids[idx] = 4; empty.append(idx)                                   # Filter, mode 0: exact pass-through in the original
            out += struct.pack('<HHHB', 0, 0xffff, 1, 0) + bytes(3); continue
        out += struct.pack('<HHHB', 0, 0xffff, ticks, 1) if legacy else r.padded(hdr, 7)
        out += r.padded(body, end - body)
    out[11:11+n] = ids
    tpb = out[p0 + 2 + mt: p0 + 2 + 2*mt]; bpm = out[p0 + 2 + 2*mt: p0 + 2 + 3*mt]
    if 0 in tpb or 0 in bpm: raise SongError('a TPB/BPM sequence contains 0')
    info = dict(variant=f"master {seqs} sequences, {'2-byte (legacy)' if legacy else '7-byte'} machine headers",
                implicit_zero_bytes=max(0, pl['end'] - size), unexplained_bytes=max(0, size - pl['end']), consumed=min(pl['end'], size), machines=pl['machines'], ids=bytes(ids), empty=empty)
    return bytes(out), info

def main():
    args = [a for a in sys.argv[1:] if not a.startswith('--')]; flags = [a for a in sys.argv[1:] if a.startswith('--')]
    if not args: sys.exit(__doc__)
    d = open(args[0], 'rb').read()
    try: out, info = normalize(d, bypass_empty='--bypass-empty' in flags)
    except SongError as e: sys.exit(f'{args[0]}: cannot be loaded: {e}')
    print(f'{args[0]}: {len(d)} bytes; detected: {info["variant"]}; implicit trailing zero bytes restored: {info["implicit_zero_bytes"]}')
    ids = list(d[11:11+d[10]])
    ticks_empty = [i+1 for i, m in enumerate(info['machines']) if m[2] == 0]
    print(f'  {len(ids)} machines; machines without tick data: {[(i, NAMES[ids[i]]) for i in ticks_empty] or "none"}')
    if info['unexplained_bytes']: print(f'  unrelated trailing data kept: {info["unexplained_bytes"]} bytes')
    if len(args) > 1:
        out += d[info['consumed']:]
        open(args[1], 'wb').write(out); print(f'  wrote {args[1]} ({len(out)} bytes, canonical layout)')

if __name__ == '__main__':
    main()
