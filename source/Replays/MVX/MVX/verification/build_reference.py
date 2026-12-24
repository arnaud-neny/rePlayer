#!/usr/bin/env python3
"""
Build a runnable 32-bit REFERENCE of the ORIGINAL x86 MVXLibrary.lib on Linux (x86-64 host with gcc + binutils),
so the x64 port can be compared against the real original code, sample by sample.

    python3 build_reference.py /path/to/MVXLibrary.lib

Produces ./ref32  (reads: u32 nticks, u32 songsize, song bytes;  writes float32 stereo samples to stdout;
                   if bit 31 of nticks is set it writes the 16-bit output of mvxSystem_ClipBuffer instead).

What it does to the original objects (all mechanical; no source is involved):
  1. unpacks the MSVC .lib (ar) into COFF objects;
  2. NOPs the three MSVC SEH-chain instructions that touch fs:[0] (there is no Windows TIB on Linux);
  3. subtracts 4 from every IMAGE_REL_I386_REL32 addend (COFF stores PC-relative addends differently from ELF;
     without this every call/jmp lands 4 bytes past its target);
  4. converts to ELF32 and strips CodeView / linker-directive sections;
  5. links with small freestanding stubs for the CRT/libm helpers (x87 sin/cos/pow/atan/fmod, _ftol3/_dtol3,
     operator new/delete, memset/memcpy ...).
The Windows-only parts (DirectSound, threads, ACM) are linked to inert stubs and are never executed by the tests.
"""
import os, sys, struct, subprocess, shutil
HERE = os.path.dirname(os.path.abspath(__file__)); sys.path.insert(0, HERE)
import coff

def unpack(lib, outdir):
    os.makedirs(outdir, exist_ok=True)
    d = open(lib, 'rb').read(); assert d[:8] == b'!<arch>\n', 'not an ar archive'
    p = 8; tbl = b''; names = []
    while p < len(d):
        h = d[p:p+60]; p += 60
        name = h[:16].decode().strip(); size = int(h[48:58]); body = d[p:p+size]; p += size + (size & 1)
        if name == '//': tbl = body; continue
        if name == '/': continue
        if name[0] == '/' and name[1:].isdigit():
            o = int(name[1:]); e = o
            while e < len(tbl) and tbl[e] not in (0, 10): e += 1
            name = tbl[o:e].decode().rstrip('/')
        else:
            name = name.rstrip('/')
        base = os.path.basename(name.replace('\\', '/'))
        open(os.path.join(outdir, base), 'wb').write(body); names.append(base)
    return names

def patch(objdir, outdir):
    os.makedirs(outdir, exist_ok=True)
    pats = [(bytes.fromhex('64a100000000'),   bytes.fromhex('31c090909090')),      # mov eax,fs:[0]  -> xor eax,eax; nops
            (bytes.fromhex('64a300000000'),   bytes.fromhex('909090909090')),      # mov fs:[0],eax  -> nops
            (bytes.fromhex('64890d00000000'), bytes.fromhex('90909090909090'))]    # mov fs:[0],ecx  -> nops
    nfs = nrel = 0
    for f in sorted(os.listdir(objdir)):
        o = coff.load(os.path.join(objdir, f)); raw = bytearray(o['raw'])
        for s in o['secs']:
            if s['name'].startswith('.text') and s['size']:
                a, b = s['ptr'], s['ptr'] + s['size']
                for pat, rep in pats:
                    i = a
                    while True:
                        i = raw.find(pat, i, b)
                        if i < 0: break
                        raw[i:i+len(pat)] = rep; nfs += 1; i += len(pat)
        for s in o['secs']:
            for va, si, t in s['rels']:
                if t == 0x14:                                        # IMAGE_REL_I386_REL32
                    off = s['ptr'] + va; v = struct.unpack_from('<i', raw, off)[0]
                    struct.pack_into('<i', raw, off, v - 4); nrel += 1
        open(os.path.join(outdir, f), 'wb').write(raw)
    print(f'patched {nfs} fs: accesses, adjusted {nrel} REL32 addends')

def run(*a):
    if subprocess.run(a).returncode: sys.exit('command failed: ' + ' '.join(a))

def main():
    if len(sys.argv) < 2: sys.exit(__doc__)
    work = os.path.join(HERE, '_work'); shutil.rmtree(work, ignore_errors=True); os.makedirs(work)
    raw = os.path.join(work, 'obj'); pat = os.path.join(work, 'obj_patched'); elf = os.path.join(work, 'elf')
    names = unpack(sys.argv[1], raw); print('unpacked', len(names), 'objects')
    patch(raw, pat); os.makedirs(elf)
    for f in sorted(os.listdir(pat)):
        run('objcopy', '-I', 'pe-i386', '-O', 'elf32-i386', '--remove-section=.debug$S', '--remove-section=.debug$T',
            '--remove-section=.drectve', '--remove-section=.chks64', '--remove-section=.sxdata',
            os.path.join(pat, f), os.path.join(elf, os.path.splitext(f)[0] + '.o'))
    F = ['-m32', '-O1', '-ffreestanding', '-fno-builtin', '-fno-pic', '-msse2', '-mfpmath=sse', '-msse3', '-fno-stack-protector']
    def build(src, sym, out):
        run('gcc', *F, '-c', os.path.join(HERE, src), '-o', os.path.join(work, out + '0.o'))
        run('objcopy', '--redefine-syms=' + os.path.join(HERE, sym), os.path.join(work, out + '0.o'), os.path.join(work, out + '.o'))
    build('stubs.c', 'stubs_c.sym', 'stubs_c')
    run('gcc', '-m32', '-c', os.path.join(HERE, 'stubs.S'), '-o', os.path.join(work, 'stubs_s0.o'))
    run('objcopy', '--redefine-syms=' + os.path.join(HERE, 'stubs_s.sym'), os.path.join(work, 'stubs_s0.o'), os.path.join(work, 'stubs_s.o'))
    build('driver32.c', 'driver32.sym', 'drv')
    objs = [os.path.join(elf, f) for f in sorted(os.listdir(elf))]
    out = os.path.join(HERE, 'ref32')
    run('ld', '-m', 'elf_i386', '-z', 'muldefs', '-static', '-e', '_start', '-o', out,
        os.path.join(work, 'drv.o'), os.path.join(work, 'stubs_c.o'), os.path.join(work, 'stubs_s.o'), *objs)
    print('built', out)

if __name__ == '__main__':
    main()
