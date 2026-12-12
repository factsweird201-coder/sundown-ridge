# Builds realistic characters with MPFB (MakeHuman for Blender) and exports them for the game.
#   ~/Applications/Blender.app/Contents/MacOS/Blender -b -P tools/make_humans.py -- <out dir> [name ...]
# Needs the MPFB extension and the asset packs installed (tools/mpfb_install_packs.py).
#
# Output: <out dir>/<name>.chr (little endian)
#   char[4] "SRCH"; u32 version=1, bones, textures, materials, submeshes, vertices, indices
#   bones:     char name[32]; i32 parent; f32 head[3]            (game space, arms hanging)
#   textures:  u32 w, h, mips, kind(0 sRGB albedo+alpha, 1 linear normal xy + spare); RGBA8 mip chain
#   materials: u32 kind; i32 texA, texB; f32 roughness; u32 flags (1 alpha test, 2 two-sided)
#   submeshes: u32 material, firstIndex, indexCount
#   vertices:  f32 pos[3], nrm[3], uv[2], tan[4]; u8 joints[4]; u8 weights[4]   (56 bytes)
#   indices:   u32
# Game space is left-handed, +Y up, characters face +Z: (x, y, z)_game = (-x, z, -y)_blender.
import sys, os, struct, math, time
import numpy as np
import bpy
from mathutils import Vector, Matrix, Quaternion
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import garments
import skinage
import strands
import gear

from bl_ext.user_default.mpfb.services.humanservice import HumanService
from bl_ext.user_default.mpfb.services.objectservice import ObjectService

argv = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
OUT = argv[0] if argv else os.path.abspath("build/data/chars")
ONLY = set(argv[1:])

# material kinds understood by the game shader
K_SKIN, K_EYE, K_HAIR, K_CLOTH, K_LEATHER, K_TEETH = 0, 1, 2, 3, 4, 5
# every character also wears a long coat (the knitted cardigan asset, re-textured as broadcloth): its own slot (7),
# dyed to the outfit's coat colour and hidden by the game when the outfit has none
COAT = "mindfront_cardigan_long_open_front.mhclo"


def age(years):  # MakeHuman: 0 -> 1 yr, 0.1875 -> 11, 0.5 -> 25, 1 -> 90
    return 0.5 + (years - 25) / 65 * 0.5 if years >= 25 else 0.1875 + (years - 11) / 14 * 0.3125


VARIANTS = {
    "drifter": dict(skin="jartur69_middleage_slavic_male_with_genitals_and_beard.mhmat", age=42, muscle=0.68, weight=0.52,
                    height=0.5, race=(0.0, 1.0, 0.0), hair="short02.mhclo", brows="eyebrow009.mhclo", eyes="brown", strands=dict(count=40000), gear=("braces", "spurs"),
                    clothes=["elvs_male_shirt_untucked_bd1.mhclo", "elvs_male_trouser.mhclo", "punkduck_riding_boots.mhclo"]),
    "townsman": dict(skin="middleage_caucasian_male.mhmat", age=50, muscle=0.5, weight=0.6, height=0.44, race=(0.0, 1.0, 0.0),
                     hair="short03.mhclo", brows="eyebrow001.mhclo", eyes="bluegreen",
                     strands=dict(count=36000, top_len=(0.035, 0.05)), gear=("braces",),
                     clothes=["elvs_male_shirt_tie_tucked1.mhclo", "mindfront_male_trousers_1.mhclo", "mindfront_shoes_biker_boots_male.mhclo"]),
    "elder": dict(skin="old_caucasian_male.mhmat", age=66, muscle=0.42, weight=0.5, height=0.4, race=(0.0, 1.0, 0.0),
                  hair="short04.mhclo", brows="eyebrow006.mhclo", eyes="grey",
                  strands=dict(count=30000, top_len=(0.03, 0.05), volume=0.005), gear=("braces",),
                  clothes=["elvs_male_shirt_untucked_bd1.mhclo", "mindfront_male_trousers_2.mhclo", "mindfront_shoes_biker_boots_male.mhclo"]),
    "rancher": dict(skin="mindfront_skin_male_african_middleage.mhmat", age=40, muscle=0.66, weight=0.55, height=0.5,
                    race=(1.0, 0.0, 0.0), hair="short01.mhclo", brows="eyebrow010.mhclo", eyes="brown",
                    strands=dict(count=45000, top_len=(0.009, 0.015), side_len=(0.005, 0.009), kink=1.3, lift=(50, 75),
                                 volume=0.005, clump=0.3), gear=("spurs",),
                    clothes=["elvs_male_shirt_untucked_bd1.mhclo", "punkduck_male_classic_jeans.mhclo", "punkduck_riding_boots.mhclo"]),
    "outlaw": dict(skin="toigo_light_skin_male_bronze.mhmat", age=34, muscle=0.62, weight=0.45, height=0.47, race=(0.0, 0.7, 0.3),
                   hair="short02.mhclo", brows="eyebrow002.mhclo", eyes="brownlight",
                   strands=dict(count=40000, top_len=(0.05, 0.075)), gear=("braces", "spurs"),
                   clothes=["elvs_male_shirt_untucked_bd1.mhclo", "punkduck_male_classic_jeans.mhclo", "punkduck_medieval_boots.mhclo"]),
    # the frontier's women (Martha Calloway, Hattie Bloom, Ruth Pratt): braided hair worn as cards (no strands, so the
    # braid stays up close), a high-necked blouse under the long coat, riding trousers and half-boots
    "woman": dict(skin="middleage_caucasian_female.mhmat", gender=0.0, age=44, muscle=0.42, weight=0.5, height=0.42,
                  race=(0.0, 1.0, 0.0), hair="braid01.mhclo", brows="eyebrow011.mhclo", eyes="brown", gear=(),
                  clothes=["punkduck_lace_up_blouse.mhclo", "mindfront_female_trousers_1.mhclo", "punkduck_female_half-boots.mhclo"]),
}

# Weathered frontier faces: a shared set of MakeHuman targets (square jaw, high cheekbones over lean cheeks, a low heavy brow,
# narrowed eyes, thin lips, nose with a hump, thick neck), scaled per character by "rug", plus per-character extras.
RUGGED = {"head-square": 0.35, "head-age-incr": 0.25, "chin-width-incr": 0.3, "chin-prominent-incr": 0.25, "chin-bones-incr": 0.3,
          "l-cheek-bones-incr": 0.4, "r-cheek-bones-incr": 0.4, "l-cheek-volume-decr": 0.45, "r-cheek-volume-decr": 0.45,
          "l-cheek-inner-decr": 0.3, "r-cheek-inner-decr": 0.3, "forehead-temple-decr": 0.3,
          "eyebrows-trans-down": 0.45, "eyebrows-trans-forward": 0.55, "eyebrows-angle-down": 0.2,
          "l-eye-height2-decr": 0.25, "r-eye-height2-decr": 0.25, "l-eye-bag-incr": 0.25, "r-eye-bag-incr": 0.25,
          "nose-hump-incr": 0.3, "nose-scale-vert-incr": 0.15, "mouth-upperlip-volume-decr": 0.35, "mouth-lowerlip-volume-decr": 0.25,
          "mouth-laugh-lines-out": 0.4, "neck-scale-horiz-incr": 0.25,
          # eyes set deeper under a heavier brow, lids lowered into a habitual squint against the sun
          "l-eye-push1-in": 0.3, "r-eye-push1-in": 0.3, "l-eye-height1-decr": 0.3, "r-eye-height1-decr": 0.3,
          "l-eye-eyefold-down": 0.35, "r-eye-eyefold-down": 0.35}
FACES = {
    "drifter": (1.1, {"chin-prominent-incr": 0.45, "l-cheek-volume-decr": 0.6, "r-cheek-volume-decr": 0.6, "nose-hump-incr": 0.4}),
    "townsman": (0.55, {"head-fat-incr": 0.25, "neck-double-incr": 0.25, "nose-volume-incr": 0.3, "mouth-angles-down": 0.2}),
    "elder": (0.85, {"l-eye-bag-incr": 0.65, "r-eye-bag-incr": 0.65, "mouth-angles-down": 0.4, "nose-scale-vert-incr": 0.35,
                     "head-age-incr": 0.6, "l-cheek-volume-decr": 0.65, "r-cheek-volume-decr": 0.65}),
    "rancher": (1.0, {"chin-width-incr": 0.45, "neck-scale-horiz-incr": 0.4, "nose-width2-incr": 0.3}),
    "woman": (0.25, {"mouth-laugh-lines-out": 0.3, "l-eye-bag-incr": 0.2, "r-eye-bag-incr": 0.2}),
    "outlaw": (1.15, {"nose-hump-incr": 0.6, "nose-trans-in": 0.15, "chin-cleft-incr": 0.4, "eyebrows-angle-down": 0.45,
                      "l-eye-height2-decr": 0.4, "r-eye-height2-decr": 0.4}),
}


# A layer of soft tissue over the bones: full cheeks and temples instead of hollows, a softer jaw and cheekbones,
# so the faces read lived-in rather than starved. Hollowing targets are dropped; the rest of the rugged set stays.
SOFT = {"l-cheek-volume-incr": 0.4, "r-cheek-volume-incr": 0.4, "l-cheek-inner-incr": 0.3, "r-cheek-inner-incr": 0.3,
        "head-fat-incr": 0.35, "forehead-temple-incr": 0.2}
HOLLOW = ("l-cheek-volume-decr", "r-cheek-volume-decr", "l-cheek-inner-decr", "r-cheek-inner-decr", "forehead-temple-decr")
SOFTEN = {"l-cheek-bones-incr": 0.5, "r-cheek-bones-incr": 0.5, "chin-bones-incr": 0.5, "head-square": 0.6}


def face_targets(name):
    rug, extra = FACES.get(name, (1.0, {}))
    t = {k: v * rug for k, v in RUGGED.items()}
    t.update(extra)
    for k in HOLLOW:
        t.pop(k, None)
    for k, f in SOFTEN.items():
        if k in t:
            t[k] *= f
    for k, v in SOFT.items():
        t[k] = max(t.get(k, 0.0), v)
    return [{"target": k, "value": float(min(v, 1.0))} for k, v in t.items()]


DATA = os.path.expanduser("~/Library/Application Support/Blender/4.5/extensions/.user/user_default/mpfb/data")


def clear_scene():
    for o in list(bpy.data.objects):
        bpy.data.objects.remove(o, do_unlink=True)
    for coll in (bpy.data.meshes, bpy.data.armatures, bpy.data.materials, bpy.data.images):
        for d in list(coll):
            if d.users == 0:
                coll.remove(d)


def build(v, name=""):
    info = HumanService._create_default_human_info_dict()
    info["targets"] = face_targets(name)
    af, ca, asn = v["race"]
    info["phenotype"].update(gender=v.get("gender", 1.0), age=age(v["age"]), muscle=v["muscle"], weight=v["weight"], height=v["height"],
                             proportions=0.62, race={"african": af, "caucasian": ca, "asian": asn})
    info["rig"] = "game_engine"
    info["eyes"] = "high-poly.mhclo"
    info["eyebrows"] = v["brows"]
    info["eyelashes"] = "eyelashes01.mhclo"
    info["hair"] = v["hair"]
    info["clothes"] = list(v["clothes"]) + [COAT]
    info["skin_mhmat"] = v["skin"]
    info["skin_material_type"] = "MAKESKIN"
    info["eyes_material_type"] = "MAKESKIN"
    eye_mat = os.path.join(DATA, "eyes", "materials", v["eyes"] + ".mhmat")
    settings = HumanService.get_default_deserialization_settings()
    settings["subdiv_levels"] = 0
    basemesh = HumanService.deserialize_from_dict(info, settings)
    rig = basemesh.parent
    assert rig and rig.type == "ARMATURE", "no rig"
    return basemesh, rig, eye_mat


def hang_arms(rig):
    """Pose the upper arms straight down (the game's rest pose has arms hanging)."""
    bpy.context.view_layer.update()
    for side in ("l", "r"):
        pb = rig.pose.bones["upperarm_" + side]
        lower = rig.pose.bones["lowerarm_" + side]
        d = (lower.head - pb.head).normalized()
        q = d.rotation_difference(Vector((0, 0, -1)))
        pivot = pb.head.copy()
        m = Matrix.Translation(pivot) @ q.to_matrix().to_4x4() @ Matrix.Translation(-pivot)
        pb.matrix = m @ pb.matrix
        bpy.context.view_layer.update()


def G(v):  # blender -> game
    return (-v[0], v[2], -v[1])


def find_images(mat):
    diff = nrm = None
    if not mat or not mat.use_nodes:
        return None, None
    for n in mat.node_tree.nodes:
        if n.type != "TEX_IMAGE" or not n.image:
            continue
        key = (n.name + " " + n.label + " " + n.image.name).lower()
        if "normal" in key:
            nrm = n.image
        elif "bump" in key or "spec" in key or "rough" in key or "transmission" in key:
            continue
        elif diff is None or "diffuse" in key:
            diff = n.image
    return diff, nrm


def image_pixels(img):
    path = bpy.path.abspath(img.filepath)
    im = bpy.data.images.load(path, check_existing=False)
    im.colorspace_settings.name = "Non-Color"
    w, h = im.size
    px = np.empty(w * h * 4, dtype=np.float32)
    im.pixels.foreach_get(px)
    bpy.data.images.remove(im)
    return px.reshape(h, w, 4)[::-1].copy()


def to_lin(c): return np.where(c <= 0.04045, c / 12.92, ((c + 0.055) / 1.055) ** 2.4)
def to_srgb(c):
    c = np.clip(c, 0, 1)
    return np.where(c <= 0.0031308, c * 12.92, 1.055 * c ** (1 / 2.4) - 0.055)
def u8(a): return (np.clip(a, 0, 1) * 255 + 0.5).astype(np.uint8)
def box(a): return 0.25 * (a[0::2, 0::2] + a[1::2, 0::2] + a[0::2, 1::2] + a[1::2, 1::2])


def resample_pow2(px, size):
    """Nearest power of two not above `size`, box-filtered down (bilinear-ish resize if not pow2)."""
    h, w = px.shape[:2]
    tw = 1 << int(math.floor(math.log2(max(1, min(size, w)))))
    th = 1 << int(math.floor(math.log2(max(1, min(size, h)))))
    if (w & (w - 1)) or (h & (h - 1)):  # not power of two: point-sample to the next pow2 above target first
        ys = (np.arange(th * 2) * h / (th * 2)).astype(int)
        xs = (np.arange(tw * 2) * w / (tw * 2)).astype(int)
        px = px[ys][:, xs]
    while px.shape[0] > th and px.shape[0] >= 2:
        px = 0.5 * (px[0::2] + px[1::2])
    while px.shape[1] > tw and px.shape[1] >= 2:
        px = 0.5 * (px[:, 0::2] + px[:, 1::2])
    return px


def coverage_scale(alpha, ref, cut=0.5):
    lo, hi = 0.5, 8.0
    for _ in range(14):
        mid = 0.5 * (lo + hi)
        if (np.clip(alpha * mid, 0, 1) > cut).mean() < ref:
            lo = mid
        else:
            hi = mid
    return 0.5 * (lo + hi)


def broadcloth_albedo(px):
    """The coat asset is a knitted cardigan: keep its folds and seams faintly, lose the knit, add a fine twill."""
    h, w = px.shape[:2]
    l = px[..., :3].mean(axis=2)
    m = l.mean()
    yy, xx = np.mgrid[0:h, 0:w].astype(np.float32)
    rng = np.random.default_rng(7)
    twill = 0.03 * np.sin((xx + yy) * (2 * np.pi / 3.0)) + rng.normal(0, 0.025, (h, w))
    rng2 = np.random.default_rng(11)
    heather = blur(rng2.normal(0, 1, (h, w)).astype(np.float32), 2) * 0.08     # mixed-fibre wool
    soft = np.clip(0.55 + (l - m) * 0.35 + twill + heather, 0, 1)
    out = px.copy()
    out[..., 0] = out[..., 1] = out[..., 2] = soft
    out[..., 3] = 1.0
    return out


def broadcloth_normal(px):
    """The asset's fold relief, softened (no knit loops), plus a fine heavy-twill weave."""
    out = px.copy()
    n = px[..., :2] - 0.5
    soft = np.dstack([blur(n[..., 0].astype(np.float32), 3), blur(n[..., 1].astype(np.float32), 3)])
    h, w = px.shape[:2]
    yy, xx = np.mgrid[0:h, 0:w].astype(np.float32)
    tw = 0.05 * np.cos((xx + yy) * (2 * np.pi / 3.0))
    out[..., 0] = 0.5 + soft[..., 0] * 1.2 + tw
    out[..., 1] = 0.5 + soft[..., 1] * 1.2 - tw
    return out


def weather_skin(px):
    """Lips: MakeHuman paints them pink; take them toward the skin's own tone so they read weathered, not made up."""
    rgb = px[..., :3]
    ratio = rgb[..., 0] / np.maximum(rgb[..., 1], 1e-3)
    base = float(np.median(ratio))
    t = np.clip((ratio - base * 1.1) / (base * 0.14), 0, 1)
    lips = blur((t * t * (3 - 2 * t)).astype(np.float32), 1)[..., None]
    lum = rgb.mean(axis=2, keepdims=True)
    muted = lum * np.array([1.12, 0.92, 0.82]) * 0.95
    out = px.copy()
    out[..., :3] = rgb * (1 - lips * 0.45) + muted * lips * 0.45
    return out


def raster_attrs(UV, tris, A, res):
    """Interpolate per-vertex attributes A (n, k) over the uv layout into a (res, res, k) map; also returns coverage."""
    k = A.shape[1]
    out = np.zeros((res, res, k), dtype=np.float32)
    cov = np.zeros((res, res), dtype=bool)
    U = UV[:, 0] * res - 0.5
    V = (1 - UV[:, 1]) * res - 0.5
    for a, b, c in tris:
        xa, ya, xb, yb, xc, yc = U[a], V[a], U[b], V[b], U[c], V[c]
        x0, x1 = int(max(0, math.floor(min(xa, xb, xc)))), int(min(res - 1, math.ceil(max(xa, xb, xc))))
        y0, y1 = int(max(0, math.floor(min(ya, yb, yc)))), int(min(res - 1, math.ceil(max(ya, yb, yc))))
        if x1 < x0 or y1 < y0:
            continue
        det = (yb - yc) * (xa - xc) + (xc - xb) * (ya - yc)
        if abs(det) < 1e-9:
            continue
        gx, gy = np.meshgrid(np.arange(x0, x1 + 1), np.arange(y0, y1 + 1))
        l1 = ((yb - yc) * (gx - xc) + (xc - xb) * (gy - yc)) / det
        l2 = ((yc - ya) * (gx - xc) + (xa - xc) * (gy - yc)) / det
        l3 = 1 - l1 - l2
        ins = (l1 >= -0.03) & (l2 >= -0.03) & (l3 >= -0.03)
        if not ins.any():
            continue
        val = l1[..., None] * A[a] + l2[..., None] * A[b] + l3[..., None] * A[c]
        out[y0:y1 + 1, x0:x1 + 1][ins] = val[ins]
        cov[y0:y1 + 1, x0:x1 + 1][ins] = True
    for _ in range(4):                    # bleed past island edges so mips don't pull in the background
        grow = ~cov
        for sh in ((1, 0), (-1, 0), (1, 1), (-1, 1)):
            src = np.roll(out, sh[0], axis=sh[1]); sc = np.roll(cov, sh[0], axis=sh[1])
            m = grow & sc
            out[m] = src[m]; cov = cov | m; grow = ~cov
    return out, cov


def garment_maps(Pg, UV, tris, vsrc, polys_edges, armW, waist, hip, res=1024):
    """Tailoring detail for the coat from its own geometry, in its uv space: distance to the garment's true edges
    (front opening, hem, cuffs, neckline: bound and stitched), distance to seams (waist seam, armhole: where the
    jacket and waistcoat are cut, so on those they read as finished edges), and a row of buttons down the front."""
    from mathutils.kdtree import KDTree
    from collections import Counter
    cnt = Counter(polys_edges)
    bverts = {v for e, c in cnt.items() if c == 1 for v in e}
    isb0 = np.array([vs in bverts for vs in vsrc])
    # the asset is split along its uv seams: an open edge with a twin vertex sitting on it is a sewn seam, not an edge
    bi = np.nonzero(isb0)[0]
    twin = np.zeros(len(Pg), dtype=bool)
    if len(bi):
        kd0 = KDTree(len(bi))
        for i, j in enumerate(bi):
            kd0.insert(Pg[j], i)
        kd0.balance()
        for j in bi:
            for (co_, ii, dd) in kd0.find_n(Pg[j], 3):
                if bi[ii] != j and vsrc[bi[ii]] != vsrc[j] and dd < 4e-4:
                    twin[j] = True
    isb = isb0 & ~twin
    def nearest(mask):
        idx = np.nonzero(mask)[0]
        if len(idx) == 0:
            return np.full(len(Pg), 1.0, dtype=np.float32)
        kd = KDTree(len(idx))
        for i, j in enumerate(idx):
            kd.insert(Pg[j], i)
        kd.balance()
        return np.array([kd.find(p)[2] for p in Pg], dtype=np.float32)
    dEdge = nearest(isb)
    torso = armW < 0.25
    hole = (armW > 0.18) & (armW < 0.32) & (Pg[:, 1] > waist)
    dSeam = np.minimum(nearest(hole), nearest(twin))
    A = np.column_stack([Pg, dEdge, dSeam, armW]).astype(np.float32)
    M, cov = raster_attrs(UV, tris, A, res)
    # waist and hip seams from the interpolated height itself (per-vertex distances interpolate into a V)
    yy, aw = M[..., 1], M[..., 5]
    lines = np.abs(yy - waist)
    M[..., 4] = np.minimum(M[..., 4], np.where(aw < 0.25, lines, 1.0))
    # buttons: down the wearer's right front edge, from just above the waist to the chest
    front = isb & (Pg[:, 0] > 0.015) & (Pg[:, 2] > 0.04) & torso & (Pg[:, 1] > waist) & (Pg[:, 1] < waist + 0.42)
    centres = []
    if front.any():
        fp = Pg[front]
        for y in np.arange(waist + 0.05, waist + 0.40, 0.072):
            j = np.argmin(np.abs(fp[:, 1] - y) + np.abs(fp[:, 0]) * 0.2)
            c = fp[j] + np.array([0.022, 0, -0.004])
            centres.append(c)
    P = M[..., :3]
    btn = np.zeros((res, res), dtype=np.float32)
    rad = 0.0075
    for c in centres:
        d = np.linalg.norm(P - c, axis=2)
        btn = np.maximum(btn, np.clip((rad - d) / rad, 0, 1))
    return {"edge": M[..., 3], "seam": M[..., 4], "pos": P, "btn": btn, "cov": cov, "n": len(centres)}


def garment_fields(Pg, UV, tris, vsrc, polys_edges, res=1024):
    """Per-texel position, distance to open edges (hems, cuffs, collar) and to sewn seams, for any garment."""
    from mathutils.kdtree import KDTree
    from collections import Counter
    cnt = Counter(polys_edges)
    bverts = {v for e, c in cnt.items() if c == 1 for v in e}
    isb0 = np.array([vs in bverts for vs in vsrc])
    bi = np.nonzero(isb0)[0]
    twin = np.zeros(len(Pg), dtype=bool)
    if len(bi):
        kd0 = KDTree(len(bi))
        for i, j in enumerate(bi):
            kd0.insert(Pg[j], i)
        kd0.balance()
        for j in bi:
            for (co_, ii, dd) in kd0.find_n(Pg[j], 3):
                if bi[ii] != j and vsrc[bi[ii]] != vsrc[j] and dd < 4e-4:
                    twin[j] = True
    isb = isb0 & ~twin
    def nearest(mask):
        idx = np.nonzero(mask)[0]
        if len(idx) == 0:
            return np.full(len(Pg), 1.0, dtype=np.float32)
        kd = KDTree(len(idx))
        for i, j in enumerate(idx):
            kd.insert(Pg[j], i)
        kd.balance()
        return np.array([kd.find(p)[2] for p in Pg], dtype=np.float32)
    A = np.column_stack([Pg, nearest(isb), nearest(twin)]).astype(np.float32)
    M, cov = raster_attrs(UV, tris, A, res)
    return M[..., :3], M[..., 3], M[..., 4], cov


def garment_type(o, kind, slot):
    n = o.name.lower()
    if slot == 7:
        return "coat"
    if kind == K_LEATHER or "boot" in n or "shoe" in n:
        return "boots"
    if "jean" in n:
        return "jeans"
    if "trouser" in n or "pant" in n:
        return "trousers"
    if "shirt" in n or "blouse" in n:
        return "shirt"
    return None


def detail_albedo(px, lum, res):
    px = resample_pow2(px, res) if px.shape[0] != res else px
    if px.shape[:2] != lum.shape:
        return px
    out = px.copy()
    out[..., :3] = to_srgb(np.clip(to_lin(px[..., :3]) * lum[..., None], 0, 1))
    return out


def detail_normal(px, tilt, res):
    """Add a height field's tilt to an encoded normal map (or to flat, if px is None)."""
    if px is None:
        px = np.zeros((res, res, 4), dtype=np.float32); px[..., 0] = px[..., 1] = 0.5; px[..., 2] = 1; px[..., 3] = 1
    px = resample_pow2(px, res) if px.shape[0] != res else px
    if px.shape[:2] != tilt[0].shape:
        return px
    n = px[..., :3] * 2 - 1
    n[..., 0] += tilt[0]; n[..., 1] += tilt[1]
    n /= np.maximum(np.linalg.norm(n, axis=2, keepdims=True), 1e-6)
    out = px.copy()
    out[..., :3] = n * 0.5 + 0.5
    return out


def tailor_albedo(px, G):
    res = G["edge"].shape[0]
    if px.shape[0] != res:
        px = resample_pow2(px, res)
    if px.shape[0] != res or px.shape[1] != res:
        return px
    e, sm_, P, b = G["edge"], G["seam"], G["pos"], G["btn"]
    dash = (np.mod((P[..., 0] + P[..., 1] * 1.3 + P[..., 2] * 0.7) * 260.0, 1.0) < 0.62).astype(np.float32)
    lum = np.ones((res, res), dtype=np.float32)
    lum *= np.where(e < 0.013, 0.8, 1.0)                                         # bound edge
    lum *= 1 + 0.28 * dash * (np.abs(e - 0.0095) < 0.0011)                         # its stitching
    lum *= np.where(sm_ < 0.0016, 0.62, 1.0)                                       # seam line
    lum *= 1 + 0.22 * dash * (np.abs(sm_ - 0.0048) < 0.001)                         # topstitch beside it
    out = px.copy()
    out[..., :3] *= lum[..., None]
    rim = (b > 0) & (b < 0.3)
    out[..., :3] = np.where((b > 0)[..., None], np.where(rim[..., None], 0.32, 0.16), out[..., :3])   # dark horn buttons
    return out


def tailor_normal(px, G):
    res = G["edge"].shape[0]
    if px.shape[0] != res:
        px = resample_pow2(px, res)
    if px.shape[0] != res or px.shape[1] != res:
        return px
    out = px.copy()
    def tilt(field, w, k):
        gr, gc = np.gradient(field)
        n = np.sqrt(gr * gr + gc * gc) + 1e-9
        out[..., 0] += np.where(w, gc / n * k, 0)
        out[..., 1] += np.where(w, -gr / n * k, 0)
    e, sm_, b = G["edge"], G["seam"], G["btn"]
    tilt(e, (e > 0.008) & (e < 0.0135), 0.16)                                     # the binding's rolled fold
    tilt(sm_, sm_ < 0.0022, -0.22)                                                 # seam groove
    gr, gc = np.gradient(b)
    out[..., 0] += np.clip(-gc * 4, -0.3, 0.3)                                     # button domes
    out[..., 1] += np.clip(gr * 4, -0.3, 0.3)
    out[..., :2] = np.clip(out[..., :2], 0, 1)
    return out


def thin_brows(px):
    """MakeHuman brows are drawn as solid bars: let the alpha test keep only the denser hairs."""
    out = px.copy()
    out[..., 3] = np.clip(px[..., 3] * 0.62, 0, 1)
    return out


def albedo_chain(px, size, alpha_test):
    px = resample_pow2(px, size)
    lin = to_lin(px[..., :3])
    a = px[..., 3]
    ref = (a > 0.5).mean()
    mips = []
    while True:
        aa = a if not alpha_test or len(mips) == 0 else np.clip(a * coverage_scale(a, ref), 0, 1)
        mips.append(np.dstack([u8(to_srgb(lin)), u8(aa)[..., None]]))
        if lin.shape[0] == 1 or lin.shape[1] == 1:
            break
        lin, a = box(lin), box(a)
    return mips


def normal_chain(px, size):
    """xy normal, z = 1 - |filtered normal| (variance), w = px alpha (skin: facial-hair mask; else 1)."""
    px = resample_pow2(px, size)
    n = px[..., :3] * 2 - 1
    a = px[..., 3]
    mips = []
    while True:
        nn = n / np.maximum(np.linalg.norm(n, axis=2, keepdims=True), 1e-6)
        ln = np.clip(np.linalg.norm(n, axis=2), 1e-3, 1)
        mips.append(np.dstack([u8(nn[..., 0] * 0.5 + 0.5), u8(nn[..., 1] * 0.5 + 0.5), u8(1 - ln), u8(a)]))
        if n.shape[0] == 1 or n.shape[1] == 1:
            break
        n, a = box(n), box(a)
    return mips


def blur(a, r):
    """Three box passes (~gaussian), wrapping."""
    for _ in range(3):
        for ax in (0, 1):
            c = np.cumsum(np.concatenate([np.take(a, range(-r - 1, 0), axis=ax), a, np.take(a, range(0, r), axis=ax)], axis=ax), axis=ax)
            hi = np.take(c, range(2 * r + 1, c.shape[ax]), axis=ax)
            lo = np.take(c, range(0, c.shape[ax] - 2 * r - 1), axis=ax)
            a = (hi - lo) / (2 * r + 1)
    return a


def skin_normal_from_albedo(px, strength=6.0):
    """Pores, wrinkles and creases from the albedo's fine luminance detail (MakeHuman skins ship without normal maps).
    Rows run top-down (v decreasing); the game reads +y as +v."""
    l = to_lin(px[..., :3]).mean(axis=2)
    l = l / max(l.mean(), 1e-3)
    fine = l - blur(l, 2)
    mid = l - blur(l, 8)
    h = -(fine * 0.8 + mid * 0.35)          # darker = lower (pores, creases)
    dx = np.roll(h, -1, 1) - np.roll(h, 1, 1)
    dy = np.roll(h, -1, 0) - np.roll(h, 1, 0)
    n = np.dstack([-dx * strength, dy * strength, np.ones_like(h)])
    n /= np.linalg.norm(n, axis=2, keepdims=True)
    out = np.empty(px.shape, dtype=np.float32)
    out[..., :3] = n * 0.5 + 0.5
    out[..., 3] = 1
    return out


def facial_hair_mask(P, Wh, uv, tris, albedo, res):
    """UV-space mask of where a beard grows (moustache, chin, jaw, cheeks below the cheekbone, sideburns, upper throat),
    from the shaped head itself. P: vertex positions (game space, +z forward, metres), Wh: head-bone weight per vertex,
    uv: per-vertex uv (v up), tris: (n,3) vertex indices. Lips are cut out by colour."""
    head = Wh > 0.5
    tip = np.argmax(np.where(head, P[:, 2], -1e9))
    yn, zn = P[tip, 1], P[tip, 2]
    dy, dz, ax = P[:, 1] - yn, zn - P[:, 2], np.abs(P[:, 0] - P[tip, 0])
    def sm(e0, e1, x):
        t = np.clip((x - e0) / (e1 - e0), 0, 1)
        return t * t * (3 - 2 * t)
    # cheek line: flat under the nose, rising out to the cheekbone, then up the sideburns
    top = -0.016 + 1.0 * np.maximum(ax - 0.025, 0) + 0.05 * sm(0.08, 0.095, dz)
    m = 1 - sm(top - 0.007, top + 0.007, dy)
    m *= 1 - sm(0.097, 0.112, dz)                                     # stops in front of the ear
    m *= sm(-0.15, -0.11, dy)                                         # down the throat
    m *= np.where(dy < -0.075, 1 - sm(0.06, 0.1, dz), 1)              # throat: front only, not the nape
    m *= np.where(P[:, 1] > yn - 0.2, 1.0, 0.0)
    out = np.zeros((res, res), dtype=np.float32)
    sel = tris[(m[tris] > 0.001).any(axis=1)]
    U = uv[:, 0] * res - 0.5
    V = (1 - uv[:, 1]) * res - 0.5
    for a, b, c in sel:
        xa, ya, xb, yb, xc, yc = U[a], V[a], U[b], V[b], U[c], V[c]
        x0, x1 = int(max(0, math.floor(min(xa, xb, xc)))), int(min(res - 1, math.ceil(max(xa, xb, xc))))
        y0, y1 = int(max(0, math.floor(min(ya, yb, yc)))), int(min(res - 1, math.ceil(max(ya, yb, yc))))
        if x1 < x0 or y1 < y0:
            continue
        det = (yb - yc) * (xa - xc) + (xc - xb) * (ya - yc)
        if abs(det) < 1e-9:
            continue
        gx, gy = np.meshgrid(np.arange(x0, x1 + 1), np.arange(y0, y1 + 1))
        l1 = ((yb - yc) * (gx - xc) + (xc - xb) * (gy - yc)) / det
        l2 = ((yc - ya) * (gx - xc) + (xa - xc) * (gy - yc)) / det
        l3 = 1 - l1 - l2
        ins = (l1 >= -0.02) & (l2 >= -0.02) & (l3 >= -0.02)
        val = l1 * m[a] + l2 * m[b] + l3 * m[c]
        blk = out[y0:y1 + 1, x0:x1 + 1]
        blk[ins] = np.maximum(blk[ins], val[ins])
    for _ in range(3):                                                # grow past island seams
        out = np.maximum.reduce([out, np.roll(out, 1, 0), np.roll(out, -1, 0), np.roll(out, 1, 1), np.roll(out, -1, 1)])
    alb = resample_pow2(albedo, res)
    r, g = alb[..., 0], alb[..., 1]
    ratio = r / np.maximum(g, 1e-3)
    base = np.median(ratio[out > 0.5]) if (out > 0.5).any() else 1.3   # this skin's own red/green: lips stand out from it
    lips = sm(base * 1.1, base * 1.22, ratio)
    for _ in range(4):                                                # keep a clean margin round the lips and mouth
        lips = np.maximum.reduce([lips, np.roll(lips, 1, 0), np.roll(lips, -1, 0), np.roll(lips, 1, 1), np.roll(lips, -1, 1)])
    return np.clip(out * (1 - lips), 0, 1)


def resize_to(a, h, w):
    """Bilinear resize of a 2-D map."""
    sh, sw = a.shape
    if (sh, sw) == (h, w):
        return a
    ys = (np.arange(h) + 0.5) * sh / h - 0.5
    xs = (np.arange(w) + 0.5) * sw / w - 0.5
    y0 = np.clip(np.floor(ys).astype(int), 0, sh - 1); y1 = np.clip(y0 + 1, 0, sh - 1); fy = np.clip(ys - y0, 0, 1)[:, None]
    x0 = np.clip(np.floor(xs).astype(int), 0, sw - 1); x1 = np.clip(x0 + 1, 0, sw - 1); fx = np.clip(xs - x0, 0, 1)[None, :]
    top = a[y0][:, x0] * (1 - fx) + a[y0][:, x1] * fx
    bot = a[y1][:, x0] * (1 - fx) + a[y1][:, x1] * fx
    return top * (1 - fy) + bot * fy


def bake_ao(targets, hide_for, res_of, samples=32, dist=0.12):
    """Cycles ambient-occlusion bake of each target object onto its own uv layout, with the whole dressed character as
    occluders (minus hide_for[target]: optional garments, alpha-cut cards). Returns {object name: (res, res) float map}."""
    sc = bpy.context.scene
    sc.render.engine = "CYCLES"
    sc.cycles.device = "CPU"
    sc.cycles.samples = samples
    sc.render.bake.margin = 6
    sc.render.bake.use_clear = True
    if sc.world is None:
        sc.world = bpy.data.worlds.new("bakeworld")
    sc.world.light_settings.distance = dist
    out = {}
    for o in targets:
        res = res_of(o)
        img = bpy.data.images.new("ao_" + o.name, res, res, float_buffer=True, is_data=True)
        nodes_added = []
        for slot in o.material_slots:
            mat = slot.material
            if not mat or not mat.use_nodes:
                continue
            n = mat.node_tree.nodes.new("ShaderNodeTexImage")
            n.image = img
            mat.node_tree.nodes.active = n
            nodes_added.append((mat, n))
        if not nodes_added:
            continue
        hidden = hide_for(o)
        for h in hidden:
            h.hide_render = True
        bpy.ops.object.select_all(action="DESELECT")
        o.select_set(True)
        bpy.context.view_layer.objects.active = o
        t0 = time.time()
        try:
            bpy.ops.object.bake(type="AO")
            px = np.empty(res * res * 4, dtype=np.float32)
            img.pixels.foreach_get(px)
            out[o.name] = px.reshape(res, res, 4)[::-1, :, 0].copy()
            print(f"  ao bake {o.name}: {res}px {time.time() - t0:.0f}s, mean {out[o.name].mean():.2f}")
        except Exception as e:
            print("  ! ao bake failed", o.name, e)
        for h in hidden:
            h.hide_render = False
        for mat, n in nodes_added:
            mat.node_tree.nodes.remove(n)
        bpy.data.images.remove(img)
    return out


def apply_ao(px, ao, strength, warm=False):
    """Darken an sRGB albedo by baked occlusion, in linear light; skin keeps its red in shadow (light scatters through it)."""
    a = np.clip(ao, 0, 1)
    # near-black texels are rays starting inside intersecting geometry (a sleeve through the coat, trousers inside
    # boots), not real occlusion: lift them to a mild shade, then soften the bake's hard edges
    a = a + (0.8 - a) * (lambda t: t * t * (3 - 2 * t))(np.clip((0.32 - a) / 0.2, 0, 1))
    a = blur(a.astype(np.float32), 2)
    a = resize_to(a, px.shape[0], px.shape[1])
    lin = to_lin(px[..., :3])
    k = 1 - strength * (1 - a)
    if warm:
        f = np.stack([k ** 0.65, k ** 0.95, k ** 1.1], axis=-1)
    else:
        f = k[..., None]
    out = px.copy()
    out[..., :3] = to_srgb(lin * f)
    return out


def classify(obj):
    t = (ObjectService.get_object_type(obj) or "").lower()
    name = obj.name.lower()
    if t == "basemesh":
        return K_SKIN
    if t == "eyes":
        return K_EYE
    if t in ("eyebrows", "eyelashes", "hair"):
        return K_HAIR
    if t in ("teeth", "tongue"):
        return K_TEETH
    if "boot" in name or "shoe" in name:
        return K_LEATHER
    return K_CLOTH


def slot_of(obj, kind, v):
    """1 top, 2 bottom, 3 feet (order of v['clothes']), 4 hair, 5 brows/lashes, 6 eyes, 7 coat, 0 skin."""
    if kind == K_SKIN:
        return 0
    if COAT.replace(".mhclo", "").lower() in obj.name.lower():
        return 7
    if kind == K_EYE:
        return 6
    t = (ObjectService.get_object_type(obj) or "").lower()
    if t == "hair":
        return 4
    if kind == K_HAIR:
        return 5
    for i, c in enumerate(v["clothes"]):
        if c.replace(".mhclo", "").lower() in obj.name.lower():
            return min(i + 1, 3)
    return 1


def crop_hair_cap(basemesh, caps, keep=0.62, floor=0.003):
    """Pull the hair cap in toward the skull (to `keep` of its height off the skin, at least `floor`): the strands
    grown over it give the hair its volume, so the cap itself sits close, a cropped shape rather than a helmet."""
    from mathutils.bvhtree import BVHTree
    bm_w = basemesh.matrix_world
    dg = bpy.context.evaluated_depsgraph_get()
    eb = basemesh.evaluated_get(dg); me = eb.to_mesh()                  # with the body and face shaping applied
    bvh = BVHTree.FromPolygons([bm_w @ v.co for v in me.vertices], [tuple(p.vertices) for p in me.polygons])
    eb.to_mesh_clear()
    for o in caps:
        mw, mi = o.matrix_world, o.matrix_world.inverted()
        sets = [kb.data for kb in o.data.shape_keys.key_blocks] if o.data.shape_keys else [o.data.vertices]
        for data in sets:
            for pt in data:
                w = mw @ pt.co
                loc, _, _, dist = bvh.find_nearest(w, 0.1)
                if loc is None:
                    continue
                nd = max(dist * keep, min(dist, floor))
                pt.co = mi @ (loc + (w - loc) * (nd / max(dist, 1e-6)))
        o.data.update()
        print(f"  hair cap cropped toward the skull: {o.name}")


def export(name, v):
    clear_scene()
    basemesh, rig, eye_mat = build(v, name)
    meshes = [o for o in rig.children_recursive if o.type == "MESH"]
    # MakeSkin eye material: swap in the chosen iris
    for o in meshes:
        if classify(o) == K_EYE and os.path.exists(eye_mat):
            from bl_ext.user_default.mpfb.entities.material.makeskinmaterial import MakeSkinMaterial
            mat = o.material_slots[0].material if o.material_slots else None
            if mat:
                try:
                    MakeSkinMaterial(importer_presets=False).populate_from_mhmat(eye_mat)
                except Exception:
                    pass
    hang_arms(rig)
    if v.get("strands"):
        crop_hair_cap(basemesh, [o for o in meshes if (ObjectService.get_object_type(o) or "").lower() == "hair"])
    dg = bpy.context.evaluated_depsgraph_get()

    # baked occlusion: collar on neck, belt line, armpits, inside folds, between fingers, eye sockets and nostrils
    def kslot(o):
        k = classify(o)
        return k, slot_of(o, k, v)
    ao_targets = [o for o in meshes if classify(o) in (K_SKIN, K_CLOTH, K_LEATHER)]
    coat_objs = [o for o in meshes if kslot(o)[1] == 7]
    cards = [o for o in meshes if kslot(o) == (K_HAIR, 5)]           # brows and lashes: alpha cards, not solid
    tops = [o for o in meshes if kslot(o) == (K_CLOTH, 1)]
    def hide_for(o):
        # the coat is optional in game: nothing else is shaded by it; the shirt beneath it is hidden while it bakes
        # boots are hidden for the cloth, whose legs they poke up through from inside
        boots = [b for b in meshes if classify(b) == K_LEATHER] if classify(o) == K_CLOTH else []
        return cards + (tops if kslot(o)[1] == 7 else coat_objs) + boots
    AO = bake_ao(ao_targets, hide_for, lambda o: 2048 if classify(o) == K_SKIN else 1024)

    bones = list(rig.data.bones)
    bidx = {b.name: i for i, b in enumerate(bones)}
    mw_rig = rig.matrix_world
    bone_rec = []
    for b in bones:
        pb = rig.pose.bones[b.name]
        head = mw_rig @ pb.head
        bone_rec.append((b.name, bidx[b.parent.name] if b.parent else -1, G(head)))

    textures, tex_key = [], {}
    def add_tex(img, kind, size, alpha_test=False, post=None):
        if img is None:
            return -1
        key = (bpy.path.abspath(img.filepath), kind, size, post.__name__ if post else "")
        if key in tex_key:
            return tex_key[key]
        try:
            px = image_pixels(img)
        except Exception as e:
            print("  ! texture failed", key[0], e)
            return -1
        if post:
            px = post(px)
        chain = albedo_chain(px, size, alpha_test) if kind == 0 else normal_chain(px, size)
        textures.append((kind, chain))
        tex_key[key] = len(textures) - 1
        print(f"  tex {os.path.basename(key[0])} -> {chain[0].shape[1]}x{chain[0].shape[0]} kind {kind}")
        return tex_key[key]

    # the hair shell's surface (game space), so the skin under its edge can be shaded as cropped hair, not bare scalp
    from mathutils.bvhtree import BVHTree
    hair_bvh = None
    for o in meshes:
        if (ObjectService.get_object_type(o) or "").lower() != "hair":
            continue
        eo_ = o.evaluated_get(dg); me_ = eo_.to_mesh()
        mw_ = o.matrix_world
        hv = [mw_ @ v.co for v in me_.vertices]
        hv = [Vector((-c.x, c.z, -c.y)) for c in hv]
        me_.calc_loop_triangles()
        tris_ = [tuple(t.vertices) for t in me_.loop_triangles]
        hair_bvh = BVHTree.FromPolygons(hv, tris_)
        # per-triangle corner uvs and the hair map's coverage: the shell is a full cap, its alpha decides where hair is
        uvl = me_.uv_layers.active.data
        hair_tuv = [[tuple(uvl[li].uv) for li in t.loops] for t in me_.loop_triangles]
        hair_tri_v = tris_
        hair_v = hv
        hd, _ = find_images(o.material_slots[0].material if o.material_slots else None)
        # widened past the fuzzy edge so the shading runs a little below the hairline, the way cropped hair thins out
        hair_alpha = np.clip(blur(image_pixels(hd)[..., 3].astype(np.float32), 20) * 1.7, 0, 1) if hd is not None else None
        hair_alpha_raw = np.clip(blur(image_pixels(hd)[..., 3].astype(np.float32), 12) * 1.8, 0, 1) if hd is not None else None   # where hair grows (the card map itself is patchy)
        eo_.to_mesh_clear()
        break

    # the brow cards (game space) and their coverage: where the eyebrow hairs root
    brow_src = None
    for o in meshes:
        if (ObjectService.get_object_type(o) or "").lower() != "eyebrows":
            continue
        eo_ = o.evaluated_get(dg); me_ = eo_.to_mesh(); mw_ = o.matrix_world
        bv_ = np.array([(-c.x, c.z, -c.y) for c in (mw_ @ vv.co for vv in me_.vertices)])
        me_.calc_loop_triangles()
        bt_ = np.array([tuple(t.vertices) for t in me_.loop_triangles])
        uvl = me_.uv_layers.active.data
        buv_ = np.array([[tuple(uvl[li].uv) for li in t.loops] for t in me_.loop_triangles])
        bd_, _ = find_images(o.material_slots[0].material if o.material_slots else None)
        if bd_ is not None and len(bt_):
            brow_src = (bv_, bt_, buv_, blur(image_pixels(bd_)[..., 3].astype(np.float32), 2))
        eo_.to_mesh_clear()
        break

    def hair_cover(p):
        """Hair coverage over a skin point: the hair map's alpha at the nearest point of the shell, faded with distance."""
        loc, _, ti, dist = hair_bvh.find_nearest(Vector(p), 0.03)
        if loc is None:
            return 0.0
        fade = min(max((0.022 - dist) / 0.014, 0.0), 1.0)
        if hair_alpha is None or fade <= 0:
            return fade
        a, b, c = (hair_v[k] for k in hair_tri_v[ti])
        v0, v1, v2 = b - a, c - a, loc - a
        d00, d01, d11, d20, d21 = v0.dot(v0), v0.dot(v1), v1.dot(v1), v2.dot(v0), v2.dot(v1)
        den = d00 * d11 - d01 * d01
        if abs(den) < 1e-14:
            return 0.0
        wb = (d11 * d20 - d01 * d21) / den; wc = (d00 * d21 - d01 * d20) / den; wa = 1 - wb - wc
        (ua, va), (ub, vb), (uc, vc) = hair_tuv[ti]
        u = wa * ua + wb * ub + wc * uc; v = wa * va + wb * vb + wc * vc
        h, w = hair_alpha.shape
        x = int(np.clip(u % 1.0 * w, 0, w - 1)); y = int(np.clip((1 - v % 1.0) * h, 0, h - 1))
        return fade * float(hair_alpha[y, x])

    # always-worn clothing (everything but the optional coat), blender world space: the body under it is never seen,
    # and where it pokes through in motion it shows as black patches (its occlusion bake is near black), so it goes
    # (likewise tall boots under the trouser legs, whose shafts poke out through the back of the calf)
    def bvh_of(objs):
        cv, ct = [], []
        for o in objs:
            eo_ = o.evaluated_get(dg); me_ = eo_.to_mesh()
            me_.calc_loop_triangles()
            base = len(cv)
            mw_ = o.matrix_world
            cv += [mw_ @ vv.co for vv in me_.vertices]
            ct += [tuple(base + i for i in t.vertices) for t in me_.loop_triangles]
            eo_.to_mesh_clear()
        return BVHTree.FromPolygons(cv, ct) if ct else None
    worn = [o for o in meshes if classify(o) in (K_CLOTH, K_LEATHER) and slot_of(o, classify(o), v) != 7]
    cloth_bvh = bvh_of(worn)
    legs_bvh = bvh_of([o for o in worn if classify(o) == K_CLOTH and slot_of(o, K_CLOTH, v) == 2])

    def covered(me, co, rot, bvh, vi, inv, tl, ray=0.04, near=0.01, erode=3):
        """Per loop triangle: lies wholly under the surface in bvh (with a margin of `erode` edge rings kept)."""
        nvm = len(me.vertices)
        vnm = np.empty(nvm * 3, dtype=np.float32); me.vertices.foreach_get("normal", vnm)
        vnm = vnm.reshape(-1, 3) @ rot.T
        vnm /= np.maximum(np.linalg.norm(vnm, axis=1, keepdims=True), 1e-8)
        hid = np.zeros(nvm, dtype=bool)
        for i in range(nvm):
            p_, n_ = Vector(co[i]), Vector(vnm[i])
            if bvh.ray_cast(p_ + n_ * 0.001, n_, ray)[0] is not None or bvh.find_nearest(p_, near)[0] is not None:
                hid[i] = True
        ed = np.empty(len(me.edges) * 2, dtype=np.int32); me.edges.foreach_get("vertices", ed); ed = ed.reshape(-1, 2)
        for _ in range(erode):
            bad = ~hid
            spread = np.zeros(nvm, dtype=bool)
            np.logical_or.at(spread, ed[:, 0], bad[ed[:, 1]]); np.logical_or.at(spread, ed[:, 1], bad[ed[:, 0]])
            hid &= ~spread
        return hid[vi[inv[tl].reshape(-1, 3)]].all(1)

    # the eyeballs' centres (game space), the frame the face's age lines are placed in
    eye_c = None
    eye_r = 0.012
    for o in meshes:
        if classify(o) == K_EYE:
            eo = o.evaluated_get(dg); me = eo.to_mesh()
            co = np.empty(len(me.vertices) * 3, dtype=np.float32); me.vertices.foreach_get("co", co)
            eo.to_mesh_clear()
            mw = np.array(o.matrix_world, dtype=np.float32)
            co = co.reshape(-1, 3) @ mw[:3, :3].T + mw[:3, 3]
            Ge = np.column_stack([-co[:, 0], co[:, 2], -co[:, 1]])
            m = Ge[:, 0] < np.median(Ge[:, 0])
            eye_c = (Ge[m].mean(0), Ge[~m].mean(0))
            eye_r = float(np.median(np.linalg.norm(Ge[m] - eye_c[0], axis=1)))
            print(f"  eyes at {eye_c[0].round(3)} {eye_c[1].round(3)}")
            break

    # the face's skin (blender world space) for the eyes: lid occlusion and the tear line
    eb_ = basemesh.evaluated_get(dg); me_s = eb_.to_mesh()
    mws = basemesh.matrix_world
    skin_w = np.array([tuple(mws @ vv.co) for vv in me_s.vertices])
    skin_f = [tuple(pp.vertices) for pp in me_s.polygons]
    skin_bvh = BVHTree.FromPolygons([Vector(c) for c in skin_w], skin_f)
    ek = {}
    for pp in me_s.polygons:
        for ek_ in pp.edge_keys:
            ek[ek_] = ek.get(ek_, 0) + 1
    skin_border = [e for e, c in ek.items() if c == 1]
    eb_.to_mesh_clear()

    materials, submeshes = [], []
    garment_geo = {}
    beard_src = None
    face_src = None
    V_pos, V_nrm, V_uv, V_tan, V_j, V_w, I = [], [], [], [], [], [], []
    vbase = 0
    for o in meshes:
        kind = classify(o)
        eo = o.evaluated_get(dg)
        me = eo.to_mesh(preserve_all_data_layers=True, depsgraph=dg)
        if not me.uv_layers or len(me.polygons) == 0:
            eo.to_mesh_clear()
            continue
        me.calc_loop_triangles()
        try:
            me.calc_tangents()
            has_tan = True
        except Exception:
            has_tan = False
        nl = len(me.loops)
        lv = np.empty(nl, dtype=np.int32); me.loops.foreach_get("vertex_index", lv)
        ln = np.empty(nl * 3, dtype=np.float32); me.corner_normals.foreach_get("vector", ln) if hasattr(me, "corner_normals") else me.loops.foreach_get("normal", ln)
        ln = ln.reshape(-1, 3)
        lt = np.zeros((nl, 3), dtype=np.float32); ls = np.ones(nl, dtype=np.float32)
        if has_tan:
            t = np.empty(nl * 3, dtype=np.float32); me.loops.foreach_get("tangent", t); lt = t.reshape(-1, 3)
            me.loops.foreach_get("bitangent_sign", ls)
        uv = np.empty(nl * 2, dtype=np.float32); me.uv_layers.active.data.foreach_get("uv", uv); uv = uv.reshape(-1, 2)
        co = np.empty(len(me.vertices) * 3, dtype=np.float32); me.vertices.foreach_get("co", co); co = co.reshape(-1, 3)
        if slot_of(o, kind, v) == 7:   # stand the coat off the shirt so it never pokes through
            vn = np.empty(len(me.vertices) * 3, dtype=np.float32); me.vertices.foreach_get("normal", vn)
            co = co + vn.reshape(-1, 3) * 0.012
        mw = np.array(o.matrix_world, dtype=np.float32)  # evaluated mesh is in object space
        co = co @ mw[:3, :3].T + mw[:3, 3]
        rot = mw[:3, :3]
        ln = ln @ rot.T; ln /= np.maximum(np.linalg.norm(ln, axis=1, keepdims=True), 1e-8)
        lt = lt @ rot.T; lt /= np.maximum(np.linalg.norm(lt, axis=1, keepdims=True), 1e-8)
        # skin weights: 4 strongest bone groups per vertex
        gname = {g.index: g.name for g in o.vertex_groups}
        nv = len(me.vertices)
        J = np.zeros((nv, 4), dtype=np.uint8); W = np.zeros((nv, 4), dtype=np.float32)
        for vi, vert in enumerate(me.vertices):
            ws = [(g.weight, bidx[gname[g.group]]) for g in vert.groups if g.group in gname and gname[g.group] in bidx and g.weight > 1e-4]
            ws.sort(reverse=True)
            ws = ws[:4]
            s = sum(w for w, _ in ws)
            if s <= 0:
                ws, s = [(1.0, bidx.get("pelvis", 0))], 1.0
            for k, (w, b) in enumerate(ws):
                J[vi, k] = b; W[vi, k] = w / s
        # unify corners: same vertex + uv + normal -> one output vertex
        key = np.column_stack([lv, np.round(uv * 8192), np.round(ln * 512)]).astype(np.int64)
        uniq, first, inv = np.unique(key, axis=0, return_index=True, return_inverse=True)
        inv = inv.reshape(-1)
        vi = lv[first]
        P = co[vi]; Nn = ln[first]; T = lt[first]; S = ls[first]; UV = uv[first]
        V_pos.append(np.column_stack([-P[:, 0], P[:, 2], -P[:, 1]]))
        V_nrm.append(np.column_stack([-Nn[:, 0], Nn[:, 2], -Nn[:, 1]]))
        V_tan.append(np.column_stack([-T[:, 0], T[:, 2], -T[:, 1], -S]))   # mirror flips the bitangent sign
        V_uv.append(np.column_stack([UV[:, 0], 1 - UV[:, 1]]))
        Wq = np.floor(W[vi] * 255 + 0.5).astype(np.int32)
        Wq[:, 0] += 255 - Wq.sum(1)
        V_j.append(J[vi]); V_w.append(np.clip(Wq, 0, 255).astype(np.uint8))
        nt = len(me.loop_triangles)
        tl = np.empty(nt * 3, dtype=np.int32); me.loop_triangles.foreach_get("loops", tl)
        tm = np.empty(nt, dtype=np.int32); me.loop_triangles.foreach_get("material_index", tm)
        tri = inv[tl].reshape(-1, 3) + vbase
        # metres per uv unit (for woven detail at true thread size), stored x40 in the material flags' top byte
        tp = co[lv[tl]].reshape(-1, 3, 3); tu = uv[tl].reshape(-1, 3, 2)
        d3 = sum(np.linalg.norm(tp[:, a] - tp[:, b], axis=1).sum() for a, b in ((0, 1), (1, 2), (2, 0)))
        d2 = sum(np.linalg.norm(tu[:, a] - tu[:, b], axis=1).sum() for a, b in ((0, 1), (1, 2), (2, 0)))
        uvq = int(np.clip(round(d3 / max(d2, 1e-6) * 40), 1, 255))
        obj_arrays = (V_pos[-1], V_nrm[-1], V_tan[-1], V_uv[-1], V_j[-1], V_w[-1])
        if kind == K_EYE:
            # the lids shade the eyeball: occlusion from the face's skin, cast from every eye vertex, painted into the eye map
            rng_e = np.random.default_rng(4)
            dirs = rng_e.normal(size=(40, 3)); dirs /= np.linalg.norm(dirs, axis=1, keepdims=True)
            occ = np.zeros(len(P), np.float32)
            for i_, (pp, nn_) in enumerate(zip(P, Nn)):
                hits = 0; tot = 0
                for dd in dirs:
                    c_ = float(np.dot(dd, nn_))
                    if c_ <= 0.05:
                        continue
                    tot += c_
                    if skin_bvh.ray_cast(Vector(pp + nn_ * 0.0004), Vector(dd), 0.025)[0] is not None:
                        hits += c_
                occ[i_] = hits / max(tot, 1e-6)
            EAO, _ = raster_attrs(UV, inv[tl].reshape(-1, 3), (1 - 0.8 * occ)[:, None], 1024)
            AO[o.name] = blur(np.clip(EAO[..., 0], 0, 1).astype(np.float32), 4)
            print(f"  eye lid occlusion: mean {1 - occ.mean():.2f}, min {1 - occ.max():.2f}")
        if kind in (K_CLOTH, K_LEATHER) and slot_of(o, kind, v) in (1, 2, 3):
            garment_geo[{1: "shirt", 2: "trousers", 3: "boots"}[slot_of(o, kind, v)]] = (V_pos[-1].copy(), V_j[-1].copy(), V_w[-1].copy(), inv[tl].reshape(-1, 3).copy())
        shells_added = 0
        for mi in np.unique(tm):
            mat = o.material_slots[mi].material if mi < len(o.material_slots) else None
            diff, nrm = find_images(mat)
            size = {K_SKIN: 2048, K_EYE: 1024, K_HAIR: 1024, K_TEETH: 256}.get(kind, 1024)
            alpha = kind == K_HAIR
            if kind == K_SKIN and diff is not None:
                # skin: the normal map carries pores (generated when the skin has none) and the facial-hair mask in alpha
                alb = image_pixels(diff)
                npx = image_pixels(nrm) if nrm is not None else skin_normal_from_albedo(alb)
                npx = resample_pow2(npx, 1024).copy()
                # keep the fine pores, drop the coarse 3-6 mm lumps: in low sun they read as pitted, pocked skin
                nxy = npx[..., :2] * 2 - 1
                for c_ in range(2):
                    nxy[..., c_] = (nxy[..., c_] - 0.75 * blur(nxy[..., c_].astype(np.float32), 5)) * 0.85
                nz_ = np.sqrt(np.clip(1 - (nxy ** 2).sum(-1), 0.05, 1))
                npx[..., :2] = nxy * 0.5 + 0.5; npx[..., 2] = nz_ * 0.5 + 0.5
                hb = bidx.get("head", -1)
                Wh = np.where(J[vi] == hb, W[vi], 0).sum(1)
                Pg = np.column_stack([-P[:, 0], P[:, 2], -P[:, 1]])
                npx[..., 3] = facial_hair_mask(Pg, Wh, UV, inv[tl].reshape(-1, 3), alb, npx.shape[0])
                print(f"  facial hair mask: {np.mean(npx[..., 3] > 0.5) * 100:.2f}% of the skin map")
                # working hands: where the hand and finger bones drive the skin
                handb = [bidx[b] for b in bidx if b.startswith(("hand", "thumb", "index", "middle", "ring", "pinky"))]
                Whand = np.where(np.isin(J[vi], handb), W[vi], 0).sum(1).astype(np.float32)
                HM, _ = raster_attrs(UV, inv[tl].reshape(-1, 3), Whand[:, None], 2048)
                handm = blur(np.clip(HM[..., 0] * 1.4 - 0.2, 0, 1), 3)
                # veins and fingernails: the back of the hand faces out (arms hang, palms in), nails on the last joints
                Pg_h = np.column_stack([-P[:, 0], P[:, 2], -P[:, 1]])
                Ng_h = np.column_stack([-Nn[:, 0], Nn[:, 2], -Nn[:, 1]])
                outw = np.clip(Ng_h[:, 0] * np.sign(Pg_h[:, 0]), 0, 1)
                handonly = [bidx[b] for b in bidx if b.startswith(("hand", "thumb", "index", "middle", "ring", "pinky"))]
                Wh_only = np.where(np.isin(J[vi], handonly), W[vi], 0).sum(1)
                forearm = [bidx[b] for b in bidx if b.startswith("lowerarm")]
                Wfa = np.where(np.isin(J[vi], forearm), W[vi], 0).sum(1)
                distal = [b for b in bidx if b.startswith(("thumb_03", "index_03", "middle_03", "ring_03", "pinky_03"))]
                tipv = np.zeros(len(P), np.float32); nailv = np.zeros(len(P), np.float32)
                for b in distal:
                    wb = np.where(J[vi] == bidx[b], W[vi], 0).sum(1)
                    hd_ = np.array(bone_rec[bidx[b]][2])
                    dd = np.linalg.norm(Pg_h - hd_, axis=1)
                    t_ = np.clip(dd / 0.024, 0, 1) * (wb > 0.3)
                    tipv = np.maximum(tipv, t_)
                    # the nail faces out from the finger's pad: thumb forward-ish, fingers outward
                    face_ = np.clip(Ng_h[:, 2], 0, 1) if b.startswith("thumb") else outw
                    nailv = np.maximum(nailv, wb * np.clip((face_ - 0.4) / 0.3, 0, 1) * np.clip((t_ - 0.35) / 0.25, 0, 1))
                HA_, _ = raster_attrs(UV, inv[tl].reshape(-1, 3), np.column_stack([Wh_only * outw, Wfa, nailv, tipv]).astype(np.float32), 2048)
                hand_mul, hand_h = skinage.hand_detail(HA_, mpt=(uvq / 40.0) / 2048)
                print(f"  hands: veins over {np.mean(HA_[..., 0] > 0.3) * 100:.2f}%, nails {np.mean(HA_[..., 2] > 0.4) * 100:.3f}% of the skin map")
                print(f"  hands: {np.mean(handm > 0.5) * 100:.2f}% of the skin map")
                def weather_hands(px, hm=handm, hmul=hand_mul):
                    if px.shape[0] != hm.shape[0]:
                        return px
                    px = px.copy(); px[..., :3] = np.clip(px[..., :3] * hmul, 0, 1)
                    rgb = px[..., :3]
                    lum = rgb.mean(axis=2)
                    crease = np.clip((blur(lum, 4) - lum) * 5.0 - 0.05, 0, 1)          # knuckle lines, nail folds, palm creases
                    rng = np.random.default_rng(9)
                    grime = blur(rng.random(hm.shape).astype(np.float32), 6)
                    grime = np.clip((grime - grime.mean()) * 5 + 0.5, 0, 1)
                    m = hm[..., None]
                    tan = (rgb * 0.55 + lum[..., None] * 0.45) * np.array([0.86, 0.80, 0.72])   # weathered: duller and browner, not redder (skin lighting adds the warmth)
                    tan = tan * (1 - 0.12 * grime[..., None])
                    dirt = np.array([0.20, 0.13, 0.08]) * (0.7 + 0.6 * grime[..., None])
                    tan = tan * (1 - 0.4 * crease[..., None]) + dirt * 0.4 * crease[..., None]
                    out = px.copy(); out[..., :3] = rgb * (1 - m) + tan * m
                    return out
                post_skin = lambda px: weather_hands(weather_skin(px))
                post_skin.__name__ = "post_skin_h"
                if hair_bvh is not None:
                    above = Pg[:, 1] > Pg[:, 1].max() - 0.32          # head only (hands can come near the hair in the bind pose)
                    sv = np.array([hair_cover(p) if up else 0.0 for p, up in zip(Pg, above)], dtype=np.float32)
                    SM, _ = raster_attrs(UV, inv[tl].reshape(-1, 3), sv[:, None], 2048)
                    scalp = blur(SM[..., 0], 2)
                    print(f"  scalp shading: {np.mean(scalp > 0.5) * 100:.2f}% of the skin map")
                    def post_skin(px, sc=scalp):
                        px = weather_hands(weather_skin(px))
                        if px.shape[0] != sc.shape[0]:
                            return px
                        rng = np.random.default_rng(5)
                        grain = blur(rng.random(sc.shape).astype(np.float32), 1)
                        grain = np.clip((grain - grain.mean()) * 6 + 0.5, 0, 1)
                        h = (sc * (0.55 + 0.45 * grain))[..., None]           # cropped hair over the scalp, ragged at the line
                        rgb = px[..., :3]
                        dark = rgb.mean(axis=2, keepdims=True) * np.array([0.55, 0.47, 0.40]) + 0.012
                        px = px.copy(); px[..., :3] = rgb * (1 - h * 0.8) + dark * h * 0.8
                        return px
                if eye_c is not None:
                    # age lines and sun damage, in the eye frame: colour now, relief into the pore normal map
                    E = (eye_c[0] + eye_c[1]) * 0.5
                    xa = eye_c[1] - eye_c[0]; xa[1] = 0; eh = float(np.linalg.norm(xa)) * 0.5; xa /= max(eh * 2, 1e-6)
                    za = np.cross(xa, np.array([0.0, 1.0, 0.0])); za *= np.sign(za[2]) if za[2] != 0 else 1
                    Ng = np.column_stack([-Nn[:, 0], Nn[:, 2], -Nn[:, 1]])
                    Wn = np.where(J[vi] == bidx.get("neck_01", -1), W[vi], 0).sum(1)
                    A8 = np.column_stack([(Pg - E) @ xa, Pg[:, 1] - E[1], (Pg - E) @ za, Ng, Wh, Wn]).astype(np.float32)
                    F8, _ = raster_attrs(UV, inv[tl].reshape(-1, 3), A8, 2048)
                    age = {"elder": 1.0, "townsman": 0.65, "drifter": 0.6, "rancher": 0.45, "outlaw": 0.35}.get(name, 0.5)
                    med = float(np.median(alb[..., :3].mean(axis=2)))
                    sun = float(np.clip((med - 0.12) / 0.35, 0.3, 1.0))
                    fmul, fh = skinage.face_detail(F8, age, sun, eh)
                    fh = fh + (hand_h if hand_h.shape == fh.shape else resize_to(hand_h, *fh.shape))
                    tilt = garments.height_to_normal_tilt(resize_to(fh, 1024, 1024), (uvq / 40.0) / 1024)
                    npx_pre = npx.copy()
                    keep = npx[..., 3].copy(); npx = detail_normal(npx, tilt, 1024); npx[..., 3] = keep
                    print(f"  face: age {age} sun {sun:.2f}, crease depth to {-fh.min() * 1000:.2f} mm")
                    ps1 = post_skin
                    post_head_base = ps1
                    def post_face(px, fm=fmul, f=ps1):
                        px = f(px)
                        if px.shape[0] != fm.shape[0]:
                            return px
                        px = px.copy(); px[..., :3] = np.clip(px[..., :3] * fm, 0, 1)
                        return px
                    post_skin = post_face
                if o.name in AO:
                    ps0 = post_skin
                    def post_skin_ao(px, ao=AO[o.name], f=ps0):
                        return apply_ao(f(px), ao, 0.85, warm=True)
                    post_skin = post_skin_ao
                    if eye_c is not None:
                        phb = post_head_base
                        def post_head_ao(px, ao=AO[o.name], f=phb):
                            return apply_ao(f(px), ao, 0.85, warm=True)
                        post_head_base = post_head_ao
                # roughness in the body map's alpha: working hands dry and matte, the rest a little less so
                ps_r = post_skin
                def post_skin_rough(px, f=ps_r, hm=handm):
                    px = f(px)
                    if px.shape[0] != hm.shape[0]:
                        return px
                    px = px.copy(); px[..., 3] = np.clip(0.52 + 0.16 * hm, 0, 1)
                    return px
                ta = add_tex(diff, 0, size, False, post_skin_rough)
                textures.append((1, normal_chain(npx, 1024)))
                tb = len(textures) - 1
                flags = (slot_of(o, kind, v) << 8) | 0x40
                materials.append((kind, ta, tb, 0.48, flags))
                keep_t = tm == mi
                if cloth_bvh is not None:
                    gone = covered(me, co, rot, cloth_bvh, vi, inv, tl)
                    print(f"  body under clothes: {np.sum(gone & keep_t)} of {np.sum(keep_t)} triangles dropped")
                    keep_t = keep_t & ~gone
                head_t = None
                if eye_c is not None:
                    # ---- the head gets a texture of its own: its uv island stretched over a full map, so the face has
                    # about four times the texels of its corner of the body atlas, filled with detail made at that size
                    Lt = inv[tl].reshape(-1, 3)
                    nloc = len(uniq)
                    lab = np.arange(nloc)
                    ts = Lt[tm == mi]
                    for _ in range(2000):                                  # connected uv islands (label propagation)
                        mn = np.minimum(np.minimum(lab[ts[:, 0]], lab[ts[:, 1]]), lab[ts[:, 2]])
                        new = lab.copy()
                        for c_ in range(3):
                            np.minimum.at(new, ts[:, c_], mn)
                        new = new[new]
                        if np.array_equal(new, lab):
                            break
                        lab = new
                    tip = int(np.argmax(np.where(Wh > 0.5, Pg[:, 2], -1e9)))
                    isl = lab == lab[tip]
                    head_t = isl[Lt].all(1) & keep_t
                    print(f"  head island: {int(isl.sum())} verts, {int(head_t.sum())} tris, {np.mean(isl[Wh > 0.5]) * 100:.0f}% of the head-bone skin")
                    HR = 2048
                    pad = 6.0 / 2048
                    u0, v0 = UV[isl].min(0) - pad
                    u1, v1 = UV[isl].max(0) + pad
                    UVh = UV.copy()
                    UVh[isl, 0] = (UV[isl, 0] - u0) / (u1 - u0)
                    UVh[isl, 1] = (UV[isl, 1] - v0) / (v1 - v0)
                    V_uv[-1][isl, 0] = UVh[isl, 0]
                    V_uv[-1][isl, 1] = 1 - UVh[isl, 1]
                    def from_atlas(img, res=HR):
                        h_, w_ = img.shape[:2]
                        t_ = (np.arange(res) + 0.5) / res
                        fx_ = (u0 + t_ * (u1 - u0)) * w_ - 0.5
                        fy_ = (1 - (v1 - t_ * (v1 - v0))) * h_ - 0.5
                        y0_ = np.clip(np.floor(fy_).astype(int), 0, h_ - 1); y1_ = np.clip(y0_ + 1, 0, h_ - 1); wy = np.clip(fy_ - y0_, 0, 1)
                        x0_ = np.clip(np.floor(fx_).astype(int), 0, w_ - 1); x1_ = np.clip(x0_ + 1, 0, w_ - 1); wx = np.clip(fx_ - x0_, 0, 1)
                        a_ = img[y0_] * (1 - wy)[:, None, None] + img[y1_] * wy[:, None, None]
                        return (a_[:, x0_] * (1 - wx)[None, :, None] + a_[:, x1_] * wx[None, :, None]).astype(np.float32)
                    ht = Lt[head_t]
                    tp3 = co[vi[ht]]; tuv = UV[ht]
                    d3 = sum(np.linalg.norm(tp3[:, a] - tp3[:, b], axis=1).sum() for a, b in ((0, 1), (1, 2), (2, 0)))
                    d2 = sum(np.linalg.norm(tuv[:, a] - tuv[:, b], axis=1).sum() for a, b in ((0, 1), (1, 2), (2, 0)))
                    mpu = d3 / max(d2, 1e-9)                              # metres per atlas uv unit, over the head
                    mu, mv = mpu * (u1 - u0) / HR, mpu * (v1 - v0) / HR
                    F8h, covh = raster_attrs(UVh, ht, A8, HR)
                    covh = covh.astype(np.float32)
                    fmul_h, fh_h = skinage.face_detail(F8h, age, sun, eh)
                    smul, sh_h, srough = skinage.skin_detail(F8h, covh, age, sun, eh, mu, mv)
                    base_px = post_head_base(image_pixels(diff))
                    hpx = from_atlas(resample_pow2(base_px, 2048))
                    hpx[..., :3] = np.clip(hpx[..., :3] * fmul_h * smul, 0, 1)
                    hpx[..., 3] = srough
                    hh = fh_h + sh_h
                    gr_, gc_ = np.gradient(hh)
                    nh = from_atlas(npx_pre)
                    nh[..., :2] = (nh[..., :2] - 0.5) * 0.7 + 0.5          # the atlas pores, upsampled, are soft lumps here
                    n3 = nh[..., :3] * 2 - 1
                    n3[..., 0] += -gc_ / mu; n3[..., 1] += gr_ / mv
                    n3 /= np.maximum(np.linalg.norm(n3, axis=2, keepdims=True), 1e-6)
                    nh[..., :3] = n3 * 0.5 + 0.5
                    hmask = facial_hair_mask(Pg, Wh, UVh, ht, from_atlas(alb), HR)
                    nh[..., 3] = hmask
                    textures.append((0, albedo_chain(hpx, HR, False))); ta_h = len(textures) - 1
                    textures.append((1, normal_chain(nh, HR))); tb_h = len(textures) - 1
                    uvq_h = int(np.clip(round(mpu * math.sqrt((u1 - u0) * (v1 - v0)) * 40), 1, 255))
                    flags_h = (slot_of(o, kind, v) << 8) | 0x40 | (uvq_h << 24)    # 0x40: roughness in the albedo's alpha
                    print(f"  head map: {HR}px over {(u1 - u0) * 2048:.0f}x{(v1 - v0) * 2048:.0f} atlas texels, "
                          f"{mu * 1000:.2f}x{mv * 1000:.2f} mm/texel, rough {srough[covh > 0].min():.2f}..{srough[covh > 0].max():.2f}")
                    keep_t = keep_t & ~head_t
                sel = tri[keep_t].reshape(-1)
                submeshes.append((len(materials) - 1, len(I) and sum(len(x) for x in I), len(sel)))
                I.append(sel.astype(np.uint32))
                if head_t is not None:
                    materials.append((kind, ta_h, tb_h, 0.48, flags_h))
                    sel = tri[head_t].reshape(-1)
                    submeshes.append((len(materials) - 1, len(I) and sum(len(x) for x in I), len(sel)))
                    I.append(sel.astype(np.uint32))
                    # beard shells: three copies of the bearded skin standing off it, which the shader cuts into strands
                    # as long as the character's growth allows (stubble reaches the first, a full beard all three)
                    vx = np.clip((UVh[:, 0] * HR).astype(int), 0, HR - 1); vy = np.clip(((1 - UVh[:, 1]) * HR).astype(int), 0, HR - 1)
                    vmask = np.where(isl, hmask[vy, vx], 0.0)
                    bt = head_t & (vmask[Lt] > 0.02).any(1)
                    gp, gn, gt, guv, gj, gw = obj_arrays
                    beard_src = (gp.copy(), gn.copy(), gj.copy(), gw.copy(), Lt[bt].copy(), UVh.copy(), hmask.copy())
                    face_src = (gp.copy(), gn.copy(), gj.copy(), gw.copy(), Lt[head_t].copy(), UVh.copy(), hmask.copy())
                    nv_o = len(gp)
                    for k_ in (1, 2, 3):
                        V_pos.append(gp + gn * (0.0016 * k_)); V_nrm.append(gn); V_tan.append(gt); V_uv.append(guv); V_j.append(gj); V_w.append(gw)
                        base_k = vbase + nv_o * (1 + shells_added)
                        shells_added += 1
                        materials.append((kind, ta_h, tb_h, 0.6, flags_h | (k_ << 4)))
                        sk = (tri[bt] - vbase + base_k).reshape(-1)
                        submeshes.append((len(materials) - 1, len(I) and sum(len(x) for x in I), len(sk)))
                        I.append(sk.astype(np.uint32))
                    print(f"  beard shells: 3 x {int(bt.sum())} tris")
                continue
            coat = slot_of(o, kind, v) == 7
            brows = (ObjectService.get_object_type(o) or "").lower() == "eyebrows"
            post_a, post_n = (thin_brows if brows else None), None
            if coat:
                arms = [bidx[b] for b in bidx if b.startswith(("upperarm", "lowerarm", "hand", "thumb", "index", "middle", "ring", "pinky"))]
                armW_ = np.where(np.isin(J[vi], arms), W[vi], 0).sum(1)
                pelvis_y = bone_rec[bidx["pelvis"]][2][1]
                Pg_ = np.column_stack([-P[:, 0], P[:, 2], -P[:, 1]])
                pe = [ek for poly in me.polygons for ek in poly.edge_keys]
                G_ = garment_maps(Pg_, UV, inv[tl].reshape(-1, 3), vi, pe, armW_, pelvis_y + 0.03, pelvis_y - 0.13)
                print(f"  coat tailoring: {G_['n']} buttons")
                def coat_albedo(px, G=G_): return tailor_albedo(broadcloth_albedo(px), G)
                def coat_normal(px, G=G_): return tailor_normal(broadcloth_normal(px), G)
                post_a, post_n = coat_albedo, coat_normal
            gtype = garment_type(o, kind, slot_of(o, kind, v)) if kind in (K_CLOTH, K_LEATHER) else None
            gen_normal = None
            if gtype:
                GR = 1024
                Pg_ = np.column_stack([-P[:, 0], P[:, 2], -P[:, 1]])
                pe_ = [ek for poly in me.polygons for ek in poly.edge_keys]
                Pm, Em, Sm, Cm = garment_fields(Pg_, UV, inv[tl].reshape(-1, 3), vi, pe_, GR)
                joints = {bn: np.array(hd, dtype=np.float32) for bn, _, hd in bone_rec}
                lum_, hgt_ = garments.detail(gtype, Pm, Em, Sm, Cm, joints, seed=len(materials) + 3)
                tilt_ = garments.height_to_normal_tilt(hgt_, (uvq / 40.0) / GR)
                print(f"  {gtype}: detail lum {lum_[Cm].min():.2f}..{lum_[Cm].max():.2f}, relief {hgt_[Cm].min() * 1000:.1f}..{hgt_[Cm].max() * 1000:.1f} mm")
                pa1 = post_a
                def post_detail(px, f=pa1, lm=lum_):
                    return detail_albedo(f(px) if f else px, lm, lm.shape[0])
                post_a = post_detail
                pn1 = post_n
                def post_dnorm(px, f=pn1, tl_=tilt_):
                    return detail_normal(f(px) if f else px, tl_, tl_[0].shape[0])
                post_n = post_dnorm
                if nrm is None:
                    gen_normal = detail_normal(None, tilt_, GR)
            if o.name in AO:
                pa0 = post_a
                def post_ao(px, ao=AO[o.name], f=pa0, st=0.8 if kind == K_LEATHER else 0.9):
                    return apply_ao(f(px) if f else px, ao, st)
                post_a = post_ao
            ta = add_tex(diff, 0, size, alpha, post_a)
            tb = add_tex(nrm, 1, min(size, 1024), False, post_n)
            if gen_normal is not None:
                textures.append((1, normal_chain(gen_normal, 1024)))
                tb = len(textures) - 1
            rough = {K_SKIN: 0.48, K_EYE: 0.08, K_HAIR: 0.5, K_CLOTH: 0.86, K_LEATHER: 0.55, K_TEETH: 0.3}[kind]
            flags = ((1 | 2) if alpha else 0) | (slot_of(o, kind, v) << 8) | (uvq << 24)
            if coat:
                # two cuts of the coat: the long duster (variant 0) and a hip-length jacket (variant 1, triangles above the hip)
                tsel = tri[tm == mi]
                yg = P[:, 2]                                  # blender z = game y, for this object's vertices
                hip = bone_rec[bidx["pelvis"]][2][1] - 0.13
                keep = (yg[tsel - vbase] > hip).all(axis=1)
                # waistcoat (variant 2): no sleeves, ends at the belt
                arms = [bidx[b] for b in bidx if b.startswith(("upperarm", "lowerarm", "hand", "thumb", "index", "middle", "ring", "pinky"))]
                armW = np.where(np.isin(J[vi], arms), W[vi], 0).sum(1)
                waist = bone_rec[bidx["pelvis"]][2][1] + 0.03
                lv_ = tsel - vbase
                vest = (yg[lv_] > waist).all(axis=1) & (armW[lv_] < 0.25).all(axis=1)
                for bits, part in ((1, tsel), (2, tsel[keep]), (4, tsel[vest])):
                    materials.append((kind, ta, tb, rough, flags | (bits << 16)))
                    sel = part.reshape(-1)
                    submeshes.append((len(materials) - 1, len(I) and sum(len(x) for x in I), len(sel)))
                    I.append(sel.astype(np.uint32))
                print(f"  coat: long {len(tsel)} tris, jacket {int(keep.sum())} tris (hem at {hip:.2f} m), waistcoat {int(vest.sum())} tris")
                continue
            materials.append((kind, ta, tb, rough, flags))
            keep_t = tm == mi
            if kind == K_LEATHER and legs_bvh is not None:
                gone = covered(me, co, rot, legs_bvh, vi, inv, tl, ray=0.03, near=0.02, erode=2)
                print(f"  boots under the trouser legs: {np.sum(gone & keep_t)} of {np.sum(keep_t)} triangles dropped")
                keep_t = keep_t & ~gone
            sel = tri[keep_t].reshape(-1)
            submeshes.append((len(materials) - 1, len(I) and sum(len(x) for x in I), len(sel)))
            I.append(sel.astype(np.uint32))
            if kind == K_HAIR and slot_of(o, kind, v) == 4:
                # three shells over the hair, 2 mm apart: the shader cuts each into tapering tufts (fur-shell style),
                # so the cut hair has depth and a broken silhouette instead of reading as one smooth cap
                gp, gn, gt, guv, gj, gw = obj_arrays
                nv_o = len(gp)
                for k in (1, 2, 3):
                    V_pos.append(gp + gn * (0.002 * k)); V_nrm.append(gn); V_tan.append(gt); V_uv.append(guv); V_j.append(gj); V_w.append(gw)
                    base_k = vbase + nv_o * (1 + shells_added)
                    shells_added += 1
                    materials.append((kind, ta, tb, rough, flags | (k << 4)))
                    sk = (tri[tm == mi] - vbase + base_k).reshape(-1)
                    submeshes.append((len(materials) - 1, len(I) and sum(len(x) for x in I), len(sk)))
                    I.append(sk.astype(np.uint32))
                print(f"  hair shells: 3 x {len(sel) // 3} tris")
        vbase += len(uniq) * shells_added
        print(f"  {o.name}: {uvq / 40:.2f} m/uv, kind {kind}, {len(uniq)} verts, {nt} tris, mats {[ (m.name if m else None) for m in [s.material for s in o.material_slots]]}")
        vbase += len(uniq)
        eo.to_mesh_clear()

    # modelled gear on the clothes: braces, buttons, spurs (tools/gear.py), skinned from the garment beneath
    if v.get("gear") and garment_geo:
        from mathutils.kdtree import KDTree
        surf = {k: gear.Surface(g[0], g[3]) for k, g in garment_geo.items()}
        bones_g = {bn: np.array(hd, dtype=np.float64) for bn, _, hd in bone_rec}
        built = gear.build(surf, bones_g, bones_g["pelvis"][1] + 0.03, want=v["gear"])
        for key, (part, (alb, nrmap), gkind, grough) in built.items():
            P_, N_, UV_, T_, F_ = part.arrays()
            src = garment_geo[part.on]
            kd = KDTree(len(src[0]))
            for i_, pp in enumerate(src[0]):
                kd.insert(Vector(pp), i_)
            kd.balance()
            near = np.array([kd.find(Vector(pp))[1] for pp in P_])
            textures.append((0, albedo_chain(alb, alb.shape[0], False)))
            ta_g = len(textures) - 1
            tb_g = -1
            if nrmap is not None:
                textures.append((1, normal_chain(nrmap, nrmap.shape[0])))
                tb_g = len(textures) - 1
            materials.append((gkind, ta_g, tb_g, grough, (8 << 8) | (40 << 24)))
            V_pos.append(P_.astype(np.float32)); V_nrm.append(N_.astype(np.float32)); V_uv.append(UV_.astype(np.float32))
            V_tan.append(T_.astype(np.float32)); V_j.append(src[1][near]); V_w.append(src[2][near])
            sel = (F_ + vbase).reshape(-1).astype(np.uint32)
            submeshes.append((len(materials) - 1, len(I) and sum(len(x) for x in I), len(sel)))
            I.append(sel)
            vbase += len(P_)
            print(f"  gear {key}: {len(P_)} verts, {len(F_)} tris on the {part.on}")

    # tear line: a thin wet strip along each lower lid, between the lid's margin and the eyeball
    if eye_c is not None and skin_border:
        hb = bidx.get("head", 0)
        for ec in eye_c:
            cw = np.array([-ec[0], -ec[2], ec[1]])                            # game -> blender world
            # where the lower lid's skin starts to cover the eyeball, round the lower arc: that line is the lid margin
            fwd = np.array([0, -1.0, 0]); rt = np.array([1.0, 0, 0]); upv = np.array([0, 0, 1.0])
            sph = lambda phi, th: cw + eye_r * (math.cos(phi) * fwd + math.sin(phi) * (math.cos(th) * rt + math.sin(th) * upv))
            qs, ms = [], []
            for th in np.radians(np.linspace(200, 340, 26)):
                hit = None
                for phi in np.radians(np.arange(8, 75, 1.0)):
                    sp_ = sph(phi, th)
                    if skin_bvh.ray_cast(Vector(sp_ + fwd * 0.0003), Vector(fwd), 0.006)[0] is not None:
                        hit = phi; break
                if hit is None:
                    continue
                qs.append(sph(hit + math.radians(1.5), th) + fwd * 0.0004)      # tucked just under the lid's edge
                ms.append(sph(hit - math.radians(5), th) + fwd * 0.00025)       # out on the eyeball
            print(f"  tear line: {len(qs)} margin points round this eye (radius {eye_r * 1000:.1f} mm)")
            if len(qs) < 6:
                continue
            q = np.array(qs); m_ = np.array(ms)
            G_ = lambda a: np.column_stack([-a[:, 0], a[:, 2], -a[:, 1]])
            A_, B_ = G_(q + (q - cw) * 0.0), G_(m_)
            k_ = len(A_)
            Pq = np.empty((k_ * 2, 3), np.float32); Pq[0::2] = A_; Pq[1::2] = B_
            up_ = (A_ + B_) * 0.5 - G_(cw[None])[0]
            up_ = up_ / np.linalg.norm(up_, axis=1, keepdims=True)
            Nq = np.repeat(up_, 2, axis=0).astype(np.float32)
            UVq = np.zeros((k_ * 2, 2), np.float32); UVq[1::2, 0] = 1; UVq[:, 1] = np.repeat(np.linspace(0, 1, k_), 2)
            tg_ = np.gradient(A_, axis=0); tg_ /= np.maximum(np.linalg.norm(tg_, axis=1, keepdims=True), 1e-9)
            Tq = np.column_stack([np.repeat(tg_, 2, axis=0), np.ones(k_ * 2)]).astype(np.float32)
            Fq = []
            for i_ in range(k_ - 1):
                a_ = i_ * 2
                Fq += [(a_, a_ + 1, a_ + 3), (a_, a_ + 3, a_ + 2)]
            Fq = np.array(Fq)
            if np.dot(np.cross(Pq[1] - Pq[0], Pq[3] - Pq[0]), Nq[0]) > 0:        # clockwise seen from outside
                Fq = Fq[:, [0, 2, 1]]
            if "tear" not in tex_key:
                wet = np.zeros((16, 16, 4), np.float32); wet[..., :3] = (0.78, 0.6, 0.56); wet[..., 3] = 1
                textures.append((0, albedo_chain(wet, 16, False))); tex_key["tear"] = len(textures) - 1
                materials.append((K_EYE, tex_key["tear"], -1, 0.05, 2 | (6 << 8) | (40 << 24)))
                tear_mat = len(materials) - 1
            V_pos.append(Pq); V_nrm.append(Nq); V_uv.append(UVq); V_tan.append(Tq)
            V_j.append(np.tile(np.array([hb, 0, 0, 0], np.uint8), (k_ * 2, 1))); V_w.append(np.tile(np.array([255, 0, 0, 0], np.uint8), (k_ * 2, 1)))
            sel = (Fq + vbase).reshape(-1).astype(np.uint32)
            submeshes.append((tear_mat, len(I) and sum(len(x) for x in I), len(sel)))
            I.append(sel)
            vbase += k_ * 2
            print(f"  tear line: {k_} points along the lower lid")

    # individual hairs over the cap (version 3 files): polylines the game builds into camera-facing ribbons
    strand_chunk = None
    s_groups, s_recs = [], []
    if v.get("strands") and hair_bvh is not None:
        t0 = time.time()
        sp, sn, sr = strands.grow_hair(np.array([tuple(c) for c in hair_v]), np.array(hair_tri_v), np.array(hair_tuv),
                                       hair_alpha_raw, hair_bvh, seed=len(name) * 31 + 7, **v["strands"])
        textures.append((0, albedo_chain(strands.strand_texture(), 64, False)))
        flags_s = 2 | 0x80 | (4 << 8) | (40 << 24)
        materials.append((K_HAIR, len(textures) - 1, -1, 0.5, flags_s))
        hb = bidx.get("head", 0)
        st = np.dtype([("p", "<f4", (sp.shape[1], 3)), ("n", "<f4", 3), ("j", "u1", 4), ("w", "u1", 4), ("hw", "<f4"), ("r", "<f4")])
        rec = np.zeros(len(sp), dtype=st)
        rec["p"] = sp; rec["n"] = sn; rec["j"][:, 0] = hb; rec["w"][:, 0] = 255; rec["hw"] = 0.0002; rec["r"] = sr
        s_groups.append((len(materials) - 1, sum(len(r) for r in s_recs), len(rec))); s_recs.append(rec)
        lens = np.linalg.norm(np.diff(sp, axis=1), axis=2).sum(1)
        print(f"  hair strands: {len(sp)} x {sp.shape[1]} points, length {np.percentile(lens, 5) * 100:.1f}..{np.percentile(lens, 95) * 100:.1f} cm ({time.time() - t0:.0f} s)")

    if v.get("strands") and brow_src is not None:
        bv_, bt_, buv_, ba_ = brow_src
        bvh_br = BVHTree.FromPolygons([Vector(p) for p in bv_], [tuple(int(i) for i in t) for t in bt_])
        sp, sn, sr = strands.grow_brows(bv_, bt_, buv_, ba_, bvh_br, seed=len(name) * 13 + 1)
        if len(sp):
            if not s_recs:
                textures.append((0, albedo_chain(strands.strand_texture(), 64, False)))
            materials.append((K_HAIR, len(textures) - 1, -1, 0.5, 2 | 0x80 | (5 << 8) | (40 << 24)))
            P_h = s_recs[0].dtype["p"].shape[0] if s_recs else sp.shape[1]
            q = np.linspace(0, sp.shape[1] - 1, P_h)
            sp = np.stack([np.stack([np.interp(q, np.arange(sp.shape[1]), sp[i, :, a]) for a in range(3)], -1) for i in range(len(sp))]).astype(np.float32)
            st = np.dtype([("p", "<f4", (P_h, 3)), ("n", "<f4", 3), ("j", "u1", 4), ("w", "u1", 4), ("hw", "<f4"), ("r", "<f4")])
            rec = np.zeros(len(sp), dtype=st)
            rec["p"] = sp; rec["n"] = sn; rec["j"][:, 0] = bidx.get("head", 0); rec["w"][:, 0] = 255; rec["hw"] = 0.00009; rec["r"] = sr
            s_groups.append((len(materials) - 1, sum(len(r) for r in s_recs), len(rec))); s_recs.append(rec)
            print(f"  brow strands: {len(sp)}")
    if v.get("strands") and beard_src is not None:
        # the beard as hairs: drawn when the character wears a full beard (the shells give stubble)
        t0 = time.time()
        bv, bn_, bj, bw_, btri, buv, bmask = beard_src
        from mathutils.bvhtree import BVHTree
        bvh_b = BVHTree.FromPolygons([Vector(p) for p in bv], [tuple(int(i) for i in t) for t in btri])
        sp, sn, sr, rt = strands.grow_beard(bv, bn_, btri, buv, bmask, bvh_b, count=26000, seed=len(name) * 17 + 3)
        if len(sp):
            if not s_recs:
                textures.append((0, albedo_chain(strands.strand_texture(), 64, False)))
            materials.append((K_HAIR, len(textures) - 1, -1, 0.5, 2 | 0x80 | (0 << 8) | (40 << 24)))
            st = np.dtype([("p", "<f4", (sp.shape[1], 3)), ("n", "<f4", 3), ("j", "u1", 4), ("w", "u1", 4), ("hw", "<f4"), ("r", "<f4")])
            rec = np.zeros(len(sp), dtype=st)
            rec["p"] = sp; rec["n"] = sn; rec["j"] = bj[rt[:, 0]]; rec["w"] = bw_[rt[:, 0]]; rec["hw"] = 0.00022; rec["r"] = sr
            if s_recs and s_recs[0].dtype["p"].shape != st["p"].shape:      # one point count per file: pad to the hair's
                P_h = s_recs[0].dtype["p"].shape[0]
                q = np.linspace(0, sp.shape[1] - 1, P_h)
                sp2 = np.stack([np.stack([np.interp(q, np.arange(sp.shape[1]), sp[:, :, a][i]) for a in range(3)], -1) for i in range(len(sp))]).astype(np.float32)
                rec2 = np.zeros(len(sp), dtype=s_recs[0].dtype)
                for f_ in ("n", "j", "w", "hw", "r"):
                    rec2[f_] = rec[f_]
                rec2["p"] = sp2; rec = rec2
            s_groups.append((len(materials) - 1, sum(len(r) for r in s_recs), len(rec))); s_recs.append(rec)
            print(f"  beard strands: {len(sp)} ({time.time() - t0:.0f} s)")
    if v.get("strands") and face_src is not None:
        # vellus: fine pale down over the bare face and ears, seen as a soft fuzz where light grazes the outline
        fv, fn_, fj, fw_, ftri, fuv, fmask = face_src
        bvh_f = BVHTree.FromPolygons([Vector(p) for p in fv], [tuple(int(i) for i in t) for t in ftri])
        down = np.clip(1.0 - fmask * 3.0, 0, 1).astype(np.float32)
        sp, sn, sr, rt = strands.grow_beard(fv, fn_, ftri, fuv, down, bvh_f, count=9000, seed=len(name) * 7 + 5,
                                            length=(0.0012, 0.0026), chin_len=0.0026, clump=0.0)
        if len(sp):
            vt_ = strands.strand_texture()
            vt_[..., :3] *= np.array([0.80, 0.66, 0.55])
            textures.append((0, albedo_chain(vt_, 64, False)))
            materials.append((K_HAIR, len(textures) - 1, -1, 0.5, 2 | 0x80 | (9 << 8) | (40 << 24)))
            P_h = s_recs[0].dtype["p"].shape[0] if s_recs else sp.shape[1]
            q = np.linspace(0, sp.shape[1] - 1, P_h)
            sp = np.stack([np.stack([np.interp(q, np.arange(sp.shape[1]), sp[i, :, a]) for a in range(3)], -1) for i in range(len(sp))]).astype(np.float32)
            st = np.dtype([("p", "<f4", (P_h, 3)), ("n", "<f4", 3), ("j", "u1", 4), ("w", "u1", 4), ("hw", "<f4"), ("r", "<f4")])
            rec = np.zeros(len(sp), dtype=st)
            rec["p"] = sp; rec["n"] = sn; rec["j"] = fj[rt[:, 0]]; rec["w"] = fw_[rt[:, 0]]; rec["hw"] = 0.00004; rec["r"] = sr
            s_groups.append((len(materials) - 1, sum(len(r) for r in s_recs), len(rec))); s_recs.append(rec)
            print(f"  vellus: {len(sp)}")
    if s_recs:
        strand_chunk = (sum(len(r) for r in s_recs), s_recs[0].dtype["p"].shape[0], s_groups, np.concatenate(s_recs))

    pos = np.concatenate(V_pos).astype(np.float32)
    print(f"  height {pos[:, 1].max() - pos[:, 1].min():.3f} m, {len(pos)} verts, {sum(len(x) for x in I) // 3} tris, {len(textures)} textures")
    os.makedirs(OUT, exist_ok=True)
    path = os.path.join(OUT, name + ".chr")
    with open(path, "wb") as f:
        f.write(b"SRCH" + struct.pack("<7I", 3 if strand_chunk else 1, len(bone_rec), len(textures), len(materials), len(submeshes), len(pos), sum(len(x) for x in I)))
        for bn, par, head in bone_rec:
            f.write(struct.pack("<32si3f", bn.encode()[:31], par, *head))
        for kind, chain in textures:
            f.write(struct.pack("<4I", chain[0].shape[1], chain[0].shape[0], len(chain), kind))
            for m in chain:
                f.write(np.ascontiguousarray(m).tobytes())
        for m in materials:
            f.write(struct.pack("<Iiifi", *m))
        for s in submeshes:
            f.write(struct.pack("<3I", *s))
        vt = np.dtype([("p", "<f4", 3), ("n", "<f4", 3), ("uv", "<f4", 2), ("t", "<f4", 4), ("j", "u1", 4), ("w", "u1", 4)])
        arr = np.empty(len(pos), dtype=vt)
        arr["p"] = pos; arr["n"] = np.concatenate(V_nrm); arr["uv"] = np.concatenate(V_uv); arr["t"] = np.concatenate(V_tan)
        arr["j"] = np.concatenate(V_j); arr["w"] = np.concatenate(V_w)
        f.write(arr.tobytes())
        f.write(np.concatenate(I).astype("<u4").tobytes())
        if strand_chunk:
            ns, npt, groups, rec = strand_chunk
            f.write(struct.pack("<2I", 0, 0))                    # no clips, no markers
            f.write(struct.pack("<3I", ns, npt, len(groups)))
            for g in groups:
                f.write(struct.pack("<3I", *g))
            f.write(rec.tobytes())
    print("wrote", path, os.path.getsize(path) // 1024, "KB")


for name, v in VARIANTS.items():
    if ONLY and name not in ONLY:
        continue
    print("==", name)
    export(name, v)
