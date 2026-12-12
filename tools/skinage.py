"""Weathered, lived-in faces for tools/make_humans.py: age lines and sun damage placed from the face's own geometry.

MakeHuman skins are smooth and evenly coloured. A man who has spent his life outdoors carries horizontal lines across
the forehead, frown lines between the brows, crow's feet fanning from the outer eye corners, a crease under each eye,
deep smile folds from the nose to the mouth corners (and for the old, on down to the chin), rings round the neck; and
the sun puts a red-brown flush on the nose, the cheekbones and the ears, and darkens the back of the neck.

Input F (res, res, 8): per skin texel, its position in the eye frame (x across, y up, z forward, metres, origin midway
between the eyeballs), its normal (game space), and the head and neck bone weights.
Output: an rgb multiplier for the albedo and a height field in metres (valleys negative) for the normal map.
"""
import numpy as np
from garments import Noise, fbm, _sm, _bump, TAU


def _valley(phase, sharp=8.0):
    """Thin creases where phase is a multiple of 2*pi."""
    return (0.5 + 0.5 * np.cos(phase)) ** sharp


def _seg(x, y, a, b):
    ax, ay = a; bx, by = b
    dx, dy = bx - ax, by - ay
    t = np.clip(((x - ax) * dx + (y - ay) * dy) / (dx * dx + dy * dy), 0, 1)
    return np.hypot(x - ax - t * dx, y - ay - t * dy), t


def face_detail(F, age, sun, eye_half, seed=7):
    k = eye_half / 0.032                                   # landmarks below are for a 64 mm eye spacing
    x, y, z = F[..., 0] / k, F[..., 1] / k, F[..., 2] / k
    nz, wn = F[..., 5], F[..., 7]
    P3 = F[..., :3]
    N1, N2, N3 = Noise(seed), Noise(seed + 1), Noise(seed + 2)
    lengths = lambda f: np.clip(fbm(N1, P3, f, 2) * 0.9 + 0.55, 0, 1)      # breaks a crease into lengths
    jitter = fbm(N2, P3, 22.0, 2)
    face = _sm(-0.14, -0.11, y) * _sm(0.115, 0.09, np.abs(x)) * _sm(-0.15, -0.12, z)
    front = _sm(0.15, 0.55, nz)
    c = np.zeros(x.shape, dtype=np.float32)                # crease depth, 0..1

    # forehead: four or five long lines, bowed up at the temples
    fh = _bump(y, 0.024, 0.078) * _sm(0.062, 0.036, np.abs(x)) * front * face
    c += fh * _valley((y - 3.5 * x * x) / 0.0098 * TAU + jitter * 1.3, 3.5) * lengths(18.0) * (0.55 + 0.45 * age)
    # frown lines between the brows
    for s in (-1, 1):
        d = np.abs(x - s * (0.0062 + 0.08 * np.maximum(y - 0.008, 0)))
        c += 0.75 * np.exp(-(d / 0.0017) ** 2) * _bump(y, 0.004, 0.032) * front * face * (0.4 + 0.6 * age)
    for s in (-1, 1):
        ex = s * 0.032
        # crow's feet: lines fanning out from the outer corner
        cx, cy = ex + s * 0.016, -0.001
        dx, dy = (x - cx) * s, y - cy
        r = np.hypot(dx, dy)
        ang = np.arctan2(dy, np.maximum(dx, 1e-5))
        fan = _bump(r, 0.003, 0.019) * _sm(-0.004, 0.003, dx) * _sm(1.25, 0.9, np.abs(ang)) * face
        c += 0.7 * fan * _valley(ang * 13.0 + jitter * 0.9, 2.5) * lengths(40.0) * (0.35 + 0.65 * age)
        # the crease under the eye, curving with the lower lid
        d = y - (-0.0135 - 9.0 * (x - ex) ** 2)
        c += 0.6 * np.exp(-(d / 0.0021) ** 2) * _sm(0.021, 0.011, np.abs(x - ex)) * face * (0.3 + 0.7 * age)
        # smile fold, nose wing to mouth corner, bowing out over the cheek
        d, t = _seg(x, y, (s * 0.0175, -0.031), (s * 0.031, -0.073))
        bow = 0.0035 * np.sin(np.clip(t, 0, 1) * np.pi) * s
        d2, t = _seg(x - bow, y, (s * 0.0175, -0.031), (s * 0.031, -0.073))
        c += 0.9 * np.exp(-(d2 / 0.0032) ** 2) * _sm(0.0, 0.12, t) * _sm(1.0, 0.85, t) * face
        # the old carry it on past the mouth toward the chin
        d, t = _seg(x, y, (s * 0.029, -0.078), (s * 0.026, -0.104))
        c += max(age - 0.5, 0) * 1.4 * np.exp(-(d / 0.0026) ** 2) * _sm(1.0, 0.7, t) * face
    # neck rings, front and sides
    neck = _sm(0.25, 0.65, wn) * _sm(-0.3, 0.2, nz)
    c += 0.75 * neck * _valley(F[..., 1] / 0.018 * TAU + 3.0 * (x / 0.05) ** 2 + jitter * 1.4, 3.5) * lengths(14.0) * (0.3 + 0.7 * age)

    c = np.clip(c, 0, 1.3) * (0.45 + 0.55 * age)
    height = -c * 0.0007
    mult = 1 - c[..., None] * np.array([0.08, 0.1, 0.11], dtype=np.float32)          # folds a little darker, redder (mostly relief)

    # sun: a flush across the nose, cheekbones and ears, broken by fine capillaries; tanned, leathery back of the neck
    nose = _sm(0.012, 0.03, z) * _sm(0.02, 0.008, np.abs(x)) * _bump(y, -0.062, 0.002) * face
    cheeks = np.exp(-(((np.abs(x) - 0.043) / 0.017) ** 2 + ((y + 0.026) / 0.014) ** 2)) * face
    ears = _sm(0.058, 0.07, np.abs(x)) * _bump(y, -0.05, 0.03) * _sm(-0.03, -0.06, z) * _sm(-0.16, -0.12, z)
    cap = np.clip(fbm(N3, P3, 120.0, 3) * 0.7 + 0.5, 0, 1)
    red = (nose * 1.0 + cheeks * 0.65 + ears * 0.9) * (0.55 + 0.45 * cap) * sun
    mult = mult * (1 + red[..., None] * np.array([0.05, -0.07, -0.1], dtype=np.float32))
    nape = _sm(0.3, 0.7, wn) * _sm(0.0, -0.45, nz) * sun
    mult = mult * (1 - nape[..., None] * np.array([0.1, 0.14, 0.17], dtype=np.float32))
    return mult.astype(np.float32), height.astype(np.float32)


def _box1(a, r, axis):
    """Box filter of half-width r texels along one axis (wrapping), via cumulative sums."""
    r = max(int(round(r)), 0)
    if r == 0:
        return a
    n = a.shape[axis]
    c = np.cumsum(np.concatenate([np.take(a, range(n - r - 1, n), axis=axis), a, np.take(a, range(0, r), axis=axis)], axis=axis), axis=axis, dtype=np.float64)
    hi = np.take(c, range(2 * r + 1, 2 * r + 1 + n), axis=axis)
    lo = np.take(c, range(0, n), axis=axis)
    return ((hi - lo) / (2 * r + 1)).astype(np.float32)


def _blur_xy(a, rx, ry):
    """~Gaussian blur with separate radii across (columns) and down (rows), for maps stretched unevenly over the face."""
    for _ in range(3):
        a = _box1(a, rx, 1)
        a = _box1(a, ry, 0)
    return a


def _dots(rng, shape, size_m, mu, mv):
    """Random blobs about size_m across, in physical size despite the map's uneven stretch; ~unit variance."""
    f = rng.random(shape, dtype=np.float32)
    f = _blur_xy(f, size_m / mu * 0.5, size_m / mv * 0.5)
    f -= f.mean()
    return f / max(float(f.std()), 1e-6)


def skin_detail(F, cov, age, sun, eye_half, mu, mv, seed=11):
    """High-resolution detail for a head's own texture.
    F: as for face_detail, at the head map's resolution; cov: texel lies on the head; mu, mv: metres per texel across
    and down. Returns (rgb multiplier, height in metres, roughness 0..1)."""
    k = eye_half / 0.032
    x, y, z = F[..., 0] / k, F[..., 1] / k, F[..., 2] / k
    nz, wn = F[..., 5], F[..., 7]
    P3 = F[..., :3]
    rng = np.random.default_rng(seed)
    N1, N2 = Noise(seed + 5), Noise(seed + 6)
    face = _sm(-0.14, -0.11, y) * _sm(0.12, 0.095, np.abs(x)) * _sm(-0.15, -0.12, z)
    front = _sm(0.0, 0.5, nz)
    shape = x.shape

    # pores: fine everywhere, coarser over the nose and inner cheeks
    nose = _sm(0.006, 0.026, z) * _sm(0.022, 0.01, np.abs(x)) * _bump(y, -0.06, 0.004) * face
    inner_cheek = np.exp(-(((np.abs(x) - 0.03) / 0.018) ** 2 + ((y + 0.03) / 0.018) ** 2)) * face
    big = np.clip(nose + inner_cheek * 0.7, 0, 1)
    p_fine = _dots(rng, shape, 0.00045, mu, mv)
    p_big = _dots(rng, shape, 0.0008, mu, mv)
    pores = np.clip((p_fine - 1.6) * 0.8, 0, 1) * (1 - big) + np.clip((p_big - 1.4) * 0.8, 0, 1) * big
    height = -pores * 0.00004
    mult = np.ones(shape + (3,), dtype=np.float32)
    mult *= 1 - pores[..., None] * np.array([0.07, 0.09, 0.09], dtype=np.float32)

    # sun-exposed skin: the upper face, nose, cheeks, ears; less under the brows, jaw and chin
    exposed = face * front * (0.55 + 0.45 * _sm(-0.08, 0.0, y)) + _sm(0.058, 0.07, np.abs(x)) * _bump(y, -0.05, 0.03) * 0.6
    exposed = np.clip(exposed, 0, 1) * sun
    # freckles: small, many, uneven in strength
    fr = _dots(rng, shape, 0.0011, mu, mv)
    freck = np.clip((fr - 1.7) * 1.2, 0, 1) * exposed * (0.5 + 0.5 * np.clip(fbm(N1, P3, 30.0, 2) + 0.5, 0, 1))
    mult *= 1 - freck[..., None] * np.array([0.07, 0.12, 0.16], dtype=np.float32)   # warm brown, faint
    # sun spots: few, larger, faint, more with age
    ss = _dots(rng, shape, 0.0042, mu, mv)
    spots = np.clip((ss - 2.2) * 0.6, 0, 1) * exposed * (0.3 + 0.7 * age)
    mult *= 1 - spots[..., None] * np.array([0.1, 0.15, 0.19], dtype=np.float32)
    # blotchy redness, strongest over the nose and cheeks
    blot = np.clip(fbm(N2, P3, 45.0, 3) * 0.6 + 0.5, 0, 1)
    cheeks = np.exp(-(((np.abs(x) - 0.042) / 0.02) ** 2 + ((y + 0.025) / 0.018) ** 2)) * face
    red = blot * (0.25 * face * front + 0.6 * cheeks + 0.6 * nose) * sun
    mult *= 1 + red[..., None] * np.array([0.05, -0.05, -0.07], dtype=np.float32)
    # under the jaw and chin, out of the sun: paler and cooler
    shade = _sm(-0.075, -0.11, y) * _sm(0.2, -0.3, nz) * _sm(0.0, 0.4, wn + _sm(-0.1, -0.13, y))
    mult *= 1 + shade[..., None] * np.array([0.05, 0.06, 0.07], dtype=np.float32) * sun
    # eye sockets: a little darker and cooler all round, so the eyes sit deep
    rim_d = []
    for s in (-1, 1):
        r2 = np.sqrt((x - s * 0.032) ** 2 + y ** 2)
        sock = _sm(0.03, 0.012, r2) * face
        mult *= 1 - sock[..., None] * np.array([0.08, 0.1, 0.08], dtype=np.float32)
        rim_d.append(np.sqrt((F[..., 0] - s * eye_half) ** 2 + F[..., 1] ** 2 + F[..., 2] ** 2))
    # wet lid margins: where the lids meet the eyeball (skin about one eyeball radius from its centre, in front)
    d_eye = np.minimum(rim_d[0], rim_d[1]) / k
    wet = np.exp(-((d_eye - 0.0128) / 0.0013) ** 2) * _sm(-0.004, 0.004, F[..., 2] / k) * face
    mult *= 1 + wet[..., None] * np.array([0.03, -0.025, -0.02], dtype=np.float32)  # lid rims run a touch pinker

    # roughness: oily forehead centre and nose, drier cheeks, dry stubbled jaw, wet lid rims, pores catch less light
    tzone = np.clip(nose * 1.2 + face * front * _bump(y, 0.02, 0.085) * _sm(0.04, 0.015, np.abs(x)), 0, 1)
    rough = 0.52 - 0.09 * tzone + 0.06 * (1 - face) + 0.08 * _sm(-0.06, -0.09, y) * face
    rough += (np.clip(fbm(N1, P3, 70.0, 2), -1, 1)) * 0.05 + pores * 0.12
    rough = rough * (1 - wet) + 0.14 * wet
    rough = np.clip(rough, 0.12, 0.85)
    m = cov[..., None]
    mult = mult * m + (1 - m)
    return mult.astype(np.float32), (height * cov).astype(np.float32), rough.astype(np.float32)


def hand_detail(HA, mpt=0.0009, seed=21):
    """Hands and forearms (skin atlas space). HA channels: 0 back of the hand, 1 forearm, 2 nail plate, 3 fingertip
    gradient. Raised veins branching over the back of the hand and up the forearm (bluish under weathered skin), and
    fingernails: a paler plate, a whiter free edge with dirt packed under it. Returns colour multiplier, height (m)."""
    rng = np.random.default_rng(seed)
    h, w = HA.shape[:2]
    dors, fore, nail, tip = (HA[..., k] for k in range(4))
    # veins: ridges of a smooth noise ~1 cm across, thinned to a couple of millimetres
    vr = max(2, int(round(0.004 / mpt)))
    n1 = _blur_xy(rng.random((h, w)).astype(np.float32), vr, vr)
    n1 = (n1 - n1.mean()) / max(n1.std(), 1e-6)
    n2 = _blur_xy(rng.random((h, w)).astype(np.float32), vr * 2, vr * 2)
    n2 = (n2 - n2.mean()) / max(n2.std(), 1e-6)
    ridge = np.clip(1 - np.abs(n1 + 0.35 * n2) / 0.22, 0, 1) ** 1.5
    vm = np.clip(dors * 1.2, 0, 1) + 0.6 * np.clip(fore, 0, 1)
    vein = _blur_xy(ridge * np.clip(vm, 0, 1), 1, 1)
    mul = np.ones((h, w, 3), np.float32)
    mul *= 1 - vein[..., None] * np.array([0.10, 0.07, 0.02], np.float32)          # blue-green under the skin
    height = vein * 0.0005
    # nails
    nm = _blur_xy(np.clip(nail * 1.5, 0, 1), 1, 1)
    edge = np.clip((tip - 0.8) / 0.15, 0, 1) * nm
    plate = nm * (1 - edge)
    mul = mul * (1 - plate[..., None]) + plate[..., None] * np.array([1.10, 1.0, 0.98], np.float32)
    mul = mul * (1 - edge[..., None]) + edge[..., None] * np.array([1.28, 1.2, 1.1], np.float32)
    grime = np.clip((tip - 0.93) / 0.05, 0, 1) * nm
    mul *= 1 - grime[..., None] * np.array([0.55, 0.6, 0.65], np.float32)
    height += plate * 0.0003 + edge * 0.0002
    return mul, height
