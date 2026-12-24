#!/usr/bin/env python3
"""Render every .mvm in a directory with the PORT (loading the original file as-is) and with the ORIGINAL x86 library (loading the canonical
version produced by tools/mvm_upgrade.py --bypass-empty) and require bit-identical output.

    python3 compare_songs.py DIR [seconds]
The original library cannot read older containers / zero-stripped files, hence the conversion; machines without tick data become a Filter in
mode 0 (exact pass-through) for the original, which is what the port does for them."""
import sys, os, glob, struct, subprocess
import numpy as np
HERE = os.path.dirname(os.path.abspath(__file__)); sys.path.insert(0, os.path.join(HERE, '..', 'tools'))
import mvm_upgrade
REF = os.environ.get('MVX_REF', os.path.join(HERE, '..', 'verification', 'ref32'))
NEW = os.environ.get('MVX_NEW', os.path.join(HERE, '..', 'build', 'mvx_test64_fake'))   # byte-copy ACM stand-in, like the reference
def run(exe, d, nt):
    p = subprocess.run([exe], input=struct.pack('<II', nt, len(d)) + d, capture_output=True)
    return p.returncode, np.frombuffer(p.stdout, '<f4')
def main():
    folder = sys.argv[1]; secs = float(sys.argv[2]) if len(sys.argv) > 2 else 30
    ok_all = True
    print(f'{"song":28s} {"variant":46s} {"secs":>5s}  result')
    for f in sorted(glob.glob(os.path.join(folder, '*.mvm'))):
        d = open(f, 'rb').read(); name = os.path.basename(f)[:-4]
        try: canon, info = mvm_upgrade.normalize(d, bypass_empty=True)
        except mvm_upgrade.SongError as e: print(f'{name:28s} REJECTED by the loader: {e}'); continue
        nt = int(secs * 44100 / (2646000 // (d[4] * d[5]))) + 1
        r1, a = run(NEW, d, nt); r2, x = run(REF, canon, nt)
        ok = r1 == 0 and r2 == 0 and a.size > 0 and a.size == x.size and (a.view(np.uint32) == x.view(np.uint32)).all()
        ok_all &= ok
        print(f'{name:28s} {info["variant"][:46]:46s} {a.size/2/44100:5.1f}  ' + ('IDENTICAL' if ok else f'FAIL (rc {r1}/{r2}, {a.size}/{x.size} floats)'))
    print('\nALL IDENTICAL' if ok_all else '\nFAILURES'); sys.exit(0 if ok_all else 1)
if __name__ == '__main__': main()
