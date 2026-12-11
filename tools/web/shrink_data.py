#!/usr/bin/env python3
"""Makes the smaller asset set for the browser build: build/data -> build/webdata.
Drops the top mip levels so no texture is larger than MAX px (meshes, bones and clips are unchanged)."""
import os, struct, sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
SRC, DST = os.path.join(ROOT, 'build', 'data'), os.path.join(ROOT, 'build', 'webdata')
MAX_CHR, MAX_NRM, MAX_TEX = int(os.environ.get('MAX_CHR', 1024)), int(os.environ.get('MAX_NRM', 512)), int(os.environ.get('MAX_TEX', 512))

def chain_bytes(w, h, mips):
    return sum(max(1, w >> k) * max(1, h >> k) * 4 for k in range(mips))

def shrink_chr(src, dst):
    d = open(src, 'rb').read()
    magic, ver, bones, textures, materials, submeshes, verts, inds = struct.unpack_from('<4s7I', d, 0)
    assert magic == b'SRCH'
    p = 32 + bones * 48
    out = [d[:p]]
    for _ in range(textures):
        w, h, mips, kind = struct.unpack_from('<4I', d, p); p += 16
        n = chain_bytes(w, h, mips)
        px = d[p:p + n]; p += n
        drop = 0
        lim = MAX_CHR if kind == 0 else MAX_NRM
        while mips - drop > 1 and max(w >> drop, h >> drop) > lim: drop += 1
        skip = chain_bytes(w, h, drop)
        out.append(struct.pack('<4I', max(1, w >> drop), max(1, h >> drop), mips - drop, kind))
        out.append(px[skip:])
    out.append(d[p:])
    open(dst, 'wb').write(b''.join(out))

def shrink_tex(src, dst):
    d = open(src, 'rb').read()
    magic, ver, layers, size, mips = struct.unpack_from('<4s4I', d, 0)
    assert magic == b'SRTA'
    per = chain_bytes(size, size, mips)
    drop = 0
    while mips - drop > 1 and (size >> drop) > MAX_TEX: drop += 1
    skip = chain_bytes(size, size, drop)
    out = [struct.pack('<4s4I', magic, ver, layers, size >> drop, mips - drop)]
    base = 20
    for arr in range(2):
        for l in range(layers):
            o = base + (arr * layers + l) * per
            out.append(d[o + skip:o + per])
    open(dst, 'wb').write(b''.join(out))

for dp, dn, fn in os.walk(SRC):
    for f in fn:
        s = os.path.join(dp, f); t = os.path.join(DST, os.path.relpath(s, SRC))
        os.makedirs(os.path.dirname(t), exist_ok=True)
        if f.endswith('.chr'): shrink_chr(s, t)
        elif f.endswith('.tex'): shrink_tex(s, t)
        else: continue
        print(f'{os.path.relpath(s, SRC):24s} {os.path.getsize(s) / 1e6:7.1f} MB -> {os.path.getsize(t) / 1e6:6.1f} MB')
