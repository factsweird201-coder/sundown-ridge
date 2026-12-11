#!/usr/bin/env python3
"""Rebuilds build/data from the browser build's texture packs, for a machine without Blender or the source assets.

Downloads data/files.txt and every <name>.pk from the published browser version, unpacks them exactly as
web/index.html does (gzip segments, WebP images per channel, flat channels) and writes the .tex/.chr files the
engine loads. The result is the browser's resolution (world textures and skin 1024 px, clothing and normal maps
512 px), which is fine for development; release builds should use the full-size data from tools/make_*.py.

Usage:  python tools/fetch_web_data.py [base_url]      (needs Pillow: pip install pillow)
"""
import gzip, io, os, struct, sys, urllib.request
from PIL import Image

BASE = (sys.argv[1] if len(sys.argv) > 1 else 'https://factsweird201-coder.github.io/sundown-ridge/').rstrip('/') + '/'
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DST = os.path.join(ROOT, 'build', 'data')


def get(url):
    with urllib.request.urlopen(urllib.request.Request(url, headers={'User-Agent': 'sundown-ridge-fetch'})) as r:
        data = r.read()
    return gzip.decompress(data) if data[:2] == b'\x1f\x8b' else data


def unpack(buf):
    magic, ver, size, nseg = struct.unpack_from('<4s3I', buf, 0)
    if magic != b'SRPK':
        raise ValueError('bad texture pack')
    out = bytearray(size)
    p, o = 16, 0
    for _ in range(nseg):
        kind = buf[p]; p += 1
        if kind == 1:
            n, = struct.unpack_from('<I', buf, p); p += 4
            z = gzip.decompress(buf[p:p + n]); p += n
            out[o:o + len(z)] = z; o += len(z)
            continue
        w, h, groups = struct.unpack_from('<HHB', buf, p); p += 5
        n = w * h
        for _ in range(groups):
            g = buf[p]; p += 1
            if g == 2:                                    # a constant channel
                c, v = buf[p], buf[p + 1]; p += 2
                out[o + c:o + n * 4:4] = bytes([v]) * n
                continue
            c = buf[p] if g == 1 else 0
            if g == 1:
                p += 1
            ln, = struct.unpack_from('<I', buf, p); p += 4
            img = Image.open(io.BytesIO(buf[p:p + ln])); p += ln
            if img.size != (w, h):
                raise ValueError('image size mismatch')
            if g == 0:                                    # colour: channels 0-2
                rgb = img.convert('RGB').tobytes()
                for k in range(3):
                    out[o + k:o + n * 4:4] = rgb[k::3]
            else:                                         # one grey channel
                out[o + c:o + n * 4:4] = img.convert('L').tobytes()
        o += n * 4
    if o != size:
        raise ValueError('texture pack size mismatch')
    return bytes(out)


def main():
    listing = [l.split() for l in get(BASE + 'data/files.txt').decode().splitlines() if l.strip()]
    for name, _size in listing:
        pk = get(BASE + 'data/' + name.replace('/', '_') + '.pk')
        data = unpack(pk)
        dst = os.path.join(DST, *name.split('/'))
        os.makedirs(os.path.dirname(dst), exist_ok=True)
        with open(dst + '.tmp', 'wb') as f:
            f.write(data)
        os.replace(dst + '.tmp', dst)
        print(f'  {name:22s} {len(pk) / 1e6:6.1f} MB -> {len(data) / 1e6:6.1f} MB', flush=True)
    print('wrote ' + DST)


if __name__ == '__main__':
    main()
