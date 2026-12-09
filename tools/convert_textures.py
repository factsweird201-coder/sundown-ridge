# Packs the Poly Haven photoscanned material sets into one texture-array file for the game.
# Run with Blender's Python (it has numpy and image loading):
#   ~/Applications/Blender.app/Contents/MacOS/Blender -b --factory-startup -P tools/convert_textures.py -- <polyhaven dir> <out file>
#
# File layout (little endian):
#   char[4] "SRTA"; u32 version=1, layers, size, mips
#   array A: for each layer, for each mip: size>>m squared RGBA8  (sRGB albedo, linear AO in alpha)
#   array B: same layout                                          (normal x, normal y (DirectX), roughness, metal)
import sys, struct
import numpy as np
import bpy

LAYERS = [  # order is the layer index the shader uses
    "distressed_painted_planks",  # 0 painted siding
    "old_planks_02",              # 1 deck / sawn boards
    "weathered_planks",           # 2 raw barn boards
    "roof_09",                    # 3 roof tiles / shingles
    "corrugated_iron",            # 4 tin
    "rustic_stone_wall",          # 5 stone
    "rough_wood",                 # 6 logs, trim
    # terrain (terrain.hlsl) and nature
    "aerial_grass_rock",          # 7 meadow turf
    "dry_ground_01",              # 8 dry prairie soil
    "aerial_mud_1",               # 9 mud banks
    "cliff_side",                 # 10 cliff rock
    "rocky_terrain_02",           # 11 scree / stony slopes
    "red_laterite_soil_stones",   # 12 desert soil
    "snow_02",                    # 13 snow
    "gravelly_sand",              # 14 roads, sand
    "forest_leaves_04",           # 15 forest floor
    "pine_bark",                  # 16 conifer bark
    "bark_brown_02",              # 17 broadleaf bark
    "boulder_01",                 # 18 boulders
]
SIZE = 1024

argv = sys.argv[sys.argv.index("--") + 1:]
src, out = argv[0], argv[1]


def load(path):
    img = bpy.data.images.load(path, check_existing=False)
    img.colorspace_settings.name = "Non-Color"
    w, h = img.size
    px = np.empty(w * h * 4, dtype=np.float32)
    img.pixels.foreach_get(px)
    bpy.data.images.remove(img)
    return px.reshape(h, w, 4)[::-1].copy()  # Blender rows are bottom-up


def box(a):
    return 0.25 * (a[0::2, 0::2] + a[1::2, 0::2] + a[0::2, 1::2] + a[1::2, 1::2])


def to_lin(c):
    return np.where(c <= 0.04045, c / 12.92, ((c + 0.055) / 1.055) ** 2.4)


def to_srgb(c):
    c = np.clip(c, 0, 1)
    return np.where(c <= 0.0031308, c * 12.92, 1.055 * c ** (1 / 2.4) - 0.055)


def u8(a):
    return (np.clip(a, 0, 1) * 255 + 0.5).astype(np.uint8)


def chain_albedo(lin_rgb, ao):
    mips = []
    while True:
        mips.append(np.dstack([u8(to_srgb(lin_rgb)), u8(ao)[..., None]]))
        if lin_rgb.shape[0] == 1:
            return mips
        lin_rgb, ao = box(lin_rgb), box(ao)


def chain_normal(n, rough, metal):
    mips = []
    while True:
        nn = n / np.maximum(np.linalg.norm(n, axis=2, keepdims=True), 1e-6)
        # Toksvig-style: shortening of the averaged normal widens the lobe
        ln = np.clip(np.linalg.norm(n, axis=2), 1e-3, 1)
        r = np.sqrt(np.clip(rough ** 2 + (1 - ln) * 2.0, 0, 1))
        mips.append(np.dstack([u8(nn[..., 0] * 0.5 + 0.5), u8(nn[..., 1] * 0.5 + 0.5), u8(r), u8(metal)]))
        if n.shape[0] == 1:
            return mips
        n, rough, metal = box(n), box(rough), box(metal)


A, B = [], []
for name in LAYERS:
    d = load(f"{src}/{name}_diff_2k.jpg")
    nm = load(f"{src}/{name}_nor_dx_2k.jpg")
    arm = load(f"{src}/{name}_arm_2k.jpg")
    while d.shape[0] > SIZE:
        d, nm, arm = box(to_lin(d)), box(nm), box(arm)
        d = to_srgb(d)
    lin = to_lin(d[..., :3])
    n = nm[..., :3] * 2 - 1
    A.append(chain_albedo(lin, arm[..., 0]))
    B.append(chain_normal(n, arm[..., 1], arm[..., 2]))
    avg = to_srgb(lin.reshape(-1, 3).mean(0))
    print(f"{name}: avg sRGB {np.round(avg, 3)}, rough {arm[..., 1].mean():.2f}, metal {arm[..., 2].mean():.2f}")

mips = len(A[0])
with open(out, "wb") as f:
    f.write(b"SRTA" + struct.pack("<4I", 1, len(LAYERS), SIZE, mips))
    for arr in (A, B):
        for layer in arr:
            for m in layer:
                f.write(np.ascontiguousarray(m).tobytes())
print("wrote", out, len(LAYERS), "layers", SIZE, "px", mips, "mips")
