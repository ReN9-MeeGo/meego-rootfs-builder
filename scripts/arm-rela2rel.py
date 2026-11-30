#!/usr/bin/env python3
"""Turn prelink's RELA tables in 32-bit ARM ELF files back into REL.

Harmattan prelinked its binaries; prelink rewrites ARM .rel.dyn as RELA to keep
the addends. glibc dropped RELA support on ARM (a REL-only target) after 2.36,
so such a file loads with none of its data relocations applied. REL keeps the
addend in the relocated word, so each RELA addend is written there and the
table is re-emitted as REL. Prelink's dynamic tags are renamed so nothing reads
them. Usage: arm-rela2rel.py FILE|DIR...  (in place; prints what it changed)
"""
import os, struct, sys

DT = {'RELA': 7, 'RELASZ': 8, 'RELAENT': 9, 'REL': 17, 'RELSZ': 18, 'RELENT': 19,
      'RELACOUNT': 0x6ffffff9, 'RELCOUNT': 0x6ffffffa}
PRELINK_TAGS = {0x6ffffdf5, 0x6ffffdf8, 0x6ffffef9, 0x6ffffdf7, 0x6ffffef8, 0x6ffffdf6}
DT_LOOS = 0x60000000
# The word is not read for these: S, or loader-filled.
NO_INPLACE_ADDEND = {20, 21, 22, 17}  # COPY, GLOB_DAT, JUMP_SLOT, TLS_DTPMOD32

def convert(path):
    with open(path, 'rb') as f:
        d = bytearray(f.read())
    if d[:4] != b'\x7fELF' or d[4] != 1 or d[5] != 1 or struct.unpack_from('<H', d, 18)[0] != 40:
        return None
    phoff, = struct.unpack_from('<I', d, 28)
    phentsize, phnum = struct.unpack_from('<HH', d, 42)
    loads, dyn = [], None
    for i in range(phnum):
        t, off, va, _, fsz, msz = struct.unpack_from('<IIIIII', d, phoff + i * phentsize)
        if t == 1: loads.append((va, off, fsz))
        if t == 2: dyn = (off, fsz)
    if not dyn: return None

    def foff(va):
        for v, o, s in loads:
            if v <= va < v + s: return o + va - v
        return None

    tags = []
    for o in range(dyn[0], dyn[0] + dyn[1], 8):
        tag, val = struct.unpack_from('<iI', d, o)
        tags.append((o, tag & 0xffffffff, val))
        if tag == 0: break
    tv = {t: v for _, t, v in tags}
    if DT['RELA'] not in tv: return None
    if DT['REL'] in tv:
        raise SystemExit(f'{path}: has both REL and RELA, not handled')
    base, size = foff(tv[DT['RELA']]), tv[DT['RELASZ']]
    assert tv.get(DT['RELAENT'], 12) == 12
    n = size // 12
    ents = [struct.unpack_from('<IIi', d, base + 12 * i) for i in range(n)]
    for r_off, r_info, addend in ents:
        if (r_info & 0xff) in NO_INPLACE_ADDEND: continue
        fo = foff(r_off)
        if fo is None:
            if addend: raise SystemExit(f'{path}: addend {addend} for {r_off:#x} has no file backing')
            continue
        struct.pack_into('<i', d, fo, addend)
    d[base:base + size] = b'\0' * size
    for i, (r_off, r_info, _) in enumerate(ents):
        struct.pack_into('<II', d, base + 8 * i, r_off, r_info)
    ren = {DT['RELA']: (DT['REL'], None), DT['RELASZ']: (DT['RELSZ'], 8 * n),
           DT['RELAENT']: (DT['RELENT'], 8), DT['RELACOUNT']: (DT['RELCOUNT'], None)}
    for o, t, v in tags:
        if t in ren:
            nt, nv = ren[t]
            struct.pack_into('<iI', d, o, nt, v if nv is None else nv)
        elif t in PRELINK_TAGS:
            struct.pack_into('<i', d, o, DT_LOOS)
    # Section header too, for readelf/objdump (the loader ignores it).
    shoff, = struct.unpack_from('<I', d, 32)
    shentsize, shnum = struct.unpack_from('<HH', d, 46)
    for i in range(shnum if shoff else 0):
        o = shoff + i * shentsize
        if struct.unpack_from('<I', d, o + 4)[0] == 4 and struct.unpack_from('<I', d, o + 16)[0] == base:
            struct.pack_into('<I', d, o + 4, 9)
            struct.pack_into('<I', d, o + 20, 8 * n)
            struct.pack_into('<I', d, o + 36, 8)
    with open(path, 'wb') as f:
        f.write(d)
    return n

def files(args):
    for a in args:
        if os.path.isdir(a):
            for root, _, names in os.walk(a):
                for name in names:
                    f = os.path.join(root, name)
                    if os.path.isfile(f) and not os.path.islink(f): yield f
        else:
            yield a

for p in files(sys.argv[1:]):
    n = convert(p)
    if n is not None: print(f'{p}: {n} RELA -> REL')
