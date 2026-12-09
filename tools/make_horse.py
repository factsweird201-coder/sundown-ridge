# Converts the Sketchfab "Horse" by henrysteve973 (CC BY 4.0, third_party/horse) into the game's
# skinned format, with its animation clips baked to model-space bone poses.
#   ~/Applications/Blender.app/Contents/MacOS/Blender -b --factory-startup -P tools/make_horse.py -- <out dir>
# Blender is only used for its bundled numpy and PNG decoding; the glTF is read directly.
#
# Output: <out dir>/horse.chr, the .chr layout of tools/make_humans.py with version 2, plus after the indices:
#   u32 clips, markers
#   clips:     char name[32]; u32 frames; f32 fps; u32 loop; then frames x bones x f32 (quat[4], pos[3]):
#              each bone's skinning transform, bind-pose game space -> posed game space (rotation, then translation)
#   markers:   char name[32]; i32 bone; f32 pos[3]                 (bind-pose game space)
# The bind pose is the artist's mesh pose; head[] is each joint's position in it. Quaternions are for column
# vectors (x, y, z, w); positions in metres. Markers name rider/rein/hit points on a bone, in bind space.
# Material flags: bits 16-17 = coat variant (1 only on variant 0 "paint", 2 only on variant 1 "solid").
import sys, os, json, struct, math, subprocess, tempfile
import numpy as np
import bpy

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SRC = os.path.join(ROOT, "third_party", "horse")
argv = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
OUT = argv[0] if argv else os.path.join(ROOT, "build", "data", "chars")
FPS = 30.0

K_SKIN, K_EYE, K_HAIR, K_CLOTH, K_LEATHER, K_TEETH, K_COAT, K_METAL = range(8)
SS_BODY, SS_SADDLE, SS_BRIDLE, SS_SHOES, SS_HAIR, SS_EYES = 0, 1, 2, 3, 4, 6

CLIPS = [  # glTF name (after "Skeleton|"), game name, loop
    ("1 Ilde", "idle", 1), ("2 Ilde", "idle2", 1), ("3 Ilde", "idle3", 1), ("6 Eat", "eat", 1), ("4 Attack_1", "rear1", 0), ("5 Attack_2", "rear2", 0),
    ("Walk", "walk", 1), ("Walk_L", "walk_l", 1), ("Walk_R", "walk_r", 1),
    ("Gallop", "gallop", 1), ("Gallop_L", "gallop_l", 1), ("Gallop_R", "gallop_r", 1),
    ("Run_Stop", "stop", 0), ("Death", "death", 0), ("Buck_1", "buck1", 0), ("Buck_2", "buck2", 0),
    ("Buck_3", "buck3", 0), ("Arise", "arise", 0), ("Swim", "swim", 1), ("Jump_Run", "jump", 0),
]

# ------------------------------------------------------------------ glTF access
g = json.load(open(os.path.join(SRC, "scene.gltf")))
binary = open(os.path.join(SRC, g["buffers"][0]["uri"]), "rb").read()
CT = {5120: np.int8, 5121: np.uint8, 5122: np.int16, 5123: np.uint16, 5125: np.uint32, 5126: np.float32}
NC = {"SCALAR": 1, "VEC2": 2, "VEC3": 3, "VEC4": 4, "MAT4": 16}


def acc(i):
    a = g["accessors"][i]
    bv = g["bufferViews"][a["bufferView"]]
    dt = np.dtype(CT[a["componentType"]])
    n = NC[a["type"]]
    off = bv.get("byteOffset", 0) + a.get("byteOffset", 0)
    stride = bv.get("byteStride", dt.itemsize * n)
    raw = np.frombuffer(binary, dtype=np.uint8, count=stride * (a["count"] - 1) + dt.itemsize * n, offset=off)
    out = np.lib.stride_tricks.as_strided(raw, shape=(a["count"], dt.itemsize * n), strides=(stride, 1)).copy()
    out = out.view(dt).reshape(a["count"], n)
    if a.get("normalized"):
        out = out.astype(np.float32) / np.iinfo(dt).max
    return out


nodes = g["nodes"]
parent = {}
for i, nd in enumerate(nodes):
    for c in nd.get("children", []):
        parent[c] = i


def quat_mat(q):
    x, y, z, w = q
    return np.array([[1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)],
                     [2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)],
                     [2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)]])


def mat_quat(R):
    t = R[0, 0] + R[1, 1] + R[2, 2]
    if t > 0:
        s = math.sqrt(t + 1) * 2
        q = [(R[2, 1] - R[1, 2]) / s, (R[0, 2] - R[2, 0]) / s, (R[1, 0] - R[0, 1]) / s, 0.25 * s]
    elif R[0, 0] > R[1, 1] and R[0, 0] > R[2, 2]:
        s = math.sqrt(1 + R[0, 0] - R[1, 1] - R[2, 2]) * 2
        q = [0.25 * s, (R[0, 1] + R[1, 0]) / s, (R[0, 2] + R[2, 0]) / s, (R[2, 1] - R[1, 2]) / s]
    elif R[1, 1] > R[2, 2]:
        s = math.sqrt(1 + R[1, 1] - R[0, 0] - R[2, 2]) * 2
        q = [(R[0, 1] + R[1, 0]) / s, 0.25 * s, (R[1, 2] + R[2, 1]) / s, (R[0, 2] - R[2, 0]) / s]
    else:
        s = math.sqrt(1 + R[2, 2] - R[0, 0] - R[1, 1]) * 2
        q = [(R[0, 2] + R[2, 0]) / s, (R[1, 2] + R[2, 1]) / s, 0.25 * s, (R[1, 0] - R[0, 1]) / s]
    q = np.array(q)
    return q / np.linalg.norm(q)


def trs(t, r, s):
    M = np.eye(4)
    M[:3, :3] = quat_mat(r) * np.asarray(s)[None, :]
    M[:3, 3] = t
    return M


def rest_local(i):
    nd = nodes[i]
    if "matrix" in nd:
        return np.array(nd["matrix"], dtype=np.float64).reshape(4, 4).T
    return trs(nd.get("translation", [0, 0, 0]), nd.get("rotation", [0, 0, 0, 1]), nd.get("scale", [1, 1, 1]))


def node_trs(i):
    nd = nodes[i]
    if "matrix" in nd:
        return None
    return [np.array(nd.get("translation", [0, 0, 0]), float), np.array(nd.get("rotation", [0, 0, 0, 1]), float),
            np.array(nd.get("scale", [1, 1, 1]), float)]


order = []  # parents before children
def visit(i):
    order.append(i)
    for c in nodes[i].get("children", []):
        visit(c)
for r in g["scenes"][0]["nodes"]:
    visit(r)


def globals_from(locals_):
    G = {}
    for i in order:
        L = locals_[i]
        G[i] = G[parent[i]] @ L if i in parent else L
    return G


skin = g["skins"][0]
joints = skin["joints"]
IBM = acc(skin["inverseBindMatrices"]).reshape(-1, 4, 4).transpose(0, 2, 1).astype(np.float64)
jindex = {n: k for k, n in enumerate(joints)}
jname = [nodes[n].get("name", "bone%d" % k) for k, n in enumerate(joints)]
REST = globals_from({i: rest_local(i) for i in order})


def J(name):
    for k, n in enumerate(jname):
        if n.startswith(name):
            return k
    raise KeyError(name)


# ------------------------------------------------------------------ poses
# The node rest pose is not the bind pose, and only the deforming bones are scaled consistently, so the
# exporter never uses bone frames directly: it bakes each bone's full skinning transform
#   D_j(t) = C * G_j(t) * IBM_j * K^-1      (bind-pose game space -> posed game space)
# where K maps mesh space to the engine's bind pose. D is rigid for every bone that carries weights.
anims = {a.get("name", "").split("|")[-1]: a for a in g["animations"]}
rest_trs = {i: node_trs(i) for i in order}


def sample_channel(times, values, path, t, interp):
    if t <= times[0]:
        return values[0]
    if t >= times[-1]:
        return values[-1]
    i = int(np.searchsorted(times, t) - 1)
    if interp == "STEP":
        return values[i]
    f = (t - times[i]) / (times[i + 1] - times[i])
    a, b = values[i], values[i + 1]
    if path == "rotation":
        if np.dot(a, b) < 0:
            b = -b
        q = a * (1 - f) + b * f
        return q / np.linalg.norm(q)
    return a * (1 - f) + b * f


def load_channels(an):
    chans, dur = [], 0
    for ch in an["channels"]:
        smp = an["samplers"][ch["sampler"]]
        tm = acc(smp["input"]).reshape(-1).astype(np.float64)
        vals = acc(smp["output"]).astype(np.float64)
        chans.append((ch["target"]["node"], ch["target"]["path"], tm, vals, smp.get("interpolation", "LINEAR")))
        dur = max(dur, tm[-1])
    return chans, dur


def pose_skin(chans, t):
    """Skinning matrices G_j(t) * IBM_j (mesh -> glTF world) and joint world matrices at time t."""
    cur = {i: (None if v is None else [x.copy() for x in v]) for i, v in rest_trs.items()}
    for node, path, tm, vals, interp in chans:
        if cur[node] is None:
            continue
        cur[node][{"translation": 0, "rotation": 1, "scale": 2}[path]] = sample_channel(tm, vals, path, t, interp)
    Gl = globals_from({i: (rest_local(i) if cur[i] is None else trs(*cur[i])) for i in order})
    return np.array([Gl[joints[k]] @ IBM[k] for k in range(len(joints))]), Gl


IDLE_CH, _ = load_channels(anims["1 Ilde"])
S_idle, G_idle = pose_skin(IDLE_CH, 0.0)

# ------------------------------------------------------------------ game space
# glTF world is right-handed (decimetres here). Mirror X into the game's left-handed frame, scale to metres,
# yaw the standing horse to face +Z and put its hooves on y = 0.
Fm = np.diag([-1.0, 1, 1, 1])
Sc = np.diag([0.1, 0.1, 0.1, 1])
head_w, pelvis_w = G_idle[joints[J("BN_Head")]][:3, 3], G_idle[joints[J("BN_Pelvis")]][:3, 3]
fwd = Fm[:3, :3] @ (head_w - pelvis_w); fwd[1] = 0; fwd /= np.linalg.norm(fwd)
yaw = math.atan2(fwd[0], fwd[2])
c, s = math.cos(-yaw), math.sin(-yaw)
Ry = np.array([[c, 0, s, 0], [0, 1, 0, 0], [-s, 0, c, 0], [0, 0, 0, 1]])
C = Ry @ Sc @ Fm


def skin_points(S, P, Jt, W):
    Mv = np.einsum("vk,vkij->vij", W, S[Jt])
    return np.einsum("vij,vj->vi", Mv[:, :3, :3], P) + Mv[:, :3, 3]


def unscaled(M):
    """Rotation (orthonormalised), translation and mean scale of a game-space matrix."""
    U, sv, Vt = np.linalg.svd(M[:3, :3])
    R = U @ Vt
    if np.linalg.det(R) < 0:
        U[:, -1] *= -1
        R = U @ Vt
    return R, M[:3, 3].copy(), sv.mean()


# ------------------------------------------------------------------ meshes
MESHES = {  # glTF mesh name prefix -> (kind, slot, roughness, flags)
    "Stallion_Horse": (K_COAT, SS_BODY, 0.62, 0),
    "Stallion_Hair": (K_HAIR, SS_HAIR, 0.5, 1 | 2 | 8),
    "Saddle1": (K_LEATHER, SS_SADDLE, 0.55, 2),
    "Bridle_Saddle": (K_LEATHER, SS_BRIDLE, 0.55, 2),
    "Horseshoes": (K_METAL, SS_SHOES, 0.45, 0),
    "Stallion_Cornea": (K_EYE, SS_EYES, 0.05, 0),
}
mesh_nodes = [ni for ni, nd in enumerate(nodes) if "mesh" in nd]
M0 = REST[mesh_nodes[0]]
for ni in mesh_nodes:
    assert np.allclose(REST[ni], M0, atol=1e-5), "mesh nodes differ"

# ground from the standing idle pose
raw = []
for ni in mesh_nodes:
    prim = g["meshes"][nodes[ni]["mesh"]]["primitives"][0]
    A = prim["attributes"]
    Wt = acc(A["WEIGHTS_0"]).astype(np.float64); Wt /= np.maximum(Wt.sum(1, keepdims=True), 1e-8)
    raw.append(skin_points(S_idle, acc(A["POSITION"]).astype(np.float64), acc(A["JOINTS_0"]).astype(np.int64), Wt))
idle_pts = np.concatenate(raw) @ C[:3, :3].T + C[:3, 3]
ground = idle_pts[:, 1].min()
Gr = np.eye(4); Gr[1, 3] = -ground
C = Gr @ C
K = C @ M0                       # mesh -> engine bind pose (rigid x 0.01 with a mirror)
# The artist's bind pose lies rotated; turn the bind space so the spine sits where it stands in the idle pose.
# Shader effects keyed on bind-pose position (dust on the lower legs) then mean what they say.
Dsp = C @ S_idle[J("BN_Spine_01")] @ np.linalg.inv(K)
Rq, tq, _ = (lambda M: (lambda U, sv, Vt: (U @ Vt, M[:3, 3], sv))(*np.linalg.svd(M[:3, :3])))(Dsp)
Q = np.eye(4); Q[:3, :3] = Rq; Q[:3, 3] = tq
K = Q @ K
Kinv = np.linalg.inv(K)
Kr = K[:3, :3] / np.cbrt(abs(np.linalg.det(K[:3, :3])))
idle_pts[:, 1] -= ground
print(f"  standing: height {idle_pts[:, 1].max():.2f} m, length {np.ptp(idle_pts[:, 2]):.2f} m, width {np.ptp(idle_pts[:, 0]):.2f} m")
assert 1.6 < idle_pts[:, 1].max() < 2.6, "unexpected units"

V_pos, V_nrm, V_uv, V_tan, V_j, V_w, I = [], [], [], [], [], [], []
parts = []  # (name, kind, slot, rough, flags, material index, first, count)
vbase = 0
weighted = np.zeros(len(joints), bool)
for ni in mesh_nodes:
    nd = nodes[ni]
    key = next((k for k in MESHES if g["meshes"][nd["mesh"]].get("name", "").startswith(k)), None)
    if key is None:
        continue
    prim = g["meshes"][nd["mesh"]]["primitives"][0]
    A = prim["attributes"]
    P = acc(A["POSITION"]).astype(np.float64)
    N = acc(A["NORMAL"]).astype(np.float64)
    T4 = acc(A["TANGENT"]).astype(np.float64) if "TANGENT" in A else np.column_stack([np.ones((len(P), 1)), np.zeros((len(P), 2)), np.ones((len(P), 1))])
    UV = acc(A["TEXCOORD_0"]).astype(np.float64)
    Jt = acc(A["JOINTS_0"]).astype(np.int64)
    W = acc(A["WEIGHTS_0"]).astype(np.float64)
    W /= np.maximum(W.sum(1, keepdims=True), 1e-8)
    weighted[np.unique(Jt[W > 1e-4])] = True
    p = P @ K[:3, :3].T + K[:3, 3]
    n = N @ Kr.T; n /= np.maximum(np.linalg.norm(n, axis=1, keepdims=True), 1e-9)
    t = T4[:, :3] @ Kr.T; t /= np.maximum(np.linalg.norm(t, axis=1, keepdims=True), 1e-9)
    V_pos.append(p); V_nrm.append(n); V_uv.append(UV)
    V_tan.append(np.column_stack([t, -T4[:, 3]]))                  # the mirror flips the bitangent sign
    o = np.argsort(-W, axis=1)                                      # 4 strongest, u8 summing to 255
    Js = np.take_along_axis(Jt, o, 1); Ws = np.take_along_axis(W, o, 1)
    Wq = np.floor(Ws * 255 + 0.5).astype(np.int32); Wq[:, 0] += 255 - Wq.sum(1)
    V_j.append(Js.astype(np.uint8)); V_w.append(np.clip(Wq, 0, 255).astype(np.uint8))
    idx = acc(prim["indices"]).reshape(-1).astype(np.int64) + vbase
    kind, slot, rough, flags = MESHES[key]
    parts.append((key, kind, slot, rough, flags, prim.get("material", -1), sum(len(x) for x in I), len(idx)))
    I.append(idx.astype(np.uint32))
    print(f"  {key}: {len(P)} verts, {len(idx) // 3} tris")
    vbase += len(P)
print(f"  {weighted.sum()} of {len(joints)} bones carry weights")

# ------------------------------------------------------------------ textures
def image_pixels(path, size):
    """RGBA float32, top row first, downscaled with sips to `size` first (keeps memory low)."""
    tmp = os.path.join(tempfile.mkdtemp(), "t.png")
    subprocess.run(["sips", "-z", str(size), str(size), "-s", "format", "png", path, "--out", tmp], check=True, capture_output=True)
    im = bpy.data.images.load(tmp, check_existing=False)
    im.colorspace_settings.name = "Non-Color"
    w, h = im.size
    px = np.empty(w * h * 4, dtype=np.float32)
    im.pixels.foreach_get(px)
    bpy.data.images.remove(im)
    os.remove(tmp)
    return px.reshape(h, w, 4)[::-1].copy()


def to_lin(c): return np.where(c <= 0.04045, c / 12.92, ((c + 0.055) / 1.055) ** 2.4)
def to_srgb(c):
    c = np.clip(c, 0, 1)
    return np.where(c <= 0.0031308, c * 12.92, 1.055 * c ** (1 / 2.4) - 0.055)
def u8(a): return (np.clip(a, 0, 1) * 255 + 0.5).astype(np.uint8)
def box(a): return 0.25 * (a[0::2, 0::2] + a[1::2, 0::2] + a[0::2, 1::2] + a[1::2, 1::2])


def coverage_scale(alpha, ref, cut=0.5):
    lo, hi = 0.5, 8.0
    for _ in range(14):
        mid = 0.5 * (lo + hi)
        if (np.clip(alpha * mid, 0, 1) > cut).mean() < ref:
            lo = mid
        else:
            hi = mid
    return 0.5 * (lo + hi)


def albedo_chain(lin, a, alpha_test):
    ref = (a > 0.5).mean()
    mips = []
    while True:
        aa = a if not alpha_test or len(mips) == 0 else np.clip(a * coverage_scale(a, ref), 0, 1)
        mips.append(np.dstack([u8(to_srgb(lin)), u8(aa)[..., None]]))
        if lin.shape[0] == 1:
            break
        lin, a = box(lin), box(a)
    return mips


def normal_chain(px):
    n = px[..., :3] * 2 - 1
    mips = []
    while True:
        nn = n / np.maximum(np.linalg.norm(n, axis=2, keepdims=True), 1e-6)
        ln = np.clip(np.linalg.norm(n, axis=2), 1e-3, 1)
        mips.append(np.dstack([u8(nn[..., 0] * 0.5 + 0.5), u8(nn[..., 1] * 0.5 + 0.5), u8(1 - ln), u8(np.ones_like(ln))]))
        if n.shape[0] == 1:
            break
        n = box(n)
    return mips


def luma(c): return 0.2126 * c[..., 0] + 0.7152 * c[..., 1] + 0.0722 * c[..., 2]


textures = []  # (kind, chain)
def add(kind, chain):
    textures.append((kind, chain))
    return len(textures) - 1


TX = os.path.join(SRC, "textures")
print("  textures...")
coat = to_lin(image_pixels(os.path.join(TX, "Horse_baseColor.png"), 2048)[..., :3].astype(np.float64))
one = np.ones(coat.shape[:2])
tex_paint = add(0, albedo_chain(coat, one, False))
# solid coat: the white paint patches recoloured to the brown of the rest of the coat, shading kept
L = luma(coat)
mx, mn = coat.max(2), coat.min(2)
sat = (mx - mn) / np.maximum(mx, 1e-4)
white = np.clip((0.24 - sat) / 0.1, 0, 1) * np.clip((L - 0.08) / 0.08, 0, 1)
core = white > 0.9
# grow the mask over the light fringe at the patch borders, then soften it, so no pale outline is left
wd = white.copy()
for _ in range(8):
    wd = np.maximum.reduce([wd, np.roll(wd, 1, 0), np.roll(wd, -1, 0), np.roll(wd, 1, 1), np.roll(wd, -1, 1)])
for _ in range(2):
    wd = (wd + np.roll(wd, 1, 0) + np.roll(wd, -1, 0) + np.roll(wd, 1, 1) + np.roll(wd, -1, 1)) / 5
white = np.maximum(white, wd * (L > 0.03))
brown = (sat > 0.35) & (L > 0.02) & (L < 0.2)
bcol = np.median(coat[brown], axis=0)
ratio = L / max(np.median(L[core]), 1e-3)
solid = coat * (1 - white[..., None]) + (bcol[None, None, :] * np.clip(ratio, 0.3, 1.4)[..., None]) * white[..., None]
print(f"    paint white {white.mean() * 100:.0f}% of coat, brown {bcol.round(3)}")
tex_solid = add(0, albedo_chain(box(solid), box(one), False))   # wild horses: half resolution
del coat, solid, L, sat, white, ratio
tex_coat_n = add(1, normal_chain(image_pixels(os.path.join(TX, "Horse_normal.png"), 1024)))
# hair: grey strands on black, no alpha channel. Coverage from the strand brightness, colour = strand
# variation around a neutral grey (the game dyes it), background filled with the mean so mips stay clean.
h = image_pixels(os.path.join(TX, "Hair_baseColor.png"), 1024)[..., 0].astype(np.float64)
a = np.clip((h - 0.06) * 2.2, 0, 1)
covered = a > 0.3
m = h[covered].mean()
v = np.clip(0.5 * h / m, 0.15, 1.0)
v = np.where(a > 0.05, v, 0.5)
tex_hair = add(0, albedo_chain(0.22 * (np.dstack([v, v, v]) / 0.5) ** 2.2, a, True))
tex_hair_n = add(1, normal_chain(image_pixels(os.path.join(TX, "Hair_normal.png"), 512)))
sad = to_lin(image_pixels(os.path.join(TX, "Saddle_baseColor.png"), 1024)[..., :3].astype(np.float64))
tex_saddle = add(0, albedo_chain(sad, np.ones(sad.shape[:2]), False))
tex_saddle_n = add(1, normal_chain(image_pixels(os.path.join(TX, "Saddle_normal.png"), 1024)))
shoe = to_lin(image_pixels(os.path.join(TX, "Horseshoe_baseColor.png"), 256)[..., :3].astype(np.float64))
tex_shoe = add(0, albedo_chain(shoe, np.ones(shoe.shape[:2]), False))
tex_shoe_n = add(1, normal_chain(image_pixels(os.path.join(TX, "Horseshoe_normal.png"), 256)))

TEX_OF = {"Stallion_Horse": (tex_paint, tex_coat_n), "Stallion_Hair": (tex_hair, tex_hair_n),
          "Saddle1": (tex_saddle, tex_saddle_n), "Bridle_Saddle": (tex_saddle, tex_saddle_n),
          "Horseshoes": (tex_shoe, tex_shoe_n), "Stallion_Cornea": (-1, -1)}
materials, submeshes = [], []
for key, kind, slot, rough, flags, _, first, count in parts:
    ta, tb = TEX_OF[key]
    if key == "Stallion_Horse":   # two coat variants over the same triangles
        materials.append((kind, tex_paint, tb, rough, flags | (slot << 8) | (1 << 16)))
        submeshes.append((len(materials) - 1, first, count))
        materials.append((kind, tex_solid, tb, rough, flags | (slot << 8) | (2 << 16)))
        submeshes.append((len(materials) - 1, first, count))
        continue
    materials.append((kind, ta, tb, rough, flags | (slot << 8)))
    submeshes.append((len(materials) - 1, first, count))

# ------------------------------------------------------------------ bones (bind pose)
nb = len(joints)
bones = []
for k in range(nb):
    p_ = parent.get(joints[k])
    while p_ is not None and p_ not in jindex:
        p_ = parent.get(p_)
    head = (K @ np.linalg.inv(IBM[k]))[:3, 3]
    bones.append((jname[k], jindex[p_] if p_ is not None else -1, head))


def deltas(S):
    return [C @ S[k] @ Kinv for k in range(nb)]


# ------------------------------------------------------------------ clips
clips = []
pelvis = J("BN_Pelvis")
for src, name, loop in CLIPS:
    an = anims.get(src)
    if an is None:
        print("  missing clip", src); continue
    chans, dur = load_channels(an)
    nf = max(2, int(round(dur * FPS)))
    if not loop:
        nf += 1
    frames = np.zeros((nf, nb, 7), dtype=np.float32)
    worst = 0
    for f in range(nf):
        S, _ = pose_skin(chans, min(dur, f / FPS))
        for k, D in enumerate(deltas(S)):
            R, tt, sc = unscaled(D)
            if weighted[k]:
                worst = max(worst, abs(sc - 1))
            frames[f, k, :4] = mat_quat(R)
            frames[f, k, 4:] = tt
    for k in range(nb):  # continuous quaternion signs so the engine can blend with a plain lerp
        for f in range(1, nf):
            if np.dot(frames[f, k, :4], frames[f - 1, k, :4]) < 0:
                frames[f, k, :4] *= -1
    pel = np.array([quat_mat(frames[f, pelvis, :4]) @ bones[pelvis][2] + frames[f, pelvis, 4:] for f in range(nf)])
    drift = pel[-1] - pel[0]
    hb = J("BN_Head")
    hy = [quat_mat(frames[f, hb, :4]) @ bones[hb][2] + frames[f, hb, 4:] for f in range(nf)]
    hy = np.array(hy)[:, 1]
    print(f"  clip {name:9s} {dur:5.2f}s {nf:3d} frames, pelvis y {pel[:, 1].min():.2f}..{pel[:, 1].max():.2f} z {pel[:, 2].min():.2f}..{pel[:, 2].max():.2f}, drift {drift.round(2)}, head y {hy.min():.2f}..{hy.max():.2f}, scale err {worst:.4f}")
    clips.append((name, frames, loop))

# ------------------------------------------------------------------ markers
# measured on the standing idle pose, stored in bind space for the bone that carries them
P_all = np.concatenate(V_pos)
J_all = np.concatenate(V_j)
I_all = np.concatenate(I)
D_idle = deltas(S_idle)
def idle_of(vi):
    out = np.zeros((len(vi), 3))
    W_all = np.concatenate(V_w).astype(np.float64) / 255
    for k in range(4):
        Dk = np.array([D_idle[j] for j in J_all[vi, k]])
        out += W_all[vi, k:k + 1] * (np.einsum("vij,vj->vi", Dk[:, :3, :3], P_all[vi]) + Dk[:, :3, 3])
    return out
def part_verts(key):
    for pk, kind, slot, rough, flags, _, first, count in parts:
        if pk == key:
            return np.unique(I_all[first:first + count])
    return np.array([], dtype=np.int64)
def to_bind(bone, pt):
    Di = np.linalg.inv(D_idle[bone])
    return Di[:3, :3] @ pt + Di[:3, 3]


markers = []
sv = part_verts("Saddle1")
sp = idle_of(sv)
top = sp[:, 1].max()
seat_region = sp[:, 1] > top - 0.3                      # tree and seat, not the hanging stirrups
z0, z1 = sp[seat_region, 2].min(), sp[seat_region, 2].max()
cl = seat_region & (np.abs(sp[:, 0]) < 0.04)
bins = np.linspace(z0, z1, 25)
tops = [sp[cl & (sp[:, 2] >= bins[b]) & (sp[:, 2] < bins[b + 1]), 1].max() if (cl & (sp[:, 2] >= bins[b]) & (sp[:, 2] < bins[b + 1])).any() else -1 for b in range(24)]
seat_y, sb = min((tops[b], b) for b in range(6, 18) if tops[b] > 0)
seat = np.array([0, seat_y, 0.5 * (bins[sb] + bins[sb + 1])])
front = cl & (sp[:, 2] > seat[2])
horn = sp[front][np.argmax(sp[front][:, 1])]
saddle_bone = int(np.bincount(J_all[sv][:, 0]).argmax())
markers += [("seat", saddle_bone, seat), ("horn", saddle_bone, horn)]
# bit rings: the bridle's outermost points near the corners of the mouth
bv = part_verts("Bridle_Saddle")
bp = idle_of(bv)
bridle_bone = int(np.bincount(J_all[bv][:, 0]).argmax())
zmax = bp[:, 2].max()
lowfront = bp[(bp[:, 2] > zmax - 0.16) & (bp[:, 1] < bp[:, 1].min() + 0.12)]
for nm, sgn in (("bit_l", -1), ("bit_r", 1)):
    side = lowfront[lowfront[:, 0] * sgn > 0]
    pt = side[np.argmax(np.abs(side[:, 0]))] if len(side) else np.array([sgn * 0.06, bp[:, 1].min(), zmax - 0.08])
    markers.append((nm, bridle_bone, pt))
# stirrup treads for the rider's feet: lowest saddle vertices on each side
for nm, sgn in (("stirrup_l", -1), ("stirrup_r", 1)):
    sel = sp[:, 0] * sgn > 0.05
    k = int(np.argmin(np.where(sel, sp[:, 1], 9)))
    markers.append((nm, int(J_all[sv[k], 0]), sp[k]))
# body points for hit spheres and the camera: withers, croup, chest, poll, muzzle
hv = part_verts("Stallion_Horse")
hp_ = idle_of(hv)
def body_marker(nm, sel_mask, pick):
    idx_ = np.where(sel_mask)[0]
    k = idx_[pick(hp_[idx_])]
    markers.append((nm, int(J_all[hv[k], 0]), hp_[k]))
zf, zb = hp_[:, 2].max(), hp_[:, 2].min()
body_marker("muzzle", hp_[:, 2] > zf - 0.02, lambda q: np.argmax(q[:, 2]))
body_marker("poll", hp_[:, 2] > zf - 0.6, lambda q: np.argmax(q[:, 1]))
body_marker("withers", np.abs(hp_[:, 2] - (seat[2] + 0.35)) < 0.05, lambda q: np.argmax(q[:, 1]))
body_marker("croup", np.abs(hp_[:, 2] - (seat[2] - 0.55)) < 0.05, lambda q: np.argmax(q[:, 1]))
body_marker("belly", np.abs(hp_[:, 2] - seat[2]) < 0.05, lambda q: np.argmin(q[:, 1]))
print(f"  standing horse spans z {zb:.2f}..{zf:.2f}")
markers = [(nm, bn, to_bind(bn, pt)) for nm, bn, pt in markers]
for nm, bn, pt in markers:
    print(f"  marker {nm:9s} bone {jname[bn]:28s} bind {np.round(pt, 3)}  idle {np.round(D_idle[bn][:3, :3] @ pt + D_idle[bn][:3, 3], 3)}")

# ------------------------------------------------------------------ write
nrm = np.concatenate(V_nrm); uv = np.concatenate(V_uv); tan = np.concatenate(V_tan)
J8 = np.concatenate(V_j); W8 = np.concatenate(V_w)
idx = np.concatenate(I)
os.makedirs(OUT, exist_ok=True)
path = os.path.join(OUT, "horse.chr")
with open(path, "wb") as f:
    f.write(b"SRCH" + struct.pack("<7I", 2, nb, len(textures), len(materials), len(submeshes), len(P_all), len(idx)))
    for bn, par, head in bones:
        f.write(struct.pack("<32si3f", bn.encode()[:31], par, *head))
    for kind, chain in textures:
        f.write(struct.pack("<4I", chain[0].shape[1], chain[0].shape[0], len(chain), kind))
        for m_ in chain:
            f.write(np.ascontiguousarray(m_).tobytes())
    for m_ in materials:
        f.write(struct.pack("<Iiifi", *m_))
    for s_ in submeshes:
        f.write(struct.pack("<3I", *s_))
    vt = np.dtype([("p", "<f4", 3), ("n", "<f4", 3), ("uv", "<f4", 2), ("t", "<f4", 4), ("j", "u1", 4), ("w", "u1", 4)])
    arr = np.empty(len(P_all), dtype=vt)
    arr["p"] = P_all; arr["n"] = nrm; arr["uv"] = uv; arr["t"] = tan; arr["j"] = J8; arr["w"] = W8
    f.write(arr.tobytes())
    f.write(idx.astype("<u4").tobytes())
    # version 2
    f.write(struct.pack("<2I", len(clips), len(markers)))
    for name, frames, loop in clips:
        f.write(struct.pack("<32sIfI", name.encode()[:31], frames.shape[0], FPS, loop))
        f.write(frames.astype("<f4").tobytes())
    for nm, bn, pt in markers:
        f.write(struct.pack("<32si3f", nm.encode()[:31], bn, *[float(x) for x in pt]))
print("wrote", path, os.path.getsize(path) // 1024, "KB")
