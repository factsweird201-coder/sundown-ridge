# Modelled gear fitted to a character's clothes (game space: +Y up, +Z forward), for tools/make_humans.py:
# braces (webbing straps over the shirt, crossed at the back, leather button tabs at the waistband, metal adjusters on
# the chest), horn buttons down the shirt front and on the cuffs, and spurs on the boots (heel band, shank, rowel,
# leather strap over the instep). Every part comes with its own generated maps and is skinned in the exporter by
# copying the weights of the nearest vertex of the garment it sits on.
import math
import numpy as np
from mathutils import Vector
from mathutils.bvhtree import BVHTree


# ------------------------------------------------------------------ geometry helpers
class Part:
    def __init__(self, mat, on):
        self.mat, self.on = mat, on          # material key, garment the weights are copied from
        self.P, self.N, self.UV, self.T, self.F = [], [], [], [], []

    def add(self, P, N, UV, T, F):
        base = sum(len(p) for p in self.P)
        self.P.append(np.asarray(P, np.float32)); self.N.append(np.asarray(N, np.float32))
        self.UV.append(np.asarray(UV, np.float32)); self.T.append(np.asarray(T, np.float32))
        self.F.append(np.asarray(F, np.int64) + base)

    def arrays(self):
        return (np.concatenate(self.P), np.concatenate(self.N), np.concatenate(self.UV), np.concatenate(self.T),
                np.concatenate(self.F))


def _nz(v):
    return v / np.maximum(np.linalg.norm(v, axis=-1, keepdims=True), 1e-9)


def loft(part, path, up, width, thick, v_scale=10.0, u0=0.0, u1=1.0, closed=False):
    """Flat strap along `path` (k,3), its face turned to `up` (k,3): a box section `width` x `thick`.
    uv: u across the top face (u0..u1), v metres along the path x v_scale."""
    path = np.asarray(path, np.float64); up = _nz(np.asarray(up, np.float64))
    k = len(path)
    tg = np.gradient(path, axis=0) if k > 2 else np.repeat((path[1:] - path[:1]), k, 0)
    tg = _nz(tg)
    side = _nz(np.cross(up, tg))
    up = _nz(np.cross(tg, side))
    s = np.concatenate([[0], np.cumsum(np.linalg.norm(np.diff(path, axis=0), axis=1))]) * v_scale
    hw, ht = width * 0.5, thick * 0.5
    # four faces, each with its own vertices (hard edges): top, side +, bottom, side -
    faces = [(up, side, hw, ht, (u0, u1)), (side, -up, ht, hw, (u1, u1 + 0.05)),
             (-up, -side, hw, ht, (u1, u0)), (-side, up, ht, hw, (u0 - 0.05, u0))]
    for nrm, ax, half, off, (ua, ub) in faces:
        A = path + nrm * off - ax * half
        B = path + nrm * off + ax * half
        P = np.empty((k * 2, 3)); P[0::2] = A; P[1::2] = B
        N = np.repeat(nrm, 2, axis=0)
        UV = np.empty((k * 2, 2)); UV[0::2, 0] = ua; UV[1::2, 0] = ub; UV[0::2, 1] = s; UV[1::2, 1] = s
        T = np.column_stack([np.repeat(ax, 2, axis=0), np.ones(k * 2)])
        F = []
        for i in range(k - 1):
            a = i * 2
            F += [(a, a + 1, a + 3), (a, a + 3, a + 2)]
        part.add(P, N, UV, T, F)
    if not closed:
        for end, sg in ((0, -1), (k - 1, 1)):
            c = path[end]; n_ = tg[end] * sg
            P = [c + up[end] * ht - side[end] * hw, c + up[end] * ht + side[end] * hw,
                 c - up[end] * ht + side[end] * hw, c - up[end] * ht - side[end] * hw]
            F = [(0, 1, 2), (0, 2, 3)] if sg > 0 else [(0, 2, 1), (0, 3, 2)]
            part.add(P, [n_] * 4, [(u0, 0), (u1, 0), (u1, 0.02), (u0, 0.02)], [np.append(side[end], 1)] * 4, F)


def disc(part, c, n, r, h, segs=16, dome=0.3, tdir=None):
    """Button: a short cylinder with a slightly domed face; the face's uv maps the whole texture."""
    n = _nz(np.asarray(n, np.float64)); c = np.asarray(c, np.float64)
    t = _nz(np.cross(n, tdir if tdir is not None else ([0, 1, 0] if abs(n[1]) < 0.9 else [1, 0, 0])))
    b = np.cross(n, t)
    ang = np.linspace(0, 2 * math.pi, segs, endpoint=False)
    ring = np.cos(ang)[:, None] * t + np.sin(ang)[:, None] * b
    # face: centre + ring
    top = c + n * h
    P = [top + n * h * dome] + [top + ring[i] * r for i in range(segs)]
    UV = [(0.5, 0.5)] + [(0.5 + 0.5 * math.cos(a), 0.5 + 0.5 * math.sin(a)) for a in ang]
    N = [n] + [_nz(n + ring[i] * dome) for i in range(segs)]
    F = [(0, 1 + (i + 1) % segs, 1 + i) for i in range(segs)]
    part.add(P, N, UV, [np.append(t, 1)] * (segs + 1), F)
    # rim
    P = [c + ring[i] * r for i in range(segs)] + [top + ring[i] * r for i in range(segs)]
    N = [ring[i] for i in range(segs)] * 2
    UV = [(i / segs, 0.95) for i in range(segs)] + [(i / segs, 1.0) for i in range(segs)]
    F = []
    for i in range(segs):
        j = (i + 1) % segs
        F += [(i, segs + j, j), (i, segs + i, segs + j)]
    part.add(P, N, UV, [np.append(t, 1)] * (2 * segs), F)


def frame(part, c, n, t, w, h, bar, thick):
    """Rectangular buckle frame: a square-section bar round a w x h rectangle."""
    n = _nz(np.asarray(n, np.float64)); t = _nz(np.asarray(t, np.float64)); b = np.cross(n, t); c = np.asarray(c, np.float64)
    corners = [c + t * sx * w / 2 + b * sy * h / 2 for sx, sy in ((-1, -1), (1, -1), (1, 1), (-1, 1))]
    for i in range(4):
        p0, p1 = corners[i], corners[(i + 1) % 4]
        d = _nz(p1 - p0)
        path = np.array([p0 - d * bar / 2, p1 + d * bar / 2])
        loft(part, path, np.array([n, n]), bar, thick, v_scale=20)
    # centre prong bar across the middle
    loft(part, np.array([c - b * h / 2, c + b * h / 2]), np.array([n, n]), bar * 0.6, thick * 0.8, v_scale=20)


# ------------------------------------------------------------------ surfaces
class Surface:
    """A garment's triangles in game space, for fitting gear onto it."""
    def __init__(self, P, F):
        self.P = np.asarray(P, np.float64)
        self.bvh = BVHTree.FromPolygons([Vector(p) for p in self.P], [tuple(int(i) for i in f) for f in F])

    def hit(self, origin, direction, dist=1.0):
        loc, nor, _, _ = self.bvh.ray_cast(Vector(origin), Vector(direction), dist)
        if loc is None:
            return None, None
        nor = np.array(nor)
        if np.dot(nor, direction) > 0:
            nor = -nor
        return np.array(loc), nor


def _smooth(path, it=3):
    p = np.array(path, np.float64)
    for _ in range(it):
        p[1:-1] = 0.25 * p[:-2] + 0.5 * p[1:-1] + 0.25 * p[2:]
    return p


# ------------------------------------------------------------------ maps
def _noise(rng, h, w, r):
    a = rng.random((h, w)).astype(np.float32)
    for _ in range(r):
        a = 0.25 * (np.roll(a, 1, 0) + np.roll(a, -1, 0) + np.roll(a, 1, 1) + np.roll(a, -1, 1))
    return (a - a.min()) / max(a.max() - a.min(), 1e-6)


def _normal_from_height(hgt, strength):
    gy, gx = np.gradient(hgt)
    nx, ny = -gx * strength, gy * strength
    nz = np.ones_like(nx)
    l = np.sqrt(nx * nx + ny * ny + nz * nz)
    out = np.zeros(hgt.shape + (4,), np.float32)
    out[..., 0] = nx / l * 0.5 + 0.5; out[..., 1] = ny / l * 0.5 + 0.5; out[..., 2] = nz / l * 0.5 + 0.5; out[..., 3] = 1
    return out


def webbing_maps(base=(0.46, 0.34, 0.21), stripe=(0.20, 0.10, 0.07), res=256, seed=3):
    """Woven braces webbing: twill ribs along the strap, two pinstripes, stitched edges; worn paler at the edges."""
    rng = np.random.default_rng(seed)
    v, u = np.mgrid[0:res, 0:res].astype(np.float32) / res
    rib = 0.5 + 0.5 * np.sin((u * 46 + v * 46) * 2 * math.pi)                 # diagonal twill
    weft = 0.5 + 0.5 * np.sin(v * 160 * 2 * math.pi)
    stripe_m = (np.abs(u - 0.33) < 0.02) | (np.abs(u - 0.67) < 0.02)
    stitch = ((np.abs(u - 0.07) < 0.012) | (np.abs(u - 0.93) < 0.012)) & (np.sin(v * 70 * 2 * math.pi) > -0.2)
    n = _noise(rng, res, res, 3)
    col = np.array(base, np.float32)[None, None] * (0.85 + 0.2 * rib[..., None]) * (0.9 + 0.2 * n[..., None])
    col = np.where(stripe_m[..., None], np.array(stripe, np.float32) * (0.9 + 0.15 * rib[..., None]), col)
    col = np.where(stitch[..., None], np.array([0.62, 0.55, 0.42], np.float32), col)
    edge = np.clip(1 - np.minimum(u, 1 - u) / 0.05, 0, 1)
    col = col * (1 - 0.3 * edge[..., None]) + 0.08 * edge[..., None]
    hgt = rib * 0.5 + weft * 0.3 + stitch * 0.6 - edge * 0.4
    alb = np.dstack([np.clip(col, 0, 1), np.ones((res, res), np.float32)])
    return alb, _normal_from_height(hgt, 1.5)


def leather_maps(base=(0.20, 0.12, 0.07), res=256, seed=5):
    rng = np.random.default_rng(seed)
    v, u = np.mgrid[0:res, 0:res].astype(np.float32) / res
    g1, g2 = _noise(rng, res, res, 1), _noise(rng, res, res, 6)
    grain = np.clip((g1 - 0.5) * 2.0, -1, 1)
    edge = np.clip(1 - np.minimum(np.minimum(u, 1 - u), 0.2) / 0.08, 0, 1)
    stitch = ((np.abs(u - 0.12) < 0.015) | (np.abs(u - 0.88) < 0.015)) & (np.sin(v * 40 * 2 * math.pi) > 0)
    col = np.array(base, np.float32)[None, None] * (0.8 + 0.35 * g2[..., None]) * (0.95 + 0.08 * grain[..., None])
    col = col + 0.12 * edge[..., None] * np.array([0.9, 0.7, 0.5])                 # rubbed pale at the edges
    col = np.where(stitch[..., None], np.array([0.5, 0.42, 0.3], np.float32), col)
    hgt = grain * 0.3 + g2 * 0.6 + stitch * 0.5
    return np.dstack([np.clip(col, 0, 1), np.ones((res, res), np.float32)]), _normal_from_height(hgt, 2.0)


def horn_button_maps(res=128, seed=7):
    """Horn button: mottled brown, a raised rim, four thread holes with thread crossing them."""
    rng = np.random.default_rng(seed)
    v, u = np.mgrid[0:res, 0:res].astype(np.float32) / res
    x, y = u * 2 - 1, v * 2 - 1
    r = np.sqrt(x * x + y * y)
    mot = _noise(rng, res, res, 4)
    col = np.array([0.20, 0.13, 0.08])[None, None] * (0.7 + 0.6 * mot[..., None])
    hgt = np.clip(1 - np.abs(r - 0.82) / 0.1, 0, 1) * 0.8 - np.clip(0.7 - r, 0, 1) * 0.3
    holes = np.zeros_like(r)
    for hx, hy in ((-0.22, -0.22), (0.22, -0.22), (0.22, 0.22), (-0.22, 0.22)):
        holes = np.maximum(holes, np.clip(1 - np.sqrt((x - hx) ** 2 + (y - hy) ** 2) / 0.1, 0, 1))
    thread = ((np.abs(x - y) < 0.06) | (np.abs(x + y) < 0.06)) & (np.abs(x) < 0.26) & (np.abs(y) < 0.26)
    col = col * (1 - 0.8 * (holes > 0.3)[..., None])
    col = np.where(thread[..., None], np.array([0.55, 0.5, 0.42]), col)
    hgt = hgt - holes * 0.8 + thread * 0.5
    return np.dstack([np.clip(col, 0, 1).astype(np.float32), np.ones((res, res), np.float32)]), _normal_from_height(hgt, 3.0)


def metal_maps(base=(0.42, 0.40, 0.37), res=64, seed=9):
    rng = np.random.default_rng(seed)
    n = _noise(rng, res, res, 2)
    col = np.array(base, np.float32)[None, None] * (0.75 + 0.4 * n[..., None])
    return np.dstack([col, np.ones((res, res), np.float32)]), None


# ------------------------------------------------------------------ the gear
def braces(parts, shirt, trousers, bones, rng):
    """Two webbing straps up the front, over the shoulders, crossed at the back; tabs and buttons at the waistband."""
    web, tab, metal = parts["web"], parts["tab"], parts["metal"]
    tp = trousers.P
    front = tp[(np.abs(tp[:, 0]) < 0.06) & (tp[:, 2] > np.median(tp[:, 2]))]
    waist = float(np.percentile(front[:, 1], 98)) - 0.015 if len(front) else bones["pelvis"][1] + 0.06
    neck = bones["neck_01"]
    sh = 0.5 * (bones["clavicle_l"] + bones["clavicle_r"])
    zc = float(sh[2]) - 0.01
    yc = float(sh[1]) - 0.06
    gap = 0.0035
    for s in (-1.0, 1.0):
        path, ups = [], []
        xw, xs = s * 0.095, s * 0.088                          # at the waistband, over the shoulder
        # up the front: horizontal rays from in front
        for y in np.linspace(waist + 0.01, yc, 14):
            f = (y - waist) / max(yc - waist, 1e-3)
            x = xw + (xs - xw) * f
            p, nn = shirt.hit((x, y, 0.6), np.array([0, 0, -1.0]))
            if p is not None:
                path.append(p + nn * gap); ups.append(nn)
        # over the shoulder: rays in toward a centre in the shoulder
        for th in np.linspace(0.15, math.pi - 0.15, 14):
            d = np.array([0.0, math.sin(th), math.cos(th)])
            o = np.array([xs, yc, zc]) + d * 0.5
            p, nn = shirt.hit(o, -d)
            if p is not None:
                path.append(p + nn * gap); ups.append(nn)
        # down the back, crossing to the far side
        xb = -s * 0.075
        for y in np.linspace(yc, waist + 0.01, 16):
            f = (yc - y) / max(yc - waist, 1e-3)
            x = xs + (xb - xs) * f
            p, nn = shirt.hit((x, y, -0.6), np.array([0, 0, 1.0]))
            if p is not None:
                path.append(p + nn * (gap + (0.002 if s > 0 else 0.0))); ups.append(nn)   # one strap over the other
        if len(path) < 10:
            continue
        path = np.array(path); ups = np.array(ups)
        # resample evenly and smooth
        L = np.concatenate([[0], np.cumsum(np.linalg.norm(np.diff(path, axis=0), axis=1))])
        q = np.linspace(0, L[-1], max(12, int(L[-1] / 0.012)))
        path = np.column_stack([np.interp(q, L, path[:, i]) for i in range(3)])
        ups = _nz(np.column_stack([np.interp(q, L, ups[:, i]) for i in range(3)]))
        path, ups = _smooth(path, 4), _nz(_smooth(ups, 4))
        loft(web, path, ups, 0.032, 0.0022, v_scale=8)
        # metal adjuster on the chest, a slide buckle a third of the way up
        i = int(len(path) * 0.17)
        tg = _nz(path[i + 1] - path[i - 1])
        frame(metal, path[i] + ups[i] * 0.002, ups[i], np.cross(ups[i], tg), 0.038, 0.022, 0.0035, 0.0025)
        # leather button tabs at both ends: a forked tab at the front, a single at the back
        for end, dirn in ((0, 1), (len(path) - 1, -1)):
            j = end + dirn * 3
            tg = _nz(path[j] - path[end]) * dirn * dirn
            seg = np.array([path[end] - tg * 0.045 * dirn, path[end] + tg * 0.012 * dirn]) if end == 0 else \
                np.array([path[end] + _nz(path[end] - path[end - 3]) * 0.045, path[end] - _nz(path[end] - path[end - 3]) * 0.012])
            up2 = np.array([ups[end], ups[end]])
            loft(tab, seg, up2, 0.026, 0.003, v_scale=10)
            # the trouser button the tab hangs on
            bp = seg[0] + ups[end] * 0.0
            hp, hn = trousers.hit(bp + ups[end] * 0.3, -ups[end])
            if hp is not None:
                disc(metal, hp + hn * 0.001, hn, 0.0075, 0.0025, segs=14)


def shirt_buttons(parts, shirt, bones, waist_y):
    """A horn button on each cuff (the shirts carry their own down the placket)."""
    btn = parts["button"]
    for side in ("l", "r"):
        h = bones.get("hand_" + side)
        la = bones.get("lowerarm_" + side)
        if h is None or la is None:
            continue
        c = h + (la - h) * 0.22
        out = np.array([np.sign(c[0]), 0, 0.0])
        o = c + out * 0.3
        p, nn = shirt.hit(o, -out)
        if p is not None:
            disc(btn, p + nn * 0.0012, nn, 0.0052, 0.0016, segs=12)


def spurs(parts, boots, bones):
    """Spur on each boot heel: a band round the heel, the shank and a star rowel behind, a leather strap over the instep."""
    metal, tab = parts["metal_spur"], parts["tab"]
    for side in ("l", "r"):
        foot = bones.get("foot_" + side)
        ball = bones.get("ball_" + side)
        if foot is None or ball is None:
            continue
        fwd = _nz(np.array([ball[0] - foot[0], 0, ball[2] - foot[2]]))
        lat = np.cross(np.array([0, 1.0, 0]), fwd)
        y = float(foot[1]) - 0.035
        c = np.array([foot[0], y, foot[2]])
        # heel band: rays in toward the ankle, round the back half of the boot
        band, ups = [], []
        for a in np.linspace(-1.45, 1.45, 15):
            d = -fwd * math.cos(a) + lat * math.sin(a)
            p, nn = boots.hit(c + d * 0.3 + fwd * 0.02, -d)
            if p is not None:
                band.append(p + nn * 0.0025); ups.append(nn)
        if len(band) < 6:
            continue
        band, ups = _smooth(np.array(band), 2), _nz(np.array(ups))
        # turned on edge: the band's flat faces the boot
        loft(metal, band, ups, 0.0045, 0.009, v_scale=20)
        back = band[len(band) // 2]; bn = ups[len(band) // 2]
        shank_end = back + bn * 0.045 + np.array([0, -0.006, 0])
        loft(metal, np.array([back, shank_end]), np.array([[0, 1.0, 0]] * 2), 0.006, 0.006, v_scale=20)
        # rowel: a thin star turning on the shank's end, upright in the boot's plane
        n_ = lat; t_ = bn
        b_ = np.cross(n_, t_)
        pts = 12
        P, N, UV, T, F = [shank_end], [n_], [(0.5, 0.5)], [np.append(t_, 1)], []
        for k in range(pts * 2):
            a = math.pi * k / pts
            r = 0.016 if k % 2 == 0 else 0.006
            P.append(shank_end + (t_ * math.cos(a) + b_ * math.sin(a)) * r)
            N.append(n_); UV.append((0.5 + 0.5 * math.cos(a), 0.5 + 0.5 * math.sin(a))); T.append(np.append(t_, 1))
        for k in range(pts * 2):
            F.append((0, 1 + k, 1 + (k + 1) % (pts * 2)))
        metal.add(P, [-n_] * len(P), UV, T, F)
        metal.add(P, N, UV, T, [(a, c_, b) for a, b, c_ in F])   # both faces
        # leather strap from the band's ends over the instep
        ends = (band[0], band[-1])
        strap, sups = [], []
        for a in np.linspace(0, math.pi, 11):
            q = 0.5 * (ends[0] + ends[1]) + fwd * 0.015
            d = _nz(lat * math.cos(a) + np.array([0, 1.0, 0]) * math.sin(a))
            p, nn = boots.hit(q + d * 0.3, -d)
            if p is not None:
                strap.append(p + nn * 0.002); sups.append(nn)
        if len(strap) > 4:
            loft(tab, _smooth(np.array(strap), 2), _nz(np.array(sups)), 0.014, 0.003, v_scale=10)


def build(surfaces, bones, waist_y, seed=11, want=("braces", "spurs")):
    """surfaces: dict name -> Surface ('shirt', 'trousers', 'boots'). Returns {key: (Part, maps, kind, rough)}."""
    rng = np.random.default_rng(seed)
    parts = {k: Part(k, on) for k, on in (("web", "shirt"), ("tab", "trousers"), ("metal", "shirt"),
                                           ("button", "shirt"), ("metal_spur", "boots"))}
    if "shirt" in surfaces and "trousers" in surfaces and "braces" in want:
        braces(parts, surfaces["shirt"], surfaces["trousers"], bones, rng)
    if "shirt" in surfaces:
        shirt_buttons(parts, surfaces["shirt"], bones, waist_y)
    if "boots" in surfaces and "spurs" in want:
        sp = Part("tab_boot", "boots"); parts["tab_boot"] = sp
        spurs({"metal_spur": parts["metal_spur"], "tab": sp}, surfaces["boots"], bones)
    maps = {"web": webbing_maps(), "tab": leather_maps(), "tab_boot": leather_maps(base=(0.13, 0.08, 0.05), seed=6),
            "metal": metal_maps(), "metal_spur": metal_maps(base=(0.36, 0.34, 0.32), seed=10), "button": horn_button_maps()}
    kinds = {"web": (3, 0.85), "tab": (4, 0.55), "tab_boot": (4, 0.55), "metal": (7, 0.4), "metal_spur": (7, 0.45), "button": (5, 0.35)}
    out = {}
    for k, p in parts.items():
        if p.P:
            out[k] = (p, maps[k], kinds[k][0], kinds[k][1])
    return out
