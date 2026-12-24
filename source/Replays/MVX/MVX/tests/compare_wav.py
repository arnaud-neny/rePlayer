#!/usr/bin/env python3
"""Render a .mvm song with the test driver and compare it with a reference WAV (float32 or 16-bit PCM, stereo).

    python3 compare_wav.py song.mvm preview.wav [path/to/mvx_test64] [ticks]

Prints RMS of the reference, of the render and of their difference (over the length of the WAV), the best scalar gain,
and how many samples are bit-identical (float WAVs only)."""
import sys, struct, subprocess, os
import numpy as np

def read_wav(path):
    d = open(path, 'rb').read()
    assert d[:4] == b'RIFF' and d[8:12] == b'WAVE', 'not a WAV file'
    p = 12; fmt = None; data = None
    while p + 8 <= len(d):
        cid = d[p:p+4]; sz = struct.unpack('<I', d[p+4:p+8])[0]
        if cid == b'fmt ': fmt = struct.unpack('<HHIIHH', d[p+8:p+24])
        elif cid == b'data': data = d[p+8:p+8+sz]
        p += 8 + sz + (sz & 1)
    tag, ch, rate, _, _, bits = fmt
    if tag == 3 and bits == 32: a = np.frombuffer(data, '<f4').copy()
    elif tag == 1 and bits == 16: a = np.frombuffer(data, '<i2').astype(np.float32)   # raw int16 values
    else: raise SystemExit(f'unsupported WAV format tag={tag} bits={bits}')
    return a, ch, rate, tag

def main():
    if len(sys.argv) < 3: sys.exit(__doc__)
    mvm, wav = sys.argv[1], sys.argv[2]
    here = os.path.dirname(os.path.abspath(__file__))
    exe = sys.argv[3] if len(sys.argv) > 3 else os.path.join(here, '..', 'build', 'mvx_test64')
    ticks = int(sys.argv[4]) if len(sys.argv) > 4 else 4000
    ref, ch, rate, tag = read_wav(wav)
    song = open(mvm, 'rb').read()
    need_ticks = ticks
    mode = 0 if tag == 3 else 0x80000000          # 16-bit WAV: compare against ClipBuffer output
    out = subprocess.run([exe], input=struct.pack('<II', need_ticks | mode, len(song)) + song, capture_output=True).stdout
    a = np.frombuffer(out, '<f4' if tag == 3 else '<i2')
    n = min(a.size, ref.size)
    x = a[:n].astype(np.float64); y = ref[:n].astype(np.float64)
    rms = lambda v: float(np.sqrt((v ** 2).mean()))
    g = float((x @ y) / (x @ x)) if (x @ x) > 0 else 0.0
    print(f'compared {n // ch} frames ({n/ch/rate:.2f} s)')
    print(f'rms(reference) {rms(y):.6g}   rms(render) {rms(x):.6g}   rms(difference) {rms(x - y):.6g}   relative {rms(x - y) / max(rms(y), 1e-30):.3e}')
    print(f'best scalar gain {g:.6f}   max |difference| {np.abs(x - y).max():.6g}')
    if tag == 3: print(f'bit-identical samples: {(a[:n].view(np.uint32) == ref[:n].view(np.uint32)).sum()} / {n}')

if __name__ == '__main__':
    main()
