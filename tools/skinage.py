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
    c += fh * _valley((y - 3.5 * x * x) / 0.0098 * TAU + jitter * 1.3, 7) * lengths(18.0) * (0.55 + 0.45 * age)
    # frown lines between the brows
    for s in (-1, 1):
        d = np.abs(x - s * (0.0062 + 0.08 * np.maximum(y - 0.008, 0)))
        c += 0.85 * np.exp(-(d / 0.0011) ** 2) * _bump(y, 0.004, 0.032) * front * face * (0.4 + 0.6 * age)
    for s in (-1, 1):
        ex = s * 0.032
        # crow's feet: lines fanning out from the outer corner
        cx, cy = ex + s * 0.016, -0.001
        dx, dy = (x - cx) * s, y - cy
        r = np.hypot(dx, dy)
        ang = np.arctan2(dy, np.maximum(dx, 1e-5))
        fan = _bump(r, 0.002, 0.024) * _sm(-0.004, 0.003, dx) * _sm(1.25, 0.9, np.abs(ang)) * face
        c += fan * _valley(ang * 15.0 + jitter * 0.9, 6) * lengths(40.0) * (0.35 + 0.65 * age)
        # the crease under the eye, curving with the lower lid
        d = y - (-0.0135 - 9.0 * (x - ex) ** 2)
        c += 0.7 * np.exp(-(d / 0.0015) ** 2) * _sm(0.021, 0.011, np.abs(x - ex)) * face * (0.3 + 0.7 * age)
        # smile fold, nose wing to mouth corner, bowing out over the cheek
        d, t = _seg(x, y, (s * 0.0175, -0.031), (s * 0.031, -0.073))
        bow = 0.0035 * np.sin(np.clip(t, 0, 1) * np.pi) * s
        d2, t = _seg(x - bow, y, (s * 0.0175, -0.031), (s * 0.031, -0.073))
        c += 1.0 * np.exp(-(d2 / 0.0022) ** 2) * _sm(0.0, 0.12, t) * _sm(1.0, 0.85, t) * face
        # the old carry it on past the mouth toward the chin
        d, t = _seg(x, y, (s * 0.029, -0.078), (s * 0.026, -0.104))
        c += max(age - 0.5, 0) * 1.6 * np.exp(-(d / 0.0018) ** 2) * _sm(1.0, 0.7, t) * face
    # neck rings, front and sides
    neck = _sm(0.25, 0.65, wn) * _sm(-0.3, 0.2, nz)
    c += 0.75 * neck * _valley(F[..., 1] / 0.018 * TAU + 3.0 * (x / 0.05) ** 2 + jitter * 1.4, 6) * lengths(14.0) * (0.3 + 0.7 * age)

    c = np.clip(c, 0, 1.3) * (0.45 + 0.55 * age)
    height = -c * 0.0007
    mult = 1 - c[..., None] * np.array([0.17, 0.21, 0.23], dtype=np.float32)        # folds darker and a touch redder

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
