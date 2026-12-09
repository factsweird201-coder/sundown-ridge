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
import sys, os, struct, math
import numpy as np
import bpy
from mathutils import Vector, Matrix, Quaternion

from bl_ext.user_default.mpfb.services.humanservice import HumanService
from bl_ext.user_default.mpfb.services.objectservice import ObjectService

argv = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
OUT = argv[0] if argv else os.path.abspath("build/data/chars")
ONLY = set(argv[1:])

# material kinds understood by the game shader
K_SKIN, K_EYE, K_HAIR, K_CLOTH, K_LEATHER, K_TEETH = 0, 1, 2, 3, 4, 5


def age(years):  # MakeHuman: 0 -> 1 yr, 0.1875 -> 11, 0.5 -> 25, 1 -> 90
    return 0.5 + (years - 25) / 65 * 0.5 if years >= 25 else 0.1875 + (years - 11) / 14 * 0.3125


VARIANTS = {
    "drifter": dict(skin="jartur69_middleage_slavic_male_with_genitals_and_beard.mhmat", age=38, muscle=0.68, weight=0.52,
                    height=0.5, race=(0.0, 1.0, 0.0), hair="short02.mhclo", brows="eyebrow009.mhclo", eyes="brown",
                    clothes=["elvs_male_shirt_untucked_bd1.mhclo", "elvs_male_trouser.mhclo", "punkduck_riding_boots.mhclo"]),
    "townsman": dict(skin="middleage_caucasian_male.mhmat", age=46, muscle=0.5, weight=0.6, height=0.44, race=(0.0, 1.0, 0.0),
                     hair="short03.mhclo", brows="eyebrow001.mhclo", eyes="bluegreen",
                     clothes=["elvs_male_shirt_tie_tucked1.mhclo", "mindfront_male_trousers_1.mhclo", "mindfront_shoes_biker_boots_male.mhclo"]),
    "elder": dict(skin="old_caucasian_male.mhmat", age=66, muscle=0.42, weight=0.5, height=0.4, race=(0.0, 1.0, 0.0),
                  hair="short04.mhclo", brows="eyebrow006.mhclo", eyes="grey",
                  clothes=["elvs_male_shirt_untucked_bd1.mhclo", "mindfront_male_trousers_2.mhclo", "mindfront_shoes_biker_boots_male.mhclo"]),
    "rancher": dict(skin="mindfront_skin_male_african_middleage.mhmat", age=40, muscle=0.66, weight=0.55, height=0.5,
                    race=(1.0, 0.0, 0.0), hair="short01.mhclo", brows="eyebrow010.mhclo", eyes="brown",
                    clothes=["elvs_male_shirt_untucked_bd1.mhclo", "punkduck_male_classic_jeans.mhclo", "punkduck_riding_boots.mhclo"]),
    "outlaw": dict(skin="toigo_light_skin_male_bronze.mhmat", age=30, muscle=0.62, weight=0.45, height=0.47, race=(0.0, 0.7, 0.3),
                   hair="short02.mhclo", brows="eyebrow002.mhclo", eyes="brownlight",
                   clothes=["elvs_male_shirt_untucked_bd1.mhclo", "punkduck_male_classic_jeans.mhclo", "punkduck_medieval_boots.mhclo"]),
}

DATA = os.path.expanduser("~/Library/Application Support/Blender/4.5/extensions/.user/user_default/mpfb/data")


def clear_scene():
    for o in list(bpy.data.objects):
        bpy.data.objects.remove(o, do_unlink=True)
    for coll in (bpy.data.meshes, bpy.data.armatures, bpy.data.materials, bpy.data.images):
        for d in list(coll):
            if d.users == 0:
                coll.remove(d)


def build(v):
    info = HumanService._create_default_human_info_dict()
    af, ca, asn = v["race"]
    info["phenotype"].update(gender=1.0, age=age(v["age"]), muscle=v["muscle"], weight=v["weight"], height=v["height"],
                             proportions=0.62, race={"african": af, "caucasian": ca, "asian": asn})
    info["rig"] = "game_engine"
    info["eyes"] = "high-poly.mhclo"
    info["eyebrows"] = v["brows"]
    info["eyelashes"] = "eyelashes01.mhclo"
    info["hair"] = v["hair"]
    info["clothes"] = list(v["clothes"])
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
    px = resample_pow2(px, size)
    n = px[..., :3] * 2 - 1
    mips = []
    while True:
        nn = n / np.maximum(np.linalg.norm(n, axis=2, keepdims=True), 1e-6)
        ln = np.clip(np.linalg.norm(n, axis=2), 1e-3, 1)
        mips.append(np.dstack([u8(nn[..., 0] * 0.5 + 0.5), u8(nn[..., 1] * 0.5 + 0.5), u8(1 - ln), u8(np.ones_like(ln))]))
        if n.shape[0] == 1 or n.shape[1] == 1:
            break
        n = box(n)
    return mips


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
    """1 top, 2 bottom, 3 feet (order of v['clothes']), 4 hair, 5 brows/lashes, 6 eyes, 0 skin."""
    if kind == K_SKIN:
        return 0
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


def export(name, v):
    clear_scene()
    basemesh, rig, eye_mat = build(v)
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
    dg = bpy.context.evaluated_depsgraph_get()

    bones = list(rig.data.bones)
    bidx = {b.name: i for i, b in enumerate(bones)}
    mw_rig = rig.matrix_world
    bone_rec = []
    for b in bones:
        pb = rig.pose.bones[b.name]
        head = mw_rig @ pb.head
        bone_rec.append((b.name, bidx[b.parent.name] if b.parent else -1, G(head)))

    textures, tex_key = [], {}
    def add_tex(img, kind, size, alpha_test=False):
        if img is None:
            return -1
        key = (bpy.path.abspath(img.filepath), kind, size)
        if key in tex_key:
            return tex_key[key]
        try:
            px = image_pixels(img)
        except Exception as e:
            print("  ! texture failed", key[0], e)
            return -1
        chain = albedo_chain(px, size, alpha_test) if kind == 0 else normal_chain(px, size)
        textures.append((kind, chain))
        tex_key[key] = len(textures) - 1
        print(f"  tex {os.path.basename(key[0])} -> {chain[0].shape[1]}x{chain[0].shape[0]} kind {kind}")
        return tex_key[key]

    materials, submeshes = [], []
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
        for mi in np.unique(tm):
            mat = o.material_slots[mi].material if mi < len(o.material_slots) else None
            diff, nrm = find_images(mat)
            size = {K_SKIN: 1024, K_EYE: 256, K_HAIR: 512, K_TEETH: 256}.get(kind, 512)
            alpha = kind == K_HAIR
            ta = add_tex(diff, 0, size, alpha)
            tb = add_tex(nrm, 1, min(size, 512))
            rough = {K_SKIN: 0.48, K_EYE: 0.08, K_HAIR: 0.5, K_CLOTH: 0.86, K_LEATHER: 0.55, K_TEETH: 0.3}[kind]
            flags = ((1 | 2) if alpha else 0) | (slot_of(o, kind, v) << 8)
            materials.append((kind, ta, tb, rough, flags))
            sel = tri[tm == mi].reshape(-1)
            submeshes.append((len(materials) - 1, len(I) and sum(len(x) for x in I), len(sel)))
            I.append(sel.astype(np.uint32))
        print(f"  {o.name}: kind {kind}, {len(uniq)} verts, {nt} tris, mats {[ (m.name if m else None) for m in [s.material for s in o.material_slots]]}")
        vbase += len(uniq)
        eo.to_mesh_clear()

    pos = np.concatenate(V_pos).astype(np.float32)
    print(f"  height {pos[:, 1].max() - pos[:, 1].min():.3f} m, {len(pos)} verts, {sum(len(x) for x in I) // 3} tris, {len(textures)} textures")
    os.makedirs(OUT, exist_ok=True)
    path = os.path.join(OUT, name + ".chr")
    with open(path, "wb") as f:
        f.write(b"SRCH" + struct.pack("<7I", 1, len(bone_rec), len(textures), len(materials), len(submeshes), len(pos), sum(len(x) for x in I)))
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
    print("wrote", path, os.path.getsize(path) // 1024, "KB")


for name, v in VARIANTS.items():
    if ONLY and name not in ONLY:
        continue
    print("==", name)
    export(name, v)
