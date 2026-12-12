# Grows individual hair strands over a MakeHuman hair cap (game space: +Y up, +Z forward).
# The cap mesh and its alpha say where the hair is; each hair is a polyline that leaves the scalp at a slant, follows
# the head's curve combed out from a crown whorl (front swept off a side part, sides and back falling down and back),
# gathers into clumps toward its tip and sits at its own depth in the hair's volume, so the hair has layers.
# The game builds each polyline into a camera-facing ribbon (src/Skinned.cpp, shaders/skin.hlsl).
import numpy as np
from mathutils import Vector
from mathutils.kdtree import KDTree


def _sample_alpha(alpha, uv):
    h, w = alpha.shape
    x = np.clip((uv[:, 0] % 1.0 * w).astype(int), 0, w - 1)
    y = np.clip(((1 - uv[:, 1] % 1.0) * h).astype(int), 0, h - 1)
    return alpha[y, x]


def _nz(v):
    return v / np.maximum(np.linalg.norm(v, axis=-1, keepdims=True), 1e-12)


def _proj(d, n):
    d = d - n * (d * n).sum(1, keepdims=True)
    return d / np.maximum(np.linalg.norm(d, axis=1, keepdims=True), 1e-8)


def grow_hair(cap_v, cap_t, cap_uv, cap_alpha, bvh, count=40000, points=6, seed=7, top_len=(0.045, 0.065),
              side_len=(0.014, 0.026), part_x=0.022, volume=0.0065, clump=0.62, kink=0.0, lift=(25, 50)):
    """cap_v (V,3) cap vertices, cap_t (T,3) triangles, cap_uv (T,3,2) corner uvs, cap_alpha (h,w) coverage,
    bvh: BVHTree of the cap. Returns points (N,P,3), root normals (N,3), per-hair random (N,)."""
    rng = np.random.default_rng(seed)
    V = np.asarray(cap_v, dtype=np.float64)
    T = np.asarray(cap_t, dtype=np.int64)
    UVt = np.asarray(cap_uv, dtype=np.float64)
    a, b, c = V[T[:, 0]], V[T[:, 1]], V[T[:, 2]]
    fn = np.cross(b - a, c - a)
    area = np.linalg.norm(fn, axis=1) * 0.5
    fn /= np.maximum(np.linalg.norm(fn, axis=1, keepdims=True), 1e-12)
    centre = V.mean(0) - np.array([0, 0.03, 0])
    outward = (((a + b + c) / 3 - centre) * fn).sum(1) < 0
    fn[outward] *= -1
    alpha_c = _sample_alpha(cap_alpha, UVt.mean(1)) if cap_alpha is not None else np.ones(len(T))
    w = area * np.clip(alpha_c, 0.05, 1)
    w /= w.sum()
    # roots: area x coverage, then thinned by the coverage at the exact point (hairline and nape fade out)
    n_try = int(count * 1.8)
    ti = rng.choice(len(T), size=n_try, p=w)
    r1, r2 = rng.random(n_try), rng.random(n_try)
    s1 = np.sqrt(r1)
    bw = np.column_stack([1 - s1, s1 * (1 - r2), s1 * r2])
    P0 = bw[:, :1] * a[ti] + bw[:, 1:2] * b[ti] + bw[:, 2:] * c[ti]
    uv = (bw[:, :, None] * UVt[ti]).sum(1)
    al = _sample_alpha(cap_alpha, uv) if cap_alpha is not None else np.ones(n_try)
    keep = rng.random(n_try) < np.clip(al, 0, 1) ** 1.8                          # thins out over the hairline's soft edge
    P0, ti, al = P0[keep][:count], ti[keep][:count], al[keep][:count]
    N0 = fn[ti]
    n = len(P0)

    # comb direction: out from a crown whorl at the top of the back of the head
    top = V[:, 1].max()
    cz = 0.5 * (V[:, 2].min() + V[:, 2].max())
    zr = V[:, 2].max() - V[:, 2].min()
    whorl = np.array([0.012, top - 0.025, cz - 0.22 * zr])
    # combed back off the forehead and over the top; out from the whorl behind it; down the back
    d_rad = _proj(P0 - whorl, N0)
    near = np.exp(-np.sum((P0 - whorl) ** 2, 1) / 0.018 ** 2)
    d_rad = _proj(d_rad + np.cross(N0, d_rad) * (0.7 * near[:, None]), N0)       # spirals round the whorl
    d_back = _proj(np.column_stack([0.3 * np.sign(P0[:, 0]) * np.abs(N0[:, 0]), -0.15 * np.ones(len(P0)), -np.ones(len(P0))]), N0)
    behind = np.clip((whorl[2] - P0[:, 2]) / 0.035 + 0.3, 0, 1)
    d = _proj(d_back * (1 - behind[:, None]) + d_rad * behind[:, None], N0)
    front = np.clip((P0[:, 2] - (cz + 0.05 * zr)) / (0.25 * zr), 0, 1) ** 1.5
    # sides and back fall down
    hang = np.clip(1 - N0[:, 1] * 1.4, 0, 1) * np.clip(1 - front * 3, 0, 1)      # not at the hairline: that is combed back
    d = _proj(d + np.array([0, -1.0, 0]) * (0.8 * hang)[:, None], N0)

    # lengths: long on top, cropped at the sides and nape, short where the cap's coverage thins
    topness = np.clip((N0[:, 1] - 0.35) / 0.4, 0, 1)
    L = (rng.uniform(*side_len, n) * (1 - topness) + rng.uniform(*top_len, n) * topness) * (0.55 + 0.45 * np.clip(al, 0, 1))
    L *= rng.lognormal(0, 0.12, n)

    # clumps: every hair follows the nearest clump's guide toward its tip
    kd = KDTree(n)
    gi = rng.choice(n, size=max(1, n // 14), replace=False)
    for k, i in enumerate(gi):
        kd.insert(Vector(P0[i]), k)
    kd.balance()
    guide = np.array([gi[kd.find(Vector(p))[1]] for p in P0])
    # each clump gets its own slight turn of direction; its hairs share it
    turn = rng.normal(0, 0.35, n)
    d = _proj(d + np.cross(N0, d) * turn[guide][:, None], N0)
    layer = rng.random(n) ** 0.7                                                   # depth in the hair's volume

    pts = np.zeros((n, points, 3))
    pts[:, 0] = P0 - N0 * 0.0012                                                   # rooted just inside the cap
    seg = L / (points - 1)
    lift0 = np.radians(rng.uniform(*lift, n) + 20 * front)
    curl = rng.normal(0, 1, n) * kink                                             # coiled and kinked hair                       # a little lift off the forehead
    cur_d, cur_n = d.copy(), N0.copy()
    for k in range(1, points):
        f = (k - 1) / (points - 2)
        lift = lift0 * (1 - f) ** 1.6 - np.radians(8) * f
        if kink > 0:
            cur_d = _proj(cur_d + np.cross(cur_n, cur_d) * (curl * 0.8)[:, None], cur_n)
        step = cur_d * np.cos(lift)[:, None] + cur_n * np.sin(lift)[:, None]
        p = pts[:, k - 1] + step * seg[:, None]
        # follow the head: re-project onto the cap's tangent plane here, and keep within this hair's layer
        nn = np.empty_like(p); hh = np.empty(n)
        for i in range(n):
            loc, nor, _, dist = bvh.find_nearest(Vector(p[i]), 0.08)
            if loc is None:
                nn[i] = cur_n[i]; hh[i] = 0.0; continue
            nv = np.array(nor)
            if np.dot(nv, cur_n[i]) < 0:
                nv = -nv
            nn[i] = nv
            hh[i] = np.dot(p[i] - np.array(loc), nv)
        lo = 0.0006 + 0.25 * volume * layer
        hi = 0.0015 + volume * layer * (0.4 + 0.6 * topness)
        tgt = np.clip(hh, lo, hi)
        p = p + nn * (tgt - hh)[:, None]
        pts[:, k] = p
        cur_n = nn
        cur_d = _proj(cur_d + np.array([0, -1.0, 0]) * (0.15 * hang * f)[:, None], nn)
    # clumping toward the guide's shape, strongest at the tips
    rel = pts - pts[:, :1]
    tt = (np.arange(points) / (points - 1)) ** 1.3
    pts += (rel[guide] - rel) * (clump * tt)[None, :, None]
    # a little frizz across the hair, more toward the tip
    fr = rng.normal(0, 1, (n, points, 3)) * (0.0004 * tt)[None, :, None]
    fr[:, 0] = 0
    pts += fr
    rnd = rng.random(n)
    return pts.astype(np.float32), N0.astype(np.float32), rnd.astype(np.float32)


def strand_texture(h=64, w=64):
    """Ribbon map: rgb a root-to-tip ramp (darker roots, lighter tips), alpha the hair's round cross profile."""
    v = np.linspace(0, 1, h)[:, None]
    u = (np.arange(w) + 0.5) / w
    prof = np.clip(1 - np.abs(u * 2 - 1) ** 2, 0, 1)[None, :]
    lum = 0.62 + 0.38 * v ** 0.8
    img = np.zeros((h, w, 4), dtype=np.float32)
    img[..., 0] = lum; img[..., 1] = lum; img[..., 2] = lum
    img[..., 3] = np.broadcast_to(prof, (h, w))
    return img


def grow_beard(skin_v, skin_n, skin_t, skin_uv, mask, bvh, count=26000, points=5, seed=9, length=(0.008, 0.015),
               chin_len=0.022, clump=0.45):
    """Beard hairs over the face: roots where the facial-hair mask is (skin_uv per vertex, mask (h,w)), growing down
    the face and off the chin, a moustache down and out over the lip; coarse, slightly curled, standing off the skin.
    Returns points (N,P,3), root normals (N,3), per-hair random (N,), root triangle (N,) (for the skin weights)."""
    rng = np.random.default_rng(seed)
    V = np.asarray(skin_v, np.float64); Nv = np.asarray(skin_n, np.float64); T = np.asarray(skin_t, np.int64)
    UV = np.asarray(skin_uv, np.float64)
    a, b, c = V[T[:, 0]], V[T[:, 1]], V[T[:, 2]]
    area = np.linalg.norm(np.cross(b - a, c - a), axis=1) * 0.5
    mc = _sample_alpha(mask, UV[T].mean(1))
    w = area * np.clip(mc, 0.02, 1)
    w /= w.sum()
    n_try = int(count * 2.2)
    ti = rng.choice(len(T), size=n_try, p=w)
    r1, r2 = rng.random(n_try), rng.random(n_try)
    s1 = np.sqrt(r1)
    bw = np.column_stack([1 - s1, s1 * (1 - r2), s1 * r2])
    P0 = (bw[:, :, None] * V[T[ti]]).sum(1)
    N0 = _nz((bw[:, :, None] * Nv[T[ti]]).sum(1))
    uv = (bw[:, :, None] * UV[T[ti]]).sum(1)
    m = _sample_alpha(mask, uv)
    keep = rng.random(n_try) < np.clip(m * 1.2, 0, 1) ** 1.3
    P0, N0, ti, m = P0[keep][:count], N0[keep][:count], ti[keep][:count], m[keep][:count]
    n = len(P0)
    # the face's frame: mouth height and chin from the beard's own extent
    ymin, ymax = P0[:, 1].min(), P0[:, 1].max()
    zf = P0[:, 2].max()
    mouth_y = ymin + 0.62 * (ymax - ymin)
    under = np.clip(-N0[:, 1] * 1.6, 0, 1)                                     # under the jaw: grows toward the neck
    mous = np.exp(-((P0[:, 1] - (mouth_y + 0.012)) / 0.008) ** 2) * np.clip((P0[:, 2] - (zf - 0.03)) / 0.02, 0, 1)
    down = np.array([0, -1.0, 0])
    d = _proj(np.tile(down, (n, 1)) + np.array([0, 0, 0.35]) * (1 - under)[:, None]
              + np.column_stack([np.sign(P0[:, 0]) * 0.6 * mous, np.zeros(n), np.zeros(n)]), N0)
    d = _proj(d + np.array([0, 0, -1.0]) * under[:, None], N0)
    chin = np.exp(-((P0[:, 1] - ymin) / 0.025) ** 2) * np.exp(-(P0[:, 0] / 0.03) ** 2)
    L = rng.uniform(*length, n) * (0.5 + 0.5 * np.clip(m * 1.3, 0, 1)) + chin * (chin_len - length[1]) * rng.random(n)
    L *= np.where(mous > 0.3, 0.7, 1.0)
    kd = KDTree(n)
    gi = rng.choice(n, size=max(1, n // 10), replace=False)
    for k, i in enumerate(gi):
        kd.insert(Vector(P0[i]), k)
    kd.balance()
    guide = np.array([gi[kd.find(Vector(p))[1]] for p in P0])
    d = _proj(d + np.cross(N0, d) * rng.normal(0, 0.45, n)[guide][:, None], N0)
    pts = np.zeros((n, points, 3))
    pts[:, 0] = P0 - N0 * 0.0006
    seg = L / (points - 1)
    lift0 = np.radians(rng.uniform(18, 40, n))
    curl = rng.normal(0, 0.55, n)                                               # coarse beard hair kinks
    cur_d, cur_n = d.copy(), N0.copy()
    for k in range(1, points):
        f = (k - 1) / (points - 2)
        lift = lift0 * (1 - 0.9 * f) - np.radians(6) * f                       # lies back toward the skin
        cur_d = _proj(cur_d + np.cross(cur_n, cur_d) * (curl * 0.35)[:, None], cur_n)
        step = cur_d * np.cos(lift)[:, None] + cur_n * np.sin(lift)[:, None]
        p = pts[:, k - 1] + step * seg[:, None]
        nn = np.empty_like(p); hh = np.empty(n)
        for i in range(n):
            loc, nor, _, _ = bvh.find_nearest(Vector(p[i]), 0.05)
            if loc is None:
                nn[i] = cur_n[i]; hh[i] = 0.003; continue
            nv = np.array(nor)
            if np.dot(nv, cur_n[i]) < 0:
                nv = -nv
            nn[i] = nv; hh[i] = np.dot(p[i] - np.array(loc), nv)
        p = p + nn * (np.maximum(hh, 0.0005) - hh)[:, None]                     # never into the skin
        pts[:, k] = p
        cur_n = nn
    rel = pts - pts[:, :1]
    tt = (np.arange(points) / (points - 1)) ** 1.2
    pts += (rel[guide] - rel) * (clump * tt)[None, :, None]
    fr = rng.normal(0, 1, (n, points, 3)) * (0.0006 * tt)[None, :, None]
    fr[:, 0] = 0
    pts += fr
    return pts.astype(np.float32), N0.astype(np.float32), rng.random(n).astype(np.float32), T[ti]


def grow_brows(card_v, card_t, card_uv, alpha, bvh, count=2600, points=4, seed=13, length=(0.006, 0.011)):
    """Eyebrow hairs over the brow cards: short, lying flat, growing out toward the temple and up at the inner end,
    the top row combed down over the lower. Returns points, root normals, per-hair random."""
    rng = np.random.default_rng(seed)
    V = np.asarray(card_v, np.float64); T = np.asarray(card_t, np.int64); UVt = np.asarray(card_uv, np.float64)
    a, b, c = V[T[:, 0]], V[T[:, 1]], V[T[:, 2]]
    fn = _nz(np.cross(b - a, c - a))
    fn[fn[:, 2] < 0] *= -1                                                    # brows face forward (+z)
    area = np.linalg.norm(np.cross(b - a, c - a), axis=1) * 0.5
    al_c = _sample_alpha(alpha, UVt.mean(1))
    w = area * np.clip(al_c, 0.02, 1); w /= w.sum()
    n_try = count * 3
    ti = rng.choice(len(T), size=n_try, p=w)
    r1, r2 = rng.random(n_try), rng.random(n_try); s1 = np.sqrt(r1)
    bw = np.column_stack([1 - s1, s1 * (1 - r2), s1 * r2])
    P0 = bw[:, :1] * a[ti] + bw[:, 1:2] * b[ti] + bw[:, 2:] * c[ti]
    al = _sample_alpha(alpha, (bw[:, :, None] * UVt[ti]).sum(1))
    keep = rng.random(n_try) < np.clip(al * 1.3, 0, 1) ** 1.5
    P0, N0 = P0[keep][:count], fn[ti][keep][:count]
    n = len(P0)
    side = np.sign(P0[:, 0])
    ax = np.abs(P0[:, 0])
    inner = np.clip(1 - (ax - ax.min()) / max(np.ptp(ax) * 0.3, 1e-4), 0, 1)        # the inner third grows upward
    ymid = np.median(P0[:, 1])
    upper = (P0[:, 1] > ymid).astype(float)
    d = _proj(np.column_stack([side * (1 - 0.7 * inner), 0.9 * inner - 0.25 * upper, np.zeros(n)]), N0)
    d = _proj(d + np.cross(N0, d) * rng.normal(0, 0.25, n)[:, None], N0)
    L = rng.uniform(*length, n) * (0.7 + 0.3 * (1 - inner))
    pts = np.zeros((n, points, 3)); pts[:, 0] = P0 - N0 * 0.0004
    lift = np.radians(rng.uniform(10, 25, n))
    for k in range(1, points):
        f = (k - 1) / max(points - 2, 1)
        ll = lift * (1 - f) - np.radians(5) * f
        p = pts[:, k - 1] + (d * np.cos(ll)[:, None] + N0 * np.sin(ll)[:, None]) * (L / (points - 1))[:, None]
        for i in range(n):
            loc, nor, _, _ = bvh.find_nearest(Vector(p[i]), 0.03)
            if loc is not None:
                nv = np.array(nor)
                if np.dot(nv, N0[i]) < 0:
                    nv = -nv
                h = np.dot(p[i] - np.array(loc), nv)
                p[i] += nv * (np.clip(h, 0.0003, 0.0018) - h)
        pts[:, k] = p
    fr = rng.normal(0, 1, (n, points, 3)) * 0.00015; fr[:, 0] = 0
    pts += fr
    return pts.astype(np.float32), N0.astype(np.float32), rng.random(n).astype(np.float32)
