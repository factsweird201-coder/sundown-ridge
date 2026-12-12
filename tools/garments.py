"""Garment detail authored from the garment's own geometry, for tools/make_humans.py.

The MakeHuman clothing assets carry almost blank textures (a flat grey shirt, flat trousers), and the game dyes them
by luminance, so what a garment needs is luminance and relief: stitched hems and seams, compression folds where the
body bends, bunching at the waist, wrists and ankles, and the wear of a working life on the frontier: sweat at the
armpits, collar and back, grime on cuffs, sun-faded shoulders, worn knees and seat, dust and mud up the legs, scuffed
boot toes.

Everything here is pure numpy over per-texel maps in the garment's uv space:
  P     (res, res, 3)  the texel's position on the body (game space: +x left, +y up, +z forward, metres)
  edge  (res, res)     distance to the garment's open edges (hems, cuffs, collar, front opening)
  seam  (res, res)     distance to sewn seams (uv seams of the asset)
  cov   (res, res)     texel lies on the garment
and the character's joints {bone name: position}.
Outputs: a luminance multiplier (albedo) and a height field in metres (turned into normals by the caller).
"""
import numpy as np

TAU = 2 * np.pi


def _sm(e0, e1, x):
    t = np.clip((x - e0) / (e1 - e0), 0, 1)
    return t * t * (3 - 2 * t)


def _bump(x, lo, hi):
    """1 in the middle of [lo, hi], easing to 0 at both ends."""
    return _sm(lo, lo + (hi - lo) * 0.3, x) * (1 - _sm(hi - (hi - lo) * 0.3, hi, x))


class Noise:
    """Smooth 3-D noise as a sum of randomly oriented sines (cheap, seamless across uv islands)."""
    def __init__(self, seed, n=7):
        r = np.random.default_rng(seed)
        d = r.normal(size=(n, 3))
        self.d = d / np.linalg.norm(d, axis=1, keepdims=True)
        self.ph = r.uniform(0, TAU, n)
        self.f = r.uniform(0.75, 1.3, n)

    def __call__(self, P, freq):
        acc = np.zeros(P.shape[:-1], dtype=np.float32)
        for d, ph, f in zip(self.d, self.ph, self.f):
            acc += np.sin((P @ d) * freq * f * TAU + ph)
        return acc / np.sqrt(len(self.ph))          # ~ unit variance, zero mean


def fbm(noise, P, freq, octaves=4):
    acc, amp, tot = 0.0, 1.0, 0.0
    for o in range(octaves):
        acc = acc + noise(P * (2.03 ** o), freq) * amp
        tot += amp
        amp *= 0.5
    return acc / tot


def limb(P, A, B, fwd=np.array([0.0, 0.0, 1.0])):
    """Coordinates around a limb segment A->B: t along it (metres from A), rho off its axis, theta around it
    (0 = facing forward)."""
    d = B - A
    L = np.linalg.norm(d) + 1e-9
    a = d / L
    r = P - A
    t = r @ a
    rv = r - t[..., None] * a
    rho = np.linalg.norm(rv, axis=-1)
    e1 = fwd - a * (fwd @ a)
    e1 /= np.linalg.norm(e1) + 1e-9
    e2 = np.cross(a, e1)
    theta = np.arctan2(rv @ e2, rv @ e1)
    return t, rho, theta, L


def ridges(x):
    """Soft fabric folds: rounded crests, longer troughs (0..1)."""
    s = 0.5 + 0.5 * np.sin(x)
    return s * s


class Body:
    def __init__(self, joints):
        g = lambda *names: next((np.asarray(joints[n], dtype=np.float32) for n in names if n in joints), None)
        self.pelvis = g("pelvis")
        self.spine = g("spine_03", "spine_02", "spine_01")
        self.neck = g("neck_01", "neck")
        self.head = g("head")
        self.sh = [g("upperarm_l"), g("upperarm_r")]
        self.el = [g("lowerarm_l"), g("lowerarm_r")]
        self.wr = [g("hand_l"), g("hand_r")]
        self.hip = [g("thigh_l"), g("thigh_r")]
        self.kn = [g("calf_l"), g("calf_r")]
        self.an = [g("foot_l"), g("foot_r")]
        self.ok = all(x is not None for x in [self.pelvis, self.spine, self.neck] + self.sh + self.el + self.wr + self.hip + self.kn + self.an)


def detail(gtype, P, edge, seam, cov, joints, seed=1):
    """Returns (lum, height): luminance multiplier and relief (metres) for a garment type:
    'shirt', 'trousers', 'jeans', 'boots', 'coat'."""
    res = P.shape[0]
    B = Body(joints)
    lum = np.ones((res, res), dtype=np.float32)
    h = np.zeros((res, res), dtype=np.float32)
    if not B.ok:
        return lum, h
    N1, N2, N3 = Noise(seed), Noise(seed + 11), Noise(seed + 23)
    y = P[..., 1]
    front = P[..., 2] - B.spine[2]                    # + in front of the body's mid-plane
    mott = fbm(N1, P, 9.0)                            # broad unevenness of the cloth and its wear
    fine = fbm(N2, P, 60.0, 3)
    wavy = fbm(N3, P, 4.5, 2)                         # breaks up fold regularity (slowly, so folds stay long)

    def add_folds(amp, field):
        nonlocal h
        h = h + 1.4 * amp * field                     # (tuned up after seeing them in game: at play distance they vanished)

    # ---- folds where the body bends -------------------------------------------------------------------------------
    if gtype in ("shirt", "coat"):
        for k in (0, 1):
            # elbow: rings around the arm, crowded and deep on the inside of the bend (the front), tilted into a V
            t, rho, th, L = limb(P, B.el[k], B.wr[k])
            near = (rho < 0.09).astype(np.float32)
            inner = 0.3 + 0.7 * np.clip(np.cos(th), 0, 1)
            x = t / 0.024 * TAU + 1.6 * np.abs(np.sin(th)) * np.sign(t + 1e-6) * 2.0 + wavy * 2.5 + mott * 1.2
            depth = 0.55 + 0.45 * np.clip(fbm(N2, P, 18.0, 2) + 0.4, 0, 1)            # some folds deep, some barely there
            add_folds(0.0045 * (1.25 if gtype == "coat" else 1.0), ridges(x) * depth * _bump(t, -0.075, 0.085) * inner * near)
            # wrist: the sleeve bunches above the cuff
            tw = L - t                                            # metres up the forearm from the wrist
            add_folds(0.003, ridges(tw / 0.02 * TAU + wavy * 2.5 + mott * 1.2) * _bump(tw, 0.015, 0.12) * near)
            # armpit drape: folds fanning down and forward from under the arm across the side of the chest
            ap = B.sh[k] + np.array([0.0, -0.07, 0.0], dtype=np.float32)
            d = P - ap
            dist = np.linalg.norm(d, axis=-1)
            phi = np.arctan2(d[..., 2], -d[..., 1])
            side = _sm(0.11, 0.03, np.abs(P[..., 0] - ap[0]))
            below = _sm(0.0, 0.07, ap[1] - P[..., 1])                         # only the fan hanging below the arm
            add_folds(0.0022, ridges(phi * 9.0 + wavy * 2.5 + dist * 40.0) * _bump(dist, 0.06, 0.18) * side * below)
    if gtype == "shirt":
        # blousing over the belt: vertical folds all round the waist
        ang = np.arctan2(P[..., 0] - B.pelvis[0], P[..., 2] - B.pelvis[2])
        add_folds(0.0035, ridges(ang * 15.0 + wavy * 2.5 + fine * 0.4) * _bump(y - B.pelvis[1], -0.06, 0.12))
    if gtype == "coat":
        # a heavy coat hangs in long vertical folds below the waist, and creases across the back at the shoulders
        ang = np.arctan2(P[..., 0] - B.pelvis[0], P[..., 2] - B.pelvis[2])
        below = _sm(B.pelvis[1] + 0.05, B.pelvis[1] - 0.15, y)
        add_folds(0.0045, ridges(ang * 6.0 + wavy * 1.2) * below)
        back = np.clip(-front / 0.08, 0, 1) * _bump(y - B.sh[0][1], -0.2, 0.0)
        add_folds(0.002, ridges((y - B.sh[0][1]) / 0.03 * TAU + wavy * 2.0) * back)
    if gtype in ("trousers", "jeans"):
        for k in (0, 1):
            # knee: horizontal folds behind it (the bend) and softer bagging in front
            t, rho, th, L = limb(P, B.kn[k], B.an[k])
            near = (rho < 0.12).astype(np.float32)
            back = np.clip(-np.cos(th), 0, 1)
            x = t / 0.03 * TAU + 1.4 * np.abs(np.sin(th)) * 2.0 + wavy * 2.0
            add_folds(0.0045, ridges(x) * _bump(t, -0.09, 0.08) * (0.25 + 0.75 * back) * near)
            # stacking above the boot: the hem piles up in irregular rings
            ta = -(t - L)                                          # metres up from the ankle
            add_folds(0.0045, ridges(ta / 0.034 * TAU + wavy * 3.0 + np.sin(th * 2.0) * 1.5) * _bump(ta, 0.02, 0.24) * near)
            # crotch whiskers: lines radiating out over the front of the thigh
            th2, rho2 = limb(P, B.hip[k], B.kn[k])[2], limb(P, B.hip[k], B.kn[k])[1]
            c = (B.hip[0] + B.hip[1]) * 0.5 + np.array([0, -0.08, 0.03], dtype=np.float32)
            d = P - c
            phi = np.arctan2(d[..., 1], np.abs(d[..., 0]) + 1e-4)
            r = np.linalg.norm(d, axis=-1)
            fr = np.clip(np.cos(th2), 0, 1)
            add_folds(0.0028 if gtype == "jeans" else 0.002, ridges(phi * 16.0 + wavy * 1.2) * _bump(r, 0.04, 0.22) * fr)
    if gtype == "boots":
        for k in (0, 1):
            # creases across the front of the ankle where the boot flexes
            d = P - B.an[k]
            ah = d[..., 1]
            fr = np.clip(d[..., 2] / 0.04, 0, 1)
            add_folds(0.0016, ridges(ah / 0.011 * TAU + wavy * 2.5) * _bump(ah, -0.04, 0.05) * fr)
            # the toe box creases across where the foot bends
            toe = B.an[k] + np.array([0, -0.06, 0.12], dtype=np.float32)
            dt = P - toe
            add_folds(0.0012, ridges(dt[..., 2] / 0.01 * TAU + wavy * 2.0) * _bump(dt[..., 2], -0.04, 0.02) * (np.abs(dt[..., 0]) < 0.05))

    # ---- stitched hems and seams --------------------------------------------------------------------------------
    dash = (np.mod((P[..., 0] * 1.0 + P[..., 1] * 1.3 + P[..., 2] * 0.7) * 300.0, 1.0) < 0.6).astype(np.float32)
    hem = edge < 0.012
    lum *= np.where(hem, 0.88, 1.0)                                       # doubled-over hem reads a touch darker
    lum *= 1 + 0.18 * dash * (np.abs(edge - 0.008) < 0.0011)              # its stitch line
    h += 0.0007 * _bump(edge, 0.0, 0.012)                                 # the hem's rolled thickness
    lum *= np.where(seam < 0.0014, 0.7, 1.0)                              # seam line
    lum *= 1 + 0.16 * dash * (np.abs(seam - 0.0045) < 0.001)              # topstitching beside it
    h -= 0.0008 * _sm(0.003, 0.0, seam)                                   # the seam sinks in

    # ---- wear, sweat, fading, grime -------------------------------------------------------------------------------
    blot = lambda centre, r0, r1: _sm(r1, r0, np.linalg.norm(P - centre, axis=-1) + 0.025 * mott)
    if gtype in ("shirt", "coat"):
        for k in (0, 1):
            ap = B.sh[k] + np.array([0, -0.085, -0.01], dtype=np.float32)
            s = blot(ap, 0.03, 0.085)
            rim = np.clip(s * (1 - s) * 4, 0, 1) * (0.5 + 0.5 * (fine > 0))
            if gtype == "shirt":
                lum *= 1 - 0.22 * s - 0.1 * rim                               # sweat, with a tide-mark rim
            # cuffs: grime worked into the edge
            cuff = _sm(0.07, 0.0, np.linalg.norm(P - B.wr[k], axis=-1) - 0.03)
            lum *= 1 - (0.18 if gtype == "shirt" else 0.06) * cuff * (0.6 + 0.4 * mott)
            if gtype == "coat":
                lum *= 1 + 0.14 * cuff * np.clip(1.0 - edge / 0.03, 0, 1)    # cuff edge rubbed pale
            # elbows worn thin and pale
            el = blot(B.el[k] + np.array([0, 0, -0.03], dtype=np.float32), 0.02, 0.07)
            lum *= 1 + 0.1 * el
        # collar: sweat and grime where it rubs the neck
        nk = _sm(0.09, 0.03, np.linalg.norm((P - B.neck) * np.array([1, 1.6, 1]), axis=-1))
        lum *= 1 - (0.2 if gtype == "shirt" else 0.1) * nk * (0.6 + 0.4 * mott)
        # sweat down the back between the shoulder blades
        if gtype == "shirt":
            bk = blot(B.spine + np.array([0, -0.02, -0.12], dtype=np.float32), 0.04, 0.16) * np.clip(-front / 0.05, 0, 1)
            lum *= 1 - 0.14 * bk
        # sun-faded across the shoulders and upper back
        top = _sm(B.sh[0][1] - 0.15, B.sh[0][1] + 0.05, y)
        lum *= 1 + 0.12 * top * (0.7 + 0.3 * mott)
        if gtype == "coat":
            # a dirty hem: dust and mud kicked up, heaviest at the bottom edge
            low = _sm(B.kn[0][1] + 0.1, B.an[0][1] + 0.1, y)
            lum *= 1 - 0.22 * low * (0.65 + 0.35 * mott)
    if gtype in ("trousers", "jeans"):
        fade = 0.14 if gtype == "jeans" else 0.09
        for k in (0, 1):
            t, rho, th, L = limb(P, B.kn[k], B.an[k])
            knee = _bump(t, -0.1, 0.07) * np.clip(np.cos(th), 0, 1) * (0.6 + 0.4 * mott)
            lum *= 1 + fade * 1.4 * knee                                       # knees worn pale (kneeling, riding)
            t2, rho2, th2, L2 = limb(P, B.hip[k], B.kn[k])
            thigh = np.clip(np.cos(th2), 0, 1) * _bump(t2, 0.0, L2) * (0.7 + 0.3 * mott)
            lum *= 1 + fade * 0.7 * thigh                                      # faded down the front of the thighs
            inner = np.clip(np.abs(np.sin(th2)) * (1 if k == 0 else 1), 0, 1) * _bump(t2, 0.0, L2 * 0.6)
            lum *= 1 + 0.05 * inner * (P[..., 0] * (1 if k == 0 else -1) < B.hip[k][0] * (1 if k == 0 else -1))   # saddle wear
        seat = blot(B.pelvis + np.array([0, -0.08, -0.12], dtype=np.float32), 0.04, 0.14) * np.clip(-front / 0.05, 0, 1)
        lum *= 1 + fade * seat                                                 # the seat, polished by a saddle
        # dust and dried mud up from the boots: a darkening gradient plus splashes near the hem
        low = _sm(B.kn[0][1] + 0.05, B.an[0][1], y)
        lum *= 1 - 0.18 * low * (0.6 + 0.4 * mott)
        grit = np.clip(fbm(N2, P, 25.0, 3) * 0.5 + 0.5, 0, 1) * _sm(B.an[0][1] + 0.3, B.an[0][1] + 0.05, y)
        lum *= 1 - 0.12 * grit                                                 # caked dust, uneven, no hard spots
    if gtype == "boots":
        # toes and heels scuffed pale through the polish, creases dark with dirt, dust settled low
        for k in (0, 1):
            toe = B.an[k] + np.array([0, -0.07, 0.15], dtype=np.float32)
            sc = blot(toe, 0.02, 0.07) * (fine > 0.2)
            lum *= 1 + 0.35 * sc
            heel = B.an[k] + np.array([0, -0.07, -0.05], dtype=np.float32)
            lum *= 1 + 0.2 * blot(heel, 0.015, 0.05) * (fine > 0.3)
        lum *= 1 - 0.25 * np.clip(h / 0.0016, 0, 1) * 0.6
        lum *= 1 - 0.12 * _sm(B.an[0][1] + 0.02, B.an[0][1] - 0.07, y) * (0.6 + 0.4 * mott)

    # ---- folds shade the cloth: crests catch light, troughs gather dirt ----------------------------------------------
    hs = h / (np.abs(h).max() + 1e-6)
    lum *= 1 + 0.2 * (hs - 0.3)
    lum *= 1 + 0.05 * mott + 0.03 * fine                                     # uneven dye and wear
    return np.where(cov, lum, 1.0).astype(np.float32), np.where(cov, h, 0.0).astype(np.float32)


def height_to_normal_tilt(h, m_per_texel):
    """Tangent-space x/y tilt (to add to a decoded normal) from a height field in metres, in the uv grid's own frame
    (columns run along +u, rows down along -v)."""
    gr, gc = np.gradient(h)
    return -gc / m_per_texel, gr / m_per_texel
