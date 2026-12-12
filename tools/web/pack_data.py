#!/usr/bin/env python3
"""Packs the game's textures for the browser: build/data/{*.tex, chars/*.chr} -> web/dist/data/<name>.pk

Raw RGBA mip chains are what the engine reads, but shipping them raw forced the web build down to 512 px.
Here every mip level of every texture becomes WebP images instead (colour as one lossy RGB image, every other
channel as its own grey image, constant channels as a single byte), and everything else (headers, meshes, bones)
is gzipped. index.html decodes the images and rebuilds the exact file layout the engine expects, so the C++
loaders don't change. Mip levels are stored as they were made (coverage-kept alpha, normal variance), not rebuilt.

.pk layout (little endian): "SRPK", u32 version=1, u32 unpacked size, u32 segments; then per segment a u8 type:
  1 gzip bytes:  u32 len, gzip data
  2 image:       u16 w, u16 h, u8 groups; per group a u8 kind:
                   0 rgb  -> u32 len, webp     (channels 0-2)
                   1 grey -> u8 channel, u32 len, webp
                   2 flat -> u8 channel, u8 value
Small mips (under 16 px) go in the gzip stream raw.

Limits (env): MAX_TEX (world texture arrays, default 1024), MAX_CHR (character skin and hair colour, 1024; brows,
lashes and eyes half), MAX_CLOTH (clothing colour, 1024), MAX_NRM (character normal maps, 512). Quality: Q_RGB 88, Q_GREY 90.
"""
import os, struct, subprocess, sys, tempfile, gzip, hashlib
from concurrent.futures import ThreadPoolExecutor

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
SRC = os.environ.get('PK_SRC', os.path.join(ROOT, 'build', 'data'))
DST = os.environ.get('PK_OUT', os.path.join(ROOT, 'web', 'dist', 'data'))
MAX_TEX = int(os.environ.get('MAX_TEX', 1024))
MAX_CHR = int(os.environ.get('MAX_CHR', 1024))
MAX_NRM = int(os.environ.get('MAX_NRM', 512))
MAX_CLOTH = int(os.environ.get('MAX_CLOTH', 1024))
Q_RGB, Q_GREY = int(os.environ.get('Q_RGB', 88)), int(os.environ.get('Q_GREY', 90))
SMALL = 16
TMP = tempfile.mkdtemp(prefix='srpk-')


def chain_bytes(w, h, mips):
    return sum(max(1, w >> k) * max(1, h >> k) * 4 for k in range(mips))


def webp(kind, w, h, data, q, lossless=False):
    """data: bytes of one channel (grey) or interleaved RGB. Returns WebP bytes."""
    key = hashlib.md5(data).hexdigest()[:16]
    src = os.path.join(TMP, f'{key}.{"ppm" if kind == "rgb" else "pgm"}')
    out = src + '.webp'
    with open(src, 'wb') as f:
        f.write((b'P6' if kind == 'rgb' else b'P5') + b'\n%d %d\n255\n' % (w, h) + data)
    args = ['nice', '-n', '19', 'cwebp', '-quiet', '-m', '6' if w * h <= 512 * 512 else '4']
    args += ['-lossless', '-z', '6'] if lossless else ['-q', str(q), '-sharp_yuv' if kind == 'rgb' else '-af']
    if kind != 'rgb' and not lossless:
        args += ['-sns', '0']                  # data, not a photo: no perceptual noise shaping
    subprocess.run(args + [src, '-o', out], check=True)
    b = open(out, 'rb').read()
    os.remove(src); os.remove(out)
    return b


class Packer:
    def __init__(self):
        self.segs = []      # list of (type, payload or future)
        self.raw = bytearray()
        self.size = 0
        self.pool = POOL

    def bytes(self, b):
        self.raw += b
        self.size += len(b)

    def _flush(self):
        if self.raw:
            self.segs.append(('gz', bytes(self.raw)))
            self.raw = bytearray()

    def image(self, w, h, px, colour, alpha_lossless=False):
        """px: w*h*4 RGBA bytes. colour: channels 0-2 are a colour image (else four independent channels)."""
        self.size += len(px)
        if w < SMALL or h < SMALL:
            self.raw += px
            return
        self._flush()
        ch = [px[c::4] for c in range(4)]
        flat = [c.count(c[:1]) == len(c) for c in ch]
        groups = []
        if colour and not all(flat[:3]):
            rgb = bytearray(w * h * 3)
            rgb[0::3], rgb[1::3], rgb[2::3] = ch[0], ch[1], ch[2]
            groups.append((0, None, self.pool.submit(webp, 'rgb', w, h, bytes(rgb), Q_RGB)))
            todo = [3]
        else:
            todo = [0, 1, 2, 3]
        for c in todo:
            if flat[c]:
                groups.append((2, c, ch[c][0]))
            else:
                groups.append((1, c, self.pool.submit(webp, 'grey', w, h, bytes(ch[c]), Q_GREY, alpha_lossless and c == 3)))
        self.segs.append(('img', (w, h, groups)))

    def write(self, path):
        self._flush()
        out = [b'SRPK', struct.pack('<3I', 1, self.size, len(self.segs))]
        for t, p in self.segs:
            if t == 'gz':
                z = gzip.compress(p, 6, mtime=0)
                out += [b'\x01', struct.pack('<I', len(z)), z]
            else:
                w, h, groups = p
                out += [b'\x02', struct.pack('<HHB', w, h, len(groups))]
                for kind, c, v in groups:
                    if kind == 0:
                        b = v.result(); out += [b'\x00', struct.pack('<I', len(b)), b]
                    elif kind == 1:
                        b = v.result(); out += [b'\x01', struct.pack('<BI', c, len(b)), b]
                    else:
                        out += [b'\x02', struct.pack('<BB', c, v)]
        data = b''.join(out)
        with open(path + '.tmp', 'wb') as f:
            f.write(data)
        os.replace(path + '.tmp', path)
        return len(data)


def pack_chr(src):
    d = open(src, 'rb').read()
    magic, ver, bones, textures, materials, submeshes, verts, inds = struct.unpack_from('<4s7I', d, 0)
    assert magic == b'SRCH'
    pk = Packer()
    p = 32 + bones * 48
    pk.bytes(d[:p])
    for _ in range(textures):
        w, h, mips, kind = struct.unpack_from('<4I', d, p); p += 16
        n = chain_bytes(w, h, mips)
        # skin (exported at 2048) keeps 1024; normal maps go to half that (their fine detail is re-made in the shader:
        # woven fabric, pores), and so do the mostly empty brow and lash cards
        # (the head's own maps, exported at 2048, keep 1024 for both colour and normals: that is where people look)
        lim = (MAX_CHR if w >= 2048 else MAX_CHR // 2) if kind == 0 else (MAX_CHR if w >= 2048 else MAX_NRM)
        if kind == 0 and w >= 1024:
            a = d[p + 3:p + w * h * 4:4 * 61]
            cover = sum(1 for b in a if b > 128) / max(1, len(a))
            if 0.25 < cover < 0.9:
                lim = MAX_CHR        # head hair (alpha-cut, about half covered): halved, its strands smear into a helmet
            elif cover >= 0.9:
                lim = MAX_CLOTH      # clothing: its stitching, seams, sweat and wear are drawn texel-thin
        drop = 0
        while mips - drop > 1 and max(w >> drop, h >> drop) > lim:
            drop += 1
        q = p + chain_bytes(w, h, drop)
        pk.bytes(struct.pack('<4I', max(1, w >> drop), max(1, h >> drop), mips - drop, kind))
        has_alpha = kind == 0 and any(b != 255 for b in d[p + 3:p + w * h * 4:4 * 97])
        for m in range(drop, mips):
            mw, mh = max(1, w >> m), max(1, h >> m)
            pk.image(mw, mh, d[q:q + mw * mh * 4], colour=(kind == 0), alpha_lossless=has_alpha)
            q += mw * mh * 4
        p += n
    tail = d[p:]
    if ver >= 3:
        tail = thin_strands(tail, materials, submeshes, verts, inds)
    pk.bytes(tail)
    return pk


def quantize_strands(raw, npt):
    """float records -> 56-byte ones: root f32 x3, the other points as int16 offsets from it (0.05 mm), unit normal
    int8 x3, joints/weights u8 x8, half width u16 (um), random u8, 2 pad bytes."""
    rs = npt * 12 + 28
    fin = struct.Struct('<%df3f8B2f' % (npt * 3))
    fout = struct.Struct('<3f%dh3b8BHB2x' % ((npt - 1) * 3))
    out = bytearray()
    cl = lambda v, lo, hi: lo if v < lo else (hi if v > hi else v)
    for k in range(len(raw) // rs):
        r = fin.unpack_from(raw, k * rs)
        pts, nrm, jw, hw, rnd = r[:npt * 3], r[npt * 3:npt * 3 + 3], r[npt * 3 + 3:npt * 3 + 11], r[-2], r[-1]
        off = [cl(int(round((pts[i] - pts[i % 3]) / 0.00005)), -32767, 32767) for i in range(3, npt * 3)]
        out += fout.pack(pts[0], pts[1], pts[2], *off, *[cl(int(round(c * 127)), -127, 127) for c in nrm], *jw,
                         cl(int(round(hw * 1e6)), 0, 65535), cl(int(round(rnd * 255)), 0, 255))
    return bytes(out)


STRAND_SHARE = 0.6   # the browser draws (and so downloads) this share of each character's hairs


def thin_strands(tail, materials, submeshes, verts, inds):
    """Version 3 files: keep the first STRAND_SHARE of every strand group (hairs are stored in random order)."""
    q = materials * 20 + submeshes * 12 + verts * 56 + inds * 4
    head = bytearray(tail[:q])
    nclip, nmark = struct.unpack_from('<2I', tail, q)
    if nclip:                                   # baked clips: leave the file alone
        return tail
    q2 = q + 8 + nmark * 48
    cnt, npt, ng = struct.unpack_from('<3I', tail, q2)
    groups = [struct.unpack_from('<3I', tail, q2 + 12 + 12 * g) for g in range(ng)]
    rs = npt * 12 + 28
    base = q2 + 12 + 12 * ng
    out_groups, recs, first = [], [], 0
    for mat, f, c in groups:
        k = max(1, int(c * STRAND_SHARE))
        recs.append(quantize_strands(tail[base + f * rs: base + (f + k) * rs], npt))
        out_groups.append((mat, first, k)); first += k
    out = head + tail[q:q2] + struct.pack('<3I', first, npt | 0x100, ng)   # 0x100: quantized records
    for g in out_groups:
        out += struct.pack('<3I', *g)
    return bytes(out) + b''.join(recs)


def pack_tex(src):
    d = open(src, 'rb').read()
    magic, ver, layers, size, mips = struct.unpack_from('<4s4I', d, 0)
    assert magic == b'SRTA'
    per = chain_bytes(size, size, mips)
    drop = 0
    while mips - drop > 1 and (size >> drop) > MAX_TEX:
        drop += 1
    pk = Packer()
    pk.bytes(struct.pack('<4s4I', magic, ver, layers, size >> drop, mips - drop))
    for arr in range(2):               # A: sRGB albedo + AO;  B: normal x, normal y, roughness, metal
        for l in range(layers):
            q = 20 + (arr * layers + l) * per + chain_bytes(size, size, drop)
            for m in range(drop, mips):
                s = max(1, size >> m)
                pk.image(s, s, d[q:q + s * s * 4], colour=(arr == 0))
                q += s * s * 4
    return pk


POOL = ThreadPoolExecutor(max_workers=2)
os.makedirs(DST, exist_ok=True)
me = os.path.getmtime(os.path.abspath(__file__))
listing = []
for dp, dn, fn in sorted(os.walk(SRC)):
    for f in sorted(fn):
        if not f.endswith(('.chr', '.tex')):
            continue
        s = os.path.join(dp, f)
        rel = os.path.relpath(s, SRC)
        out = os.path.join(DST, rel.replace('/', '_') + '.pk')
        if not (os.path.exists(out) and os.path.getmtime(out) > max(os.path.getmtime(s), me)):
            pk = pack_chr(s) if f.endswith('.chr') else pack_tex(s)
            n = pk.write(out)
            print(f'  PK {rel:22s} {os.path.getsize(s) / 1e6:7.1f} MB -> {n / 1e6:6.1f} MB (unpacks to {pk.size / 1e6:.1f} MB)', flush=True)
        listing.append(f'{rel} {os.path.getsize(out)}')
POOL.shutdown()
with open(os.path.join(DST, 'files.txt'), 'w') as f:
    f.write('\n'.join(listing) + '\n')
try:
    os.rmdir(TMP)
except OSError:
    pass
