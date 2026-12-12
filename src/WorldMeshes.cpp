// Procedural meshes for vegetation, rocks, frontier buildings and props.
#include "World.h"
#include "Renderer.h"
#include "Interiors.h"
#ifdef __EMSCRIPTEN__
extern "C" int sr_text_raster(const char* text, int px, int bold, unsigned char* out, int maxBytes);
#else
#include <windows.h>
#endif
#include <cstring>

namespace {
const Vec3 kBark(0.20f, 0.13f, 0.08f), kPineGreen(0.06f, 0.13f, 0.06f), kWoodPlank(0.36f, 0.25f, 0.15f);
const Vec3 kWoodDark(0.20f, 0.14f, 0.09f), kRoof(0.17f, 0.14f, 0.12f), kWindow(0.95f, 0.70f, 0.32f);
const Vec3 kCanvas(0.70f, 0.64f, 0.52f), kStone(0.42f, 0.40f, 0.37f), kIron(0.12f, 0.12f, 0.13f);

Mat4 T(float x, float y, float z) { return Mat4::Translation(Vec3(x, y, z)); }
Mat4 TR(float x, float y, float z, float yaw) { return Mat4::RotationY(yaw) * T(x, y, z); }

// ------------------------------------------------------------------ building kit
// Building meshes are drawn with MAT_BUILDING: vertex alpha (mb.sway) selects the
// sub-material the shader draws (clapboard, boards, shingles, tin, trim, deck, stone,
// sign paint, glass), all in object space so every board and shingle stays put.
const Vec3 kTrimWhite(0.60f, 0.58f, 0.52f), kTrimDark(0.15f, 0.11f, 0.08f), kWeathered(0.34f, 0.30f, 0.25f);
const Vec3 kShingle(0.30f, 0.25f, 0.20f), kTin(0.5f, 0.5f, 0.5f), kFootStone(0.46f, 0.43f, 0.39f);

// Glazed sash window on a wall whose outer face is the plane z (outside = -z).
float gUnlitGlass = BM_GLASS;   // InteriorShell switches unlit panes to the "seen from inside" variant
void Window(MeshBuilder& mb, const Mat4& m, float x, float y, float z, float w, float h, bool lit = true, Vec3 trim = kTrimWhite) {
    float hw = w * 0.5f, ct = 0.1f;
    mb.sway = BM_TRIM;
    mb.BoxMinMax(m, Vec3(x - hw - ct, y, z - 0.04f), Vec3(x - hw, y + h, z + 0.01f), trim);
    mb.BoxMinMax(m, Vec3(x + hw, y, z - 0.04f), Vec3(x + hw + ct, y + h, z + 0.01f), trim);
    mb.BoxMinMax(m, Vec3(x - hw - ct - 0.04f, y + h, z - 0.05f), Vec3(x + hw + ct + 0.04f, y + h + 0.14f, z + 0.01f), trim);       // head casing
    mb.BoxMinMax(m, Vec3(x - hw - ct - 0.07f, y + h + 0.14f, z - 0.09f), Vec3(x + hw + ct + 0.07f, y + h + 0.18f, z + 0.01f), trim); // drip cap
    mb.BoxMinMax(m, Vec3(x - hw - ct - 0.05f, y - 0.05f, z - 0.09f), Vec3(x + hw + ct + 0.05f, y, z + 0.01f), trim);                // sill
    mb.BoxMinMax(m, Vec3(x - hw - 0.02f, y - 0.16f, z - 0.03f), Vec3(x + hw + 0.02f, y - 0.05f, z + 0.01f), trim);                 // apron
    mb.sway = lit ? BM_GLASS : gUnlitGlass;
    mb.BoxMinMax(m, Vec3(x - hw, y, z - 0.008f), Vec3(x + hw, y + h, z + 0.012f), lit ? kWindow * 0.55f : Vec3(0.03f, 0.035f, 0.04f));
    mb.sway = BM_TRIM;
    Vec3 sc = trim * 0.85f;
    auto bar = [&](float x0, float y0, float x1, float y1) { mb.BoxMinMax(m, Vec3(x0, y0, z - 0.03f), Vec3(x1, y1, z - 0.008f), sc); };
    const float sb = 0.05f, mt = 0.02f;
    bar(x - hw, y, x - hw + sb, y + h); bar(x + hw - sb, y, x + hw, y + h);
    bar(x - hw, y, x + hw, y + sb); bar(x - hw, y + h - sb, x + hw, y + h);
    bar(x - hw, y + h * 0.5f - 0.03f, x + hw, y + h * 0.5f + 0.03f);   // meeting rail
    bar(x - mt, y, x + mt, y + h);
    bar(x - hw, y + h * 0.25f - mt, x + hw, y + h * 0.25f + mt);
    bar(x - hw, y + h * 0.75f - mt, x + hw, y + h * 0.75f + mt);
    mb.sway = 0;
}

// Panelled door with casing; glassTop puts a glazed light in the upper third.
void Door(MeshBuilder& mb, const Mat4& m, float x, float y0, float z, float w, float h, Vec3 col, Vec3 trim, bool glassTop = false) {
    float hw = w * 0.5f, ct = 0.11f;
    mb.sway = BM_TRIM;
    mb.BoxMinMax(m, Vec3(x - hw - ct, y0, z - 0.04f), Vec3(x - hw, y0 + h, z + 0.01f), trim);
    mb.BoxMinMax(m, Vec3(x + hw, y0, z - 0.04f), Vec3(x + hw + ct, y0 + h, z + 0.01f), trim);
    mb.BoxMinMax(m, Vec3(x - hw - ct - 0.04f, y0 + h, z - 0.05f), Vec3(x + hw + ct + 0.04f, y0 + h + 0.16f, z + 0.01f), trim);
    mb.BoxMinMax(m, Vec3(x - hw, y0, z - 0.008f), Vec3(x + hw, y0 + h, z + 0.03f), col);
    float pw = (w - 0.3f) * 0.5f, ph = (h - 0.36f) / 3.0f;
    for (int c = 0; c < 2; c++)
        for (int r = 0; r < 3; r++) {
            float px = x - hw + 0.1f + c * (pw + 0.1f), py = y0 + 0.12f + r * (ph + 0.06f);
            if (glassTop && r == 2) {
                mb.sway = BM_GLASS;
                mb.BoxMinMax(m, Vec3(px, py, z - 0.012f), Vec3(px + pw, py + ph, z - 0.009f), kWindow * 0.5f);
                mb.sway = BM_TRIM;
            } else mb.BoxMinMax(m, Vec3(px, py, z - 0.02f), Vec3(px + pw, py + ph, z - 0.008f), col * 0.82f);
        }
    mb.BoxMinMax(m, Vec3(x + hw - 0.13f, y0 + 1.0f, z - 0.06f), Vec3(x + hw - 0.07f, y0 + 1.06f, z - 0.008f), Vec3(0.55f, 0.42f, 0.18f));
    mb.sway = 0;
}

// Gable roof with the ridge along x: planes, soffit, fascia, rake boards, ridge cap and gable walls.
void GableRoof(MeshBuilder& mb, const Mat4& m, float w, float d, float y0, float rise, float over, float roofMat, Vec3 roofCol,
               float gableMat, Vec3 gableCol, Vec3 trim, float gableOver = -1) {
    float hw = w * 0.5f + (gableOver >= 0 ? gableOver : over * 0.7f), hd = d * 0.5f + over;
    float slope = rise / (d * 0.5f);
    float yl = y0 - over * slope, yr = y0 + rise, th = 0.07f;
    mb.sway = roofMat;
    mb.Quad(m, Vec3(-hw, yl, -hd), Vec3(hw, yl, -hd), Vec3(hw, yr, 0), Vec3(-hw, yr, 0), roofCol);
    mb.Quad(m, Vec3(hw, yl, hd), Vec3(-hw, yl, hd), Vec3(-hw, yr, 0), Vec3(hw, yr, 0), roofCol);
    mb.sway = BM_BOARDS;   // soffit: the underside of the overhang
    mb.Quad(m, Vec3(-hw, yl - th, -hd), Vec3(-hw, yr - th, 0), Vec3(hw, yr - th, 0), Vec3(hw, yl - th, -hd), kWeathered * 0.8f);
    mb.Quad(m, Vec3(hw, yl - th, hd), Vec3(hw, yr - th, 0), Vec3(-hw, yr - th, 0), Vec3(-hw, yl - th, hd), kWeathered * 0.8f);
    mb.sway = BM_TRIM;
    mb.BoxMinMax(m, Vec3(-hw, yl - th - 0.13f, -hd - 0.035f), Vec3(hw, yl + 0.015f, -hd + 0.01f), trim);   // fascia
    mb.BoxMinMax(m, Vec3(-hw, yl - th - 0.13f, hd - 0.01f), Vec3(hw, yl + 0.015f, hd + 0.035f), trim);
    for (int sx = -1; sx <= 1; sx += 2)
        for (int sz = -1; sz <= 1; sz += 2) {   // rake boards up the gable edges
            Vec3 a(sx * (hw + 0.02f), yl - 0.06f, sz * hd), b(sx * (hw + 0.02f), yr - 0.06f, 0);
            Vec3 dir = b - a; float len = Length(dir);
            mb.Box(OrientTo((a + b) * 0.5f, dir, Vec3(0, 1, 0)) * m, Vec3(0.035f, 0.11f, len * 0.5f), trim);
        }
    mb.BoxMinMax(m, Vec3(-hw - 0.04f, yr - 0.04f, -0.09f), Vec3(hw + 0.04f, yr + 0.06f, 0.09f), roofCol * 0.8f);   // ridge cap
    mb.sway = gableMat;
    float x = w * 0.5f;
    mb.Tri(m, Vec3(x, y0, -d * 0.5f), Vec3(x, y0, d * 0.5f), Vec3(x, y0 + rise, 0), gableCol);
    mb.Tri(m, Vec3(-x, y0, d * 0.5f), Vec3(-x, y0, -d * 0.5f), Vec3(-x, y0 + rise, 0), gableCol);
    mb.sway = 0;
}

// Painted sign lettering: text rasterised with GDI, merged into rectangles of raised paint,
// with a darker drop-shade behind, centred at (cx, cy) on the plane z (outside = -z).
void Lettering(MeshBuilder& mb, const Mat4& m, const char* text, float cx, float cy, float z, float maxW, float maxH, Vec3 col, Vec3 shade) {
#ifdef __EMSCRIPTEN__
    // text rasterised by the browser's canvas (see web/platform.js); first 8 bytes return W and H
    std::vector<u8> on(1 << 20);
    int wh = sr_text_raster(text, 44, 1, on.data(), (int)on.size());
    int W = wh >> 16, H = wh & 0xFFFF;
    if (W <= 0 || H <= 0) return;
    int x0 = W, x1 = -1, y0 = H, y1 = -1;
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) {
            bool v = on[y * W + x] > 127;
            on[y * W + x] = v;
            if (v) { x0 = std::min(x0, x); x1 = std::max(x1, x); y0 = std::min(y0, y); y1 = std::max(y1, y); }
        }
#else
    int len = (int)strlen(text);
    HDC dc = CreateCompatibleDC(nullptr);
    if (!dc) return;
    HFONT font = CreateFontA(-44, 0, 0, 0, FW_BOLD, 0, 0, 0, ANSI_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, NONANTIALIASED_QUALITY,
                             VARIABLE_PITCH | FF_ROMAN, "Georgia");
    HGDIOBJ oldF = SelectObject(dc, font);
    SIZE sz{}; GetTextExtentPoint32A(dc, text, len, &sz);
    int W = sz.cx + 8, H = sz.cy + 8;
    BITMAPINFO bi{}; bi.bmiHeader.biSize = sizeof(bi.bmiHeader); bi.bmiHeader.biWidth = W; bi.bmiHeader.biHeight = -H;
    bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32; bi.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    HBITMAP bmp = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!bmp || !bits) { SelectObject(dc, oldF); DeleteObject(font); DeleteDC(dc); return; }
    HGDIOBJ oldB = SelectObject(dc, bmp);
    memset(bits, 0, (size_t)W * H * 4);
    SetTextColor(dc, RGB(255, 255, 255)); SetBkMode(dc, TRANSPARENT);
    TextOutA(dc, 4, 4, text, len);
    GdiFlush();
    const u32* px = (const u32*)bits;
    std::vector<u8> on((size_t)W * H);
    int x0 = W, x1 = -1, y0 = H, y1 = -1;
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) {
            bool v = (px[y * W + x] & 0xFF) > 127;
            on[y * W + x] = v;
            if (v) { x0 = std::min(x0, x); x1 = std::max(x1, x); y0 = std::min(y0, y); y1 = std::max(y1, y); }
        }
    SelectObject(dc, oldB); SelectObject(dc, oldF); DeleteObject(bmp); DeleteObject(font); DeleteDC(dc);
#endif
    if (x1 < x0) return;
    float s = std::min(maxW / (x1 - x0 + 1), maxH / (y1 - y0 + 1));
    float ox = cx - (x0 + x1 + 1) * 0.5f * s, oy = cy + (y0 + y1 + 1) * 0.5f * s;
    std::vector<u8> used(on.size(), 0);
    float sh = s * 0.18f;
    for (int y = y0; y <= y1; y++)
        for (int x = x0; x <= x1; x++) {
            if (!on[y * W + x] || used[y * W + x]) continue;
            int xe = x;
            while (xe + 1 <= x1 && on[y * W + xe + 1] && !used[y * W + xe + 1]) xe++;
            int ye = y;
            for (;;) {
                if (ye + 1 > y1) break;
                bool full = true;
                for (int k = x; k <= xe && full; k++) full = on[(ye + 1) * W + k] && !used[(ye + 1) * W + k];
                if (!full) break;
                ye++;
            }
            for (int yy = y; yy <= ye; yy++) for (int k = x; k <= xe; k++) used[yy * W + k] = 1;
            float X0 = ox + x * s, X1 = ox + (xe + 1) * s, Y1 = oy - y * s, Y0 = oy - (ye + 1) * s;
            mb.BoxMinMax(m, Vec3(X0 + sh, Y0 - sh, z - 0.004f), Vec3(X1 + sh, Y1 - sh, z + 0.001f), shade);
            mb.BoxMinMax(m, Vec3(X0, Y0, z - 0.008f), Vec3(X1, Y1, z + 0.001f), col);
        }
}

// Covered boardwalk in front of a facade whose face is at z = fz.
void Porch(MeshBuilder& mb, float w, float fz, float roofY, Vec3 trim, bool tinRoof) {
    Mat4 I = Mat4::Identity();
    const float depth = 2.8f, x0 = -w / 2 - 0.3f, x1 = w / 2 + 0.3f, ze = fz - depth;
    mb.sway = BM_DECK;
    mb.BoxMinMax(I, Vec3(x0, 0.27f, ze), Vec3(x1, 0.35f, fz), kWeathered);
    mb.BoxMinMax(I, Vec3(-0.9f, 0.0f, ze - 0.62f), Vec3(0.9f, 0.12f, ze - 0.3f), kWeathered);    // steps
    mb.BoxMinMax(I, Vec3(-0.9f, 0.12f, ze - 0.32f), Vec3(0.9f, 0.24f, ze), kWeathered);
    mb.sway = BM_BOARDS;
    mb.BoxMinMax(I, Vec3(x0, 0.0f, ze), Vec3(x1, 0.27f, ze + 0.05f), kWeathered * 0.9f);          // skirt board
    mb.sway = BM_TRIM;
    int posts = std::max(3, (int)(w / 3.2f) + 1);
    float roofFront = roofY, roofBack = roofY + 0.4f;
    for (int i = 0; i < posts; i++) {
        float x = Lerp(-w / 2, w / 2, i / float(posts - 1));
        float pz = ze + 0.2f;
        mb.BoxMinMax(I, Vec3(x - 0.12f, 0.35f, pz - 0.12f), Vec3(x + 0.12f, 0.55f, pz + 0.12f), trim);              // base block
        mb.BoxMinMax(I, Vec3(x - 0.075f, 0.55f, pz - 0.075f), Vec3(x + 0.075f, roofFront - 0.12f, pz + 0.075f), trim);
        mb.BoxMinMax(I, Vec3(x - 0.11f, roofFront - 0.22f, pz - 0.11f), Vec3(x + 0.11f, roofFront - 0.1f, pz + 0.11f), trim); // capital
        for (int sgn = -1; sgn <= 1; sgn += 2) {   // diagonal brackets
            if ((i == 0 && sgn < 0) || (i == posts - 1 && sgn > 0)) continue;
            Vec3 a(x, roofFront - 0.75f, pz), b(x + sgn * 0.55f, roofFront - 0.14f, pz);
            Vec3 dir = b - a; float len = Length(dir);
            mb.Box(OrientTo((a + b) * 0.5f, dir, Vec3(0, 0, 1)), Vec3(0.035f, 0.035f, len * 0.5f), trim);
        }
    }
    // beam along the posts, rafters back to the facade
    mb.BoxMinMax(I, Vec3(x0, roofFront - 0.12f, ze + 0.1f), Vec3(x1, roofFront + 0.06f, ze + 0.3f), trim);
    for (float x = x0 + 0.2f; x < x1; x += 0.6f) {
        Vec3 a(x, roofFront - 0.02f, ze - 0.1f), b(x, roofBack - 0.02f, fz);
        Vec3 dir = b - a; float len = Length(dir);
        mb.Box(OrientTo((a + b) * 0.5f, dir, Vec3(0, 1, 0)), Vec3(0.035f, 0.07f, len * 0.5f), kWeathered);
    }
    // awning sheet (top roofing, bottom boards)
    float ex = 0.35f;
    mb.sway = tinRoof ? BM_TIN : BM_SHINGLE;
    Vec3 rc = tinRoof ? kTin : kShingle;
    mb.Quad(I, Vec3(x0 - ex, roofFront + 0.05f, ze - 0.2f), Vec3(x1 + ex, roofFront + 0.05f, ze - 0.2f), Vec3(x1 + ex, roofBack + 0.05f, fz), Vec3(x0 - ex, roofBack + 0.05f, fz), rc);
    mb.sway = BM_BOARDS;
    mb.Quad(I, Vec3(x0 - ex, roofFront + 0.04f, ze - 0.2f), Vec3(x0 - ex, roofBack + 0.04f, fz), Vec3(x1 + ex, roofBack + 0.04f, fz), Vec3(x1 + ex, roofFront + 0.04f, ze - 0.2f), kWeathered * 0.7f);
    mb.sway = BM_TRIM;
    mb.BoxMinMax(I, Vec3(x0 - ex, roofFront - 0.1f, ze - 0.24f), Vec3(x1 + ex, roofFront + 0.07f, ze - 0.19f), trim);   // fascia
    // hitching rail (raw wood)
    mb.BoxMinMax(I, Vec3(-w / 2, 0.92f, ze - 0.95f), Vec3(w / 2, 1.02f, ze - 0.85f), kWeathered);
    mb.BoxMinMax(I, Vec3(-w / 2, 0, ze - 0.96f), Vec3(-w / 2 + 0.12f, 1.02f, ze - 0.84f), kWeathered);
    mb.BoxMinMax(I, Vec3(w / 2 - 0.12f, 0, ze - 0.96f), Vec3(w / 2, 1.02f, ze - 0.84f), kWeathered);
    mb.sway = 0;
}

// Classic false-front frontier building. Front faces -Z.

// ------------------------------------------------------------------ interiors
// Furniture for the walk-in buildings. Each item is built in its own frame (front = -z) on the floor.
const Vec3 kBrass(0.55f, 0.42f, 0.16f), kLampGlass(0.95f, 0.72f, 0.36f);
constexpr float BM_LAMP = 0.96f;   // glass that glows day and night (interior lamps)

void Furniture(MeshBuilder& mb, const Furn& f, float ceil, Rng& rng, float fy = kFloorY) {
    const Mat4 M = Mat4::RotationY(f.yaw) * T(f.x, fy, f.z);
    auto box = [&](float x0, float y0, float z0, float x1, float y1, float z1, Vec3 c) { mb.BoxMinMax(M, Vec3(x0, y0, z0), Vec3(x1, y1, z1), c); };
    const Vec3 wood = kWoodPlank * 1.05f, dark = kWoodDark * 1.3f;
    const float sx = f.sx, sz = f.sz, h = f.h;
    mb.sway = BM_TRIM;
    switch (f.k) {
    case F_TABLE: {
        mb.Cylinder(T(0, h - 0.05f, 0) * M, sx, sx, 0.05f, 16, wood, true);
        mb.Cylinder(T(0, 0.05f, 0) * M, 0.055f, 0.045f, h - 0.1f, 8, dark, false);
        box(-sx * 0.55f, 0, -0.05f, sx * 0.55f, 0.06f, 0.05f, dark);
        box(-0.05f, 0, -sx * 0.55f, 0.05f, 0.06f, sx * 0.55f, dark);
        if (h > 0.6f) {   // a bottle, glasses and cards
            mb.sway = BM_GLASS;
            mb.Cylinder(T(rng.Range(-0.15f, 0.15f), h, rng.Range(-0.15f, 0.15f)) * M, 0.04f, 0.035f, 0.26f, 8, Vec3(0.05f, 0.11f, 0.05f), true);
            mb.Cylinder(T(0.22f, h, -0.12f) * M, 0.03f, 0.032f, 0.08f, 8, Vec3(0.12f, 0.11f, 0.08f), true);
            mb.sway = BM_SIGN;
            box(-0.25f, h, 0.1f, -0.12f, h + 0.008f, 0.19f, Vec3(0.75f, 0.72f, 0.66f));
        }
        break;
    }
    case F_CHAIR: {
        box(-0.21f, 0.44f, -0.2f, 0.21f, 0.48f, 0.21f, wood);
        for (int i = 0; i < 4; i++) {
            float x = (i & 1) ? 0.17f : -0.17f, z = (i & 2) ? 0.17f : -0.17f;
            box(x - 0.022f, 0, z - 0.022f, x + 0.022f, 0.44f, z + 0.022f, dark);
        }
        for (int i = -1; i <= 1; i += 2) box(i * 0.17f - 0.022f, 0.48f, -0.2f, i * 0.17f + 0.022f, h, -0.16f, dark);
        box(-0.19f, h - 0.14f, -0.2f, 0.19f, h - 0.04f, -0.17f, wood);
        box(-0.19f, 0.7f, -0.2f, 0.19f, 0.76f, -0.17f, wood);
        break;
    }
    case F_COUNTER: {
        box(-sx, 0, -sz, sx, h - 0.06f, sz, dark);
        box(-sx - 0.06f, h - 0.06f, -sz - 0.08f, sx + 0.06f, h, sz + 0.04f, wood * 1.15f);
        int panels = std::max(1, (int)(sx * 2 / 0.9f));
        float pw = sx * 2 / panels;
        for (int i = 0; i < panels; i++) {   // raised panels on the customer side
            float x0 = -sx + i * pw + 0.08f, x1 = -sx + (i + 1) * pw - 0.08f;
            box(x0, 0.2f, -sz - 0.025f, x1, h - 0.2f, -sz, dark * 1.25f);
        }
        box(-sx, 0, -sz - 0.04f, sx, 0.12f, -sz, kWoodDark);                  // kick board
        box(-sx, 0.16f, -sz - 0.2f, sx, 0.2f, -sz - 0.16f, kBrass);            // brass foot rail
        break;
    }
    case F_BACKBAR: {
        box(-sx, 0, -sz, sx, 1.0f, sz, dark);                                  // cabinet
        box(-sx - 0.04f, 1.0f, -sz - 0.04f, sx + 0.04f, 1.05f, sz, wood);
        mb.sway = BM_GLASS;
        box(-sx + 0.4f, 1.15f, sz - 0.03f, sx - 0.4f, 2.45f, sz - 0.01f, Vec3(0.035f, 0.035f, 0.04f));   // mirror
        mb.sway = BM_TRIM;
        for (int s2 = 0; s2 < 2; s2++) {
            float y = 1.45f + s2 * 0.5f;
            box(-sx, y, sz - 0.3f, sx, y + 0.03f, sz, wood);
            // bottles: body, shoulder, neck and cork, most with a paper label; amber, green and whiskey-filled clear glass
            for (float x = -sx + 0.12f; x < sx - 0.1f; x += rng.Range(0.085f, 0.16f)) {
                float pick = rng.F();
                Vec3 c = pick < 0.35f ? Vec3(0.34f, 0.16f, 0.05f) : (pick < 0.6f ? Vec3(0.09f, 0.22f, 0.08f) : (pick < 0.85f ? Vec3(0.5f, 0.3f, 0.1f) : Vec3(0.32f, 0.33f, 0.3f)));
                float r = rng.Range(0.028f, 0.038f), bh = rng.Range(0.15f, 0.22f), z = sz - rng.Range(0.12f, 0.2f);
                Mat4 B = T(x, y + 0.03f, z) * M;
                mb.sway = BM_TRIM;
                mb.Cylinder(B, r, r, bh, 10, c, true);
                mb.Cylinder(T(0, bh, 0) * B, r, r * 0.4f, 0.04f, 10, c, false);
                mb.Cylinder(T(0, bh + 0.04f, 0) * B, r * 0.38f, r * 0.36f, 0.06f, 8, c, true);
                mb.Cylinder(T(0, bh + 0.1f, 0) * B, r * 0.4f, r * 0.4f, 0.015f, 8, Vec3(0.45f, 0.32f, 0.18f), true);
                if (rng.Chance(0.75f)) {
                    mb.sway = BM_SIGN;
                    Vec3 lc = rng.Chance(0.5f) ? Vec3(0.78f, 0.72f, 0.56f) : (rng.Chance(0.5f) ? Vec3(0.62f, 0.2f, 0.12f) : Vec3(0.85f, 0.82f, 0.72f));
                    mb.Cylinder(T(0, bh * 0.25f, 0) * B, r * 1.03f, r * 1.03f, bh * 0.45f, 10, lc, false);
                }
            }
            mb.sway = BM_TRIM;
        }
        for (int g = 0; g < 9; g++) {                                            // glasses turned down on the cabinet top
            float gx = -sx + 0.5f + g * 0.11f + (g > 4 ? 1.6f : 0);
            mb.Cylinder(T(gx, 1.05f, -sz + 0.12f + 0.06f * (g & 1)) * M, 0.034f, 0.03f, 0.085f, 10, Vec3(0.42f, 0.44f, 0.42f), true);
        }
        box(-sx, 2.45f, -sz + 0.1f, sx, 2.7f, sz, dark);                        // cornice
        for (int i = -1; i <= 1; i += 2) box(i * sx - 0.08f, 1.05f, sz - 0.3f, i * sx + 0.08f, 2.45f, sz, dark);
        break;
    }
    case F_SHELF: {
        box(-sx, 0, sz - 0.03f, sx, h, sz, dark);                               // back board
        for (int i = -1; i <= 1; i += 2) box(i * sx - 0.03f, 0, -sz, i * sx + 0.03f, h, sz, dark);
        for (int r = 0; r < 4; r++) {
            float y = 0.12f + r * (h - 0.2f) / 3.6f;
            mb.sway = BM_TRIM;
            box(-sx, y, -sz, sx, y + 0.03f, sz, wood);
            if (r == 3 && y > h - 0.3f) continue;
            mb.sway = BM_SIGN;
            for (float x = -sx + 0.1f; x < sx - 0.12f;) {
                int kind = rng.Int(0, 2);
                Vec3 c = Vec3(rng.Range(0.25f, 0.7f), rng.Range(0.2f, 0.55f), rng.Range(0.12f, 0.4f));
                if (kind == 0) { mb.Cylinder(T(x + 0.05f, y + 0.03f, rng.Range(-0.1f, 0.05f)) * M, 0.045f, 0.045f, 0.13f, 7, c, true); x += 0.12f; }
                else if (kind == 1) { float bw = rng.Range(0.12f, 0.24f), bh = rng.Range(0.12f, 0.3f); box(x, y + 0.03f, -sz + 0.06f, x + bw, y + 0.03f + bh, sz - 0.05f, c); x += bw + 0.04f; }
                else { mb.Cylinder(T(x + 0.1f, y + 0.03f, 0) * M, 0.11f, 0.08f, 0.26f, 7, Vec3(0.62f, 0.56f, 0.42f), true); x += 0.24f; }
            }
        }
        mb.sway = BM_TRIM;
        box(-sx - 0.04f, h, -sz - 0.04f, sx + 0.04f, h + 0.06f, sz, wood);
        break;
    }
    case F_PIANO: {
        box(-sx, 0, -0.05f, sx, h, sz, kWoodDark * 0.9f);
        box(-sx, 0.68f, -sz, sx, 0.74f, -0.05f, kWoodDark * 0.9f);              // key bed
        mb.sway = BM_SIGN;
        box(-sx + 0.08f, 0.74f, -sz + 0.02f, sx - 0.08f, 0.76f, -0.1f, Vec3(0.78f, 0.75f, 0.68f));
        for (float x = -sx + 0.12f; x < sx - 0.1f; x += 0.055f)
            if ((int)((x + sx) / 0.055f) % 7 != 2) box(x, 0.76f, -0.18f, x + 0.022f, 0.79f, -0.1f, Vec3(0.03f));
        mb.sway = BM_TRIM;
        for (int i = -1; i <= 1; i += 2) box(i * (sx - 0.05f) - 0.04f, 0, -sz, i * (sx - 0.05f) + 0.04f, 0.68f, -sz + 0.08f, kWoodDark);
        box(-0.25f, 0, -sz - 0.55f, 0.25f, 0.48f, -sz - 0.25f, kWoodDark);       // stool
        break;
    }
    case F_STAIRS: {
        int n = (int)((h - fy) / 0.2f);
        float run = sz * 2 / n, rise = (h - fy) / n;
        for (int i = 0; i < n; i++) {
            float z0 = -sz + i * run;
            mb.sway = BM_DECK;
            box(-sx, i * rise, z0, sx, (i + 1) * rise, z0 + run + 0.02f, wood * 0.9f);
        }
        mb.sway = BM_TRIM;
        // banister on the open side
        for (int i = 0; i < n; i += 3) {
            float z = -sz + (i + 0.5f) * run, y = (i + 1) * rise;
            box(sx - 0.05f, y, z - 0.025f, sx - 0.0f, y + 0.85f, z + 0.025f, dark);
        }
        for (int i = 0; i < n - 1; i++) {
            float z = -sz + (i + 0.5f) * run, y = (i + 1) * rise + 0.85f;
            box(sx - 0.07f, y, z, sx + 0.02f, y + 0.06f, z + run, dark);
        }
        box(-sx, h - fy - 0.025f, sz - 1.8f, sx, h - fy - 0.005f, sz, Vec3(0.02f, 0.018f, 0.015f));   // stairwell (dark opening)
        break;
    }
    case F_DESK: {
        box(-sx - 0.04f, h - 0.05f, -sz - 0.04f, sx + 0.04f, h, sz + 0.04f, wood);
        for (int i = -1; i <= 1; i += 2) box(i * sx - (i > 0 ? 0.42f : 0), 0, -sz, i * sx + (i < 0 ? 0.42f : 0), h - 0.05f, sz, dark);
        box(-sx, 0.1f, -sz, sx, h - 0.05f, -sz + 0.03f, dark);
        mb.sway = BM_SIGN;
        box(-0.3f, h, -0.1f, 0.0f, h + 0.01f, 0.15f, Vec3(0.78f, 0.74f, 0.64f));
        box(0.1f, h, 0.0f, 0.32f, h + 0.06f, 0.18f, Vec3(0.18f, 0.12f, 0.08f));
        break;
    }
    case F_CELL: {
        mb.sway = BM_TRIM;
        const Vec3 iron = kIron * 1.4f;
        for (float x = -sx; x <= sx + 0.01f; x += 0.15f) box(x - 0.012f, 0, -sz - 0.012f, x + 0.012f, h, -sz + 0.012f, iron);
        for (int r = 0; r < 3; r++) { float y = r == 0 ? 0.05f : (r == 1 ? h * 0.5f : h - 0.06f); box(-sx, y, -sz - 0.025f, sx, y + 0.05f, -sz + 0.025f, iron); }
        for (float z = -sz; z <= sz + 0.01f; z += 0.15f) box(sx - 0.012f, 0, z - 0.012f, sx + 0.012f, h, z + 0.012f, iron);
        box(-sx, h - 0.06f, -sz, sx, h, sz, iron);
        // cot and bucket
        box(-sx + 0.15f, 0.35f, sz - 0.85f, -sx + 2.0f, 0.45f, sz - 0.1f, kWoodDark);
        mb.sway = BM_SIGN;
        box(-sx + 0.2f, 0.45f, sz - 0.8f, -sx + 1.95f, 0.52f, sz - 0.15f, Vec3(0.32f, 0.26f, 0.18f));
        mb.sway = BM_TRIM;
        for (int i = 0; i < 4; i++) { float x = -sx + 0.2f + (i & 1) * 1.7f, z = sz - 0.8f + (i >> 1) * 0.6f; box(x - 0.03f, 0, z - 0.03f, x + 0.03f, 0.35f, z + 0.03f, kWoodDark); }
        mb.Cylinder(T(sx - 0.4f, 0, sz - 0.4f) * M, 0.15f, 0.17f, 0.3f, 8, kWeathered, true);
        break;
    }
    case F_SAFE: {
        const Vec3 iron = Vec3(0.09f, 0.1f, 0.09f);
        box(-sx, 0, -sz, sx, h, sz, iron);
        box(-sx + 0.08f, 0.12f, -sz - 0.03f, sx - 0.08f, h - 0.12f, -sz, iron * 1.3f);
        mb.Cylinder(Mat4::RotationX(PI / 2) * T(0.1f, h * 0.55f, -sz - 0.03f) * M, 0.09f, 0.09f, 0.04f, 12, kBrass, true);
        box(-sx + 0.25f, h * 0.45f, -sz - 0.08f, -sx + 0.3f, h * 0.65f, -sz - 0.03f, kBrass);
        mb.sway = BM_SIGN;
        box(-sx * 0.6f, h - 0.32f, -sz - 0.031f, sx * 0.6f, h - 0.2f, -sz - 0.03f, Vec3(0.55f, 0.42f, 0.14f));
        break;
    }
    case F_SOFA: {
        Vec3 c(0.36f, 0.08f, 0.06f);
        mb.sway = BM_SIGN;
        box(-sx, 0.12f, -sz, sx, 0.45f, sz, c);
        box(-sx, 0.45f, sz - 0.2f, sx, h, sz, c * 0.95f);
        for (int i = -1; i <= 1; i += 2) box(i * sx - (i > 0 ? 0.16f : 0), 0.45f, -sz, i * sx + (i < 0 ? 0.16f : 0), 0.66f, sz, c * 0.9f);
        mb.sway = BM_TRIM;
        for (int i = 0; i < 4; i++) { float x = (i & 1) ? sx - 0.08f : -sx + 0.08f, z = (i & 2) ? sz - 0.08f : -sz + 0.08f; box(x - 0.03f, 0, z - 0.03f, x + 0.03f, 0.12f, z + 0.03f, kWoodDark); }
        break;
    }
    case F_BENCH: {
        box(-sx, 0.42f, -sz, sx, 0.46f, sz, wood);
        box(-sx, 0.46f, sz - 0.04f, sx, 0.95f, sz, wood);
        for (int i = -1; i <= 1; i += 2) box(i * (sx - 0.1f) - 0.03f, 0, -sz + 0.04f, i * (sx - 0.1f) + 0.03f, 0.42f, sz - 0.04f, dark);
        break;
    }
    case F_STOVE: {
        const Vec3 iron = Vec3(0.07f, 0.07f, 0.075f);
        box(-sx, 0.15f, -sz, sx, 0.85f, sz, iron);
        box(-sx - 0.04f, 0.85f, -sz - 0.04f, sx + 0.04f, 0.9f, sz + 0.04f, iron * 1.3f);
        for (int i = 0; i < 4; i++) { float x = (i & 1) ? sx - 0.05f : -sx + 0.05f, z = (i & 2) ? sz - 0.05f : -sz + 0.05f; box(x - 0.03f, 0, z - 0.03f, x + 0.03f, 0.15f, z + 0.03f, iron); }
        mb.Cylinder(T(0, 0.9f, 0.05f) * M, 0.07f, 0.07f, ceil - fy - 0.9f, 8, iron, false);
        mb.sway = BM_LAMP;   // embers behind the grate
        box(-0.12f, 0.3f, -sz - 0.005f, 0.12f, 0.42f, -sz, Vec3(0.9f, 0.35f, 0.08f));
        break;
    }
    case F_BARREL: {
        mb.Cylinder(M, sx, sx * 1.08f, h * 0.5f, 12, kWoodPlank * 0.9f, false);
        mb.Cylinder(T(0, h * 0.5f, 0) * M, sx * 1.08f, sx, h * 0.5f, 12, kWoodPlank * 0.9f, true);
        for (int i = 0; i < 3; i++) mb.Cylinder(T(0, 0.08f + i * (h - 0.2f) * 0.5f, 0) * M, sx * 1.1f, sx * 1.1f, 0.05f, 12, kIron, false);
        break;
    }
    case F_CRATE: {
        box(-sx, 0, -sz, sx, h, sz, kWoodPlank * 1.1f);
        for (int i = -1; i <= 1; i += 2) { box(-sx - 0.01f, 0, i * sz - 0.03f, sx + 0.01f, 0.06f, i * sz + 0.03f, kWoodDark); box(-sx - 0.01f, h - 0.06f, i * sz - 0.03f, sx + 0.01f, h, i * sz + 0.03f, kWoodDark); }
        break;
    }
    case F_RUG: {
        mb.sway = BM_SIGN;
        box(-sx, 0, -sz, sx, 0.012f, sz, Vec3(0.38f, 0.12f, 0.08f));
        box(-sx + 0.12f, 0.012f, -sz + 0.12f, sx - 0.12f, 0.016f, sz - 0.12f, Vec3(0.24f, 0.16f, 0.1f));
        box(-sx + 0.3f, 0.016f, -sz + 0.3f, sx - 0.3f, 0.019f, sz - 0.3f, Vec3(0.42f, 0.3f, 0.14f));
        break;
    }
    case F_POSTER: {
        mb.sway = BM_SIGN;
        float y0 = h - sx * 1.4f;
        box(-sx, y0, -0.012f, sx, h, 0.0f, Vec3(0.72f, 0.66f, 0.52f));
        box(-sx * 0.7f, y0 + sx * 0.55f, -0.016f, sx * 0.7f, h - sx * 0.35f, -0.012f, Vec3(0.2f, 0.16f, 0.12f));   // portrait
        box(-sx * 0.8f, h - sx * 0.28f, -0.016f, sx * 0.8f, h - sx * 0.1f, -0.012f, Vec3(0.12f, 0.08f, 0.06f));     // WANTED
        break;
    }
    case F_BARS: {
        const Vec3 b = kBrass * 0.9f;
        float y0 = 1.1f;
        box(-sx, h - 0.05f, -0.03f, sx, h, 0.03f, b);
        for (float x = -sx; x <= sx + 0.01f; x += 0.12f) {
            if (fabsf(x - 1.15f) < 0.35f) continue;   // the teller's window
            box(x - 0.01f, y0, -0.01f, x + 0.01f, h, 0.01f, b);
        }
        break;
    }
    case F_LAMP: {
        // a hanging hurricane lantern: ceiling rod and bail, tin smoke cap, a bulging glass globe in a wire guard
        // with the flame inside, side air tubes down to the fuel font
        const float top = ceil - fy, y0 = top - 1.08f;
        const Vec3 tin = Vec3(0.16f, 0.15f, 0.13f), tinD = tin * 0.7f;
        auto at = [&](float y) { return T(0, y, 0) * M; };
        box(-0.008f, top - 0.74f, -0.008f, 0.008f, top, 0.008f, kIron);                         // rod
        mb.Cylinder(Mat4::RotationZ(PI / 2) * T(0.002f, top - 0.785f, 0) * M, 0.045f, 0.045f, 0.004f, 10, kIron, false);  // bail
        mb.Cylinder(at(y0), 0.075f, 0.082f, 0.05f, 16, tin);                                    // fuel font
        mb.Cylinder(at(y0 + 0.05f), 0.05f, 0.04f, 0.018f, 12, kBrass);                          // burner
        mb.Cylinder(at(y0 + 0.215f), 0.08f, 0.074f, 0.02f, 16, tin);                            // globe plate
        mb.Cone(at(y0 + 0.235f), 0.072f, 0.06f, 16, tinD);                                      // smoke cap
        for (int i = -1; i <= 1; i += 2) {                                                      // air tubes
            box(i * 0.098f - 0.006f, y0 + 0.02f, -0.006f, i * 0.098f + 0.006f, y0 + 0.23f, 0.006f, tin);
        }
        for (int i = 0; i < 4; i++) {                                                           // wire guard
            float a2 = PI / 4 + i * PI / 2, gx = cosf(a2) * 0.068f, gz = sinf(a2) * 0.068f;
            box(gx - 0.002f, y0 + 0.068f, gz - 0.002f, gx + 0.002f, y0 + 0.215f, gz + 0.002f, kIron);
        }
        mb.Cylinder(at(y0 + 0.14f), 0.069f, 0.069f, 0.003f, 16, kIron, false);
        mb.sway = BM_LAMP;
        mb.Cylinder(at(y0 + 0.068f), 0.038f, 0.06f, 0.072f, 16, kLampGlass * 0.42f, false);     // globe, smoked amber
        mb.Cylinder(at(y0 + 0.14f), 0.06f, 0.036f, 0.075f, 16, kLampGlass * 0.42f, false);
        mb.Cone(at(y0 + 0.07f), 0.009f, 0.045f, 8, Vec3(1.0f, 0.86f, 0.55f));                  // flame
        mb.sway = BM_TRIM;
        break;
    }
    case F_RACK: {
        box(-sx, 0.9f, -0.04f, sx, 1.0f, 0.0f, dark);
        box(-sx, 1.75f, -0.04f, sx, 1.85f, 0.0f, dark);
        for (int i = 0; i < 3; i++) {
            float x = -sx + 0.3f + i * (sx * 2 - 0.6f) / 2;
            box(x - 0.02f, 0.95f, -0.1f, x + 0.02f, 2.15f, -0.06f, kIron);
            box(x - 0.035f, 0.95f, -0.12f, x + 0.035f, 1.35f, -0.05f, kWoodPlank);
        }
        break;
    }
    case F_KEYS: {
        box(-sx, 1.2f, -0.03f, sx, h, 0.0f, dark);
        for (int r = 0; r < 3; r++)
            for (int c = 0; c < 6; c++) {
                float x = -sx + 0.12f + c * (sx * 2 - 0.24f) / 5, y = 1.35f + r * 0.16f;
                box(x - 0.015f, y - 0.06f, -0.05f, x + 0.015f, y, -0.03f, kBrass);
            }
        break;
    }
    case F_BED: {   // iron-framed bed, quilt, pillow at the +z (head) end
        const Vec3 iron = Vec3(0.12f, 0.11f, 0.1f);
        for (int i = 0; i < 4; i++) { float x = (i & 1) ? sx - 0.03f : -sx + 0.03f, z = (i & 2) ? sz - 0.03f : -sz + 0.03f; box(x - 0.025f, 0, z - 0.025f, x + 0.025f, (i & 2) ? h : 0.7f, z + 0.025f, iron); }
        box(-sx, h - 0.06f, sz - 0.05f, sx, h - 0.02f, sz - 0.01f, iron);
        for (float x = -sx + 0.15f; x < sx - 0.1f; x += 0.16f) box(x - 0.01f, 0.45f, sz - 0.04f, x + 0.01f, h - 0.04f, sz - 0.02f, iron);
        box(-sx, 0.62f, -sz - 0.04f, sx, 0.66f, -sz, iron);
        box(-sx + 0.02f, 0.3f, -sz + 0.02f, sx - 0.02f, 0.36f, sz - 0.02f, kWoodDark);
        mb.sway = BM_SIGN;
        box(-sx + 0.03f, 0.36f, -sz + 0.03f, sx - 0.03f, 0.52f, sz - 0.05f, Vec3(0.78f, 0.74f, 0.66f));            // mattress
        box(-sx + 0.01f, 0.5f, -sz + 0.02f, sx - 0.01f, 0.58f, sz - 0.45f, Vec3(0.42f, 0.16f, 0.12f));             // quilt
        box(-sx + 0.05f, 0.42f, -sz + 0.0f, sx - 0.05f, 0.5f, -sz + 0.03f, Vec3(0.4f, 0.15f, 0.11f));             // quilt hem
        box(-sx + 0.12f, 0.52f, sz - 0.42f, sx - 0.12f, 0.64f, sz - 0.1f, Vec3(0.86f, 0.84f, 0.8f));              // pillow
        break;
    }
    case F_DRESSER: {
        box(-sx, 0.08f, -sz, sx, h - 0.04f, sz, wood);
        box(-sx - 0.03f, h - 0.04f, -sz - 0.03f, sx + 0.03f, h, sz, wood * 1.1f);
        for (int r = 0; r < 3; r++) {
            float y = 0.14f + r * (h - 0.25f) / 3;
            box(-sx + 0.05f, y, -sz - 0.02f, sx - 0.05f, y + (h - 0.25f) / 3 - 0.05f, -sz, dark);
            box(-0.06f, y + 0.12f, -sz - 0.05f, 0.06f, y + 0.15f, -sz - 0.02f, kBrass);
        }
        mb.sway = BM_GLASS;   // looking glass on top
        box(-sx * 0.6f, h + 0.05f, sz - 0.04f, sx * 0.6f, h + 0.75f, sz - 0.02f, Vec3(0.035f, 0.035f, 0.04f));
        mb.sway = BM_TRIM;
        box(-sx * 0.65f, h, sz - 0.05f, sx * 0.65f, h + 0.05f, sz, dark);
        box(-sx * 0.65f, h + 0.75f, sz - 0.05f, sx * 0.65f, h + 0.8f, sz, dark);
        break;
    }
    case F_PEW: {   // seat with the back on -z: the congregation faces +z
        box(-sx, 0.42f, -sz + 0.02f, sx, 0.47f, sz, wood);
        box(-sx, 0.47f, -sz, sx, h, -sz + 0.05f, wood * 0.95f);
        box(-sx, h - 0.05f, -sz - 0.03f, sx, h, -sz + 0.07f, dark);
        for (int i = -1; i <= 1; i += 2) box(i * sx - 0.04f, 0, -sz, i * sx + 0.04f, 0.75f, sz, dark);
        box(-sx, 0.08f, sz - 0.06f, sx, 0.14f, sz, dark);   // kneeler rail
        break;
    }
    case F_ALTAR: {
        box(-sx, 0, -sz, sx, h - 0.05f, sz, dark);
        box(-sx - 0.05f, h - 0.05f, -sz - 0.05f, sx + 0.05f, h, sz + 0.05f, wood);
        mb.sway = BM_SIGN;
        box(-sx - 0.02f, h, -sz - 0.06f, sx + 0.02f, h + 0.01f, sz - 0.1f, Vec3(0.86f, 0.84f, 0.78f));   // altar cloth
        box(-sx * 0.3f, h - 0.5f, -sz - 0.065f, sx * 0.3f, h + 0.01f, -sz - 0.055f, Vec3(0.5f, 0.12f, 0.1f));
        mb.sway = BM_TRIM;
        for (int i = -1; i <= 1; i += 2) {   // candlesticks
            mb.Cylinder(T(i * sx * 0.7f, h, 0.1f) * M, 0.05f, 0.03f, 0.3f, 8, kBrass, true);
            mb.sway = BM_LAMP;
            mb.Cylinder(T(i * sx * 0.7f, h + 0.3f, 0.1f) * M, 0.015f, 0.015f, 0.1f, 6, Vec3(1.0f, 0.75f, 0.35f), true);
            mb.sway = BM_TRIM;
        }
        break;
    }
    case F_PULPIT: {
        box(-sx, 0, -sz, sx, h - 0.1f, sz, dark);
        box(-sx - 0.05f, h - 0.15f, -sz - 0.08f, sx + 0.05f, h - 0.1f, sz, wood);
        box(-sx - 0.05f, h - 0.1f, -sz, sx + 0.05f, h, -sz + 0.25f, wood);   // slanted book rest (stepped)
        mb.sway = BM_SIGN;
        box(-0.15f, h, -sz + 0.02f, 0.15f, h + 0.04f, -sz + 0.22f, Vec3(0.14f, 0.07f, 0.05f));   // the book
        break;
    }
    case F_CROSS: {
        float y0 = h - 2.0f;
        box(-0.07f, y0, -0.06f, 0.07f, h, 0.0f, dark);
        box(-0.55f, h - 0.62f, -0.06f, 0.55f, h - 0.48f, 0.0f, dark);
        break;
    }
    case F_STALL: {   // a horse stall: plank partitions either side, a low gate across the front (-z)
        const Vec3 pl = kWoodPlank * 0.85f;
        for (int i = -1; i <= 1; i += 2) {
            box(i * sx - 0.04f, 0, -sz, i * sx + 0.04f, h, sz, pl);
            box(i * sx - 0.06f, 0, -sz - 0.06f, i * sx + 0.06f, h + 0.5f, -sz + 0.06f, dark);   // post
        }
        box(-sx, 0.95f, -sz - 0.03f, sx, 1.05f, -sz + 0.03f, dark);
        box(-sx, 0.45f, -sz - 0.03f, sx, 0.55f, -sz + 0.03f, dark);
        mb.sway = BM_SIGN;   // straw bedding, a feed trough at the back
        box(-sx + 0.05f, 0, -sz + 0.05f, sx - 0.05f, 0.04f, sz - 0.05f, Vec3(0.62f, 0.52f, 0.28f));
        mb.sway = BM_TRIM;
        box(-sx + 0.2f, 0.5f, sz - 0.45f, sx - 0.2f, 0.85f, sz - 0.05f, dark);
        break;
    }
    case F_HAY: {   // stacked bales
        mb.sway = BM_SIGN;
        int layers = std::max(1, (int)(h / 0.42f));
        for (int ly = 0; ly < layers; ly++)
            for (float x = -sx + (ly & 1) * 0.3f; x < sx - 0.4f; x += 0.95f) {
                Vec3 c = Vec3(0.72f, 0.6f, 0.3f) * rng.Range(0.85f, 1.08f);
                box(x, ly * 0.42f, -sz, std::min(x + 0.9f, sx), ly * 0.42f + 0.4f, sz, c);
            }
        break;
    }
    case F_LOFTLADDER: {
        float top = ceil - fy;
        for (int i = -1; i <= 1; i += 2) box(i * 0.25f - 0.03f, 0, -0.04f, i * 0.25f + 0.03f, top, 0.04f, dark);
        for (float y = 0.3f; y < top - 0.1f; y += 0.32f) box(-0.25f, y, -0.02f, 0.25f, y + 0.04f, 0.02f, wood);
        mb.sway = BM_BOARDS;   // the loft hatch above it
        box(-0.5f, top - 0.02f, -0.6f, 0.5f, top + 0.02f, 0.3f, Vec3(0.02f, 0.018f, 0.015f));
        break;
    }
    }
    mb.sway = 0;
}

// An opening through a wall: jambs, head and threshold from the outside face (z0) to the inside face (z1),
// with the door leaf swung back into the room against the wall.
void OpenDoorway(MeshBuilder& mb, float z0, float z1, float dh, float y0, float top, float floorY, Vec3 trim, Vec3 leaf, bool leafIn = true) {
    Mat4 I = Mat4::Identity();
    mb.sway = BM_TRIM;
    for (int sx = -1; sx <= 1; sx += 2) {
        mb.BoxMinMax(I, Vec3(sx * dh - (sx > 0 ? 0 : 0.12f), y0, z0 - 0.05f), Vec3(sx * dh + (sx > 0 ? 0.12f : 0), top + 0.12f, z0 + 0.01f), trim);
        mb.BoxMinMax(I, Vec3(sx * dh - 0.02f, y0, z0), Vec3(sx * dh + 0.02f, top, z1), trim * 0.9f);
    }
    mb.BoxMinMax(I, Vec3(-dh - 0.16f, top, z0 - 0.06f), Vec3(dh + 0.16f, top + 0.2f, z0 + 0.01f), trim);
    mb.BoxMinMax(I, Vec3(-dh, top - 0.02f, z0), Vec3(dh, top, z1), trim * 0.9f);
    mb.sway = BM_DECK;
    mb.BoxMinMax(I, Vec3(-dh, floorY - 0.06f, z0 - 0.02f), Vec3(dh, floorY, z1 + 0.01f), kWeathered * 0.9f);
    if (!leafIn) { mb.sway = 0; return; }
    mb.sway = BM_TRIM;
    Mat4 H = Mat4::RotationY(-2.8f) * T(-dh, 0, z1);
    mb.BoxMinMax(H, Vec3(0.0f, floorY + 0.02f, 0.0f), Vec3(dh * 2 - 0.04f, top - 0.04f, 0.05f), leaf);
    for (int r = 0; r < 3; r++) mb.BoxMinMax(H, Vec3(0.1f, floorY + 0.15f + r * (top - floorY - 0.3f) / 3, -0.01f), Vec3(dh * 2 - 0.14f, floorY + 0.1f + (r + 1) * (top - floorY - 0.3f) / 3, 0.06f), leaf * 0.85f);
    mb.BoxMinMax(H, Vec3(dh * 2 - 0.18f, 1.0f + floorY, -0.05f), Vec3(dh * 2 - 0.12f, 1.06f + floorY, 0.0f), kBrass);
    mb.sway = 0;
}

// Four walls of thickness t inside the footprint, with a doorway through the front (-z) wall.
void HollowWalls(MeshBuilder& mb, float w, float d, float y0, float y1, float t, float dh, float top, Vec3 col, float sway) {
    Mat4 I = Mat4::Identity();
    mb.sway = sway;
    mb.BoxMinMax(I, Vec3(-w / 2, y0, d / 2 - t), Vec3(w / 2, y1, d / 2), col);
    mb.BoxMinMax(I, Vec3(-w / 2, y0, -d / 2), Vec3(-w / 2 + t, y1, d / 2 - t), col);
    mb.BoxMinMax(I, Vec3(w / 2 - t, y0, -d / 2), Vec3(w / 2, y1, d / 2 - t), col);
    mb.BoxMinMax(I, Vec3(-w / 2 + t, y0, -d / 2), Vec3(-dh, y1, -d / 2 + t), col);
    mb.BoxMinMax(I, Vec3(dh, y0, -d / 2), Vec3(w / 2 - t, y1, -d / 2 + t), col);
    if (top < y1) mb.BoxMinMax(I, Vec3(-dh, top, -d / 2), Vec3(dh, y1, -d / 2 + t), col);
    mb.sway = 0;
}

// Floor, ceiling with beams, the furniture and the windows' inner panes for any walk-in building.
void InteriorFill(MeshBuilder& mb, int type, float w, float d, float h, Vec3 floorCol, Vec3 ceilCol, bool beams,
                  const std::vector<Vec4>& panes /* x: wall (0 front, 1 left, 2 right), y: centre, z: sill, w: (width, height) packed as width + height*16 */) {
    Mat4 I = Mat4::Identity();
    const InteriorShape S = GetInteriorShape(type, w, d, h);
    const InteriorLayout L = GetInteriorLayout(type, w, d, h);
    const float t = S.wallT, fy = S.floor;
    mb.sway = BM_DECK;
    mb.BoxMinMax(I, Vec3(-w / 2 + t, fy - 0.08f, -d / 2 + t), Vec3(w / 2 - t, fy, d / 2 - t), floorCol);
    mb.sway = BM_BOARDS;
    mb.BoxMinMax(I, Vec3(-w / 2 + t, L.ceil, -d / 2 + t), Vec3(w / 2 - t, L.ceil + 0.08f, d / 2 - t), ceilCol);
    if (beams) {
        mb.sway = BM_TRIM;
        for (float z = -d / 2 + 1.4f; z < d / 2 - 0.8f; z += 2.2f)
            mb.BoxMinMax(I, Vec3(-w / 2 + t, L.ceil - 0.18f, z - 0.08f), Vec3(w / 2 - t, L.ceil, z + 0.08f), kWoodDark * 1.2f);
    }
    gUnlitGlass = 0.975f;
    for (const Vec4& p : panes) {
        float pw = fmodf(p.w, 16.0f), ph = floorf(p.w / 16.0f) / 16.0f;
        if (p.x < 0.5f) Window(mb, Mat4::RotationY(PI), -p.y, p.z, d / 2 - t, pw, ph, false, kTrimDark * 1.6f);
        else if (p.x < 1.5f) Window(mb, Mat4::RotationY(-PI / 2), p.y, p.z, w / 2 - t, pw, ph, false, kTrimDark * 1.6f);
        else Window(mb, Mat4::RotationY(PI / 2), -p.y, p.z, w / 2 - t, pw, ph, false, kTrimDark * 1.6f);
    }
    gUnlitGlass = BM_GLASS;
    Rng rng((u32)(type * 911 + (int)(w * 17) + (int)(d * 5)));
    for (const Furn& f : L.furn) Furniture(mb, f, L.ceil, rng, fy);
    mb.sway = 0;
}
// pane packing helper: width (< 16) and height
inline float PaneWH(float pw, float ph) { return pw + floorf(ph * 16.0f) * 16.0f; }

// Hollow shell, doorway, floor, ceiling and furniture for a walk-in false-front building.
void InteriorShell(MeshBuilder& mb, int type, float w, float d, float h, float fz, float top, Vec3 wall, Vec3 trim, float wallMat = BM_CLAPBOARD) {
    Mat4 I = Mat4::Identity();
    const float t = kWallT, dh = kDoorHalf;
    const InteriorLayout L = GetInteriorLayout(type, w, d, h);
    const float ceil = L.ceil;
    mb.sway = wallMat;
    mb.BoxMinMax(I, Vec3(-w / 2, 0.32f, d / 2 - t), Vec3(w / 2, h, d / 2), wall);
    mb.BoxMinMax(I, Vec3(-w / 2, 0.32f, -d / 2), Vec3(-w / 2 + t, h, d / 2 - t), wall);
    mb.BoxMinMax(I, Vec3(w / 2 - t, 0.32f, -d / 2), Vec3(w / 2, h, d / 2 - t), wall);
    // the street wall and the false front are one thick wall with the doorway through it
    mb.BoxMinMax(I, Vec3(-w / 2 - 0.1f, 0.32f, fz), Vec3(-dh, top, -d / 2 + t), wall * 1.03f);
    mb.BoxMinMax(I, Vec3(dh, 0.32f, fz), Vec3(w / 2 + 0.1f, top, -d / 2 + t), wall * 1.03f);
    mb.BoxMinMax(I, Vec3(-dh, kDoorH, fz), Vec3(dh, top, -d / 2 + t), wall * 1.03f);
    // doorway: jambs through the wall, head, threshold
    mb.sway = BM_TRIM;
    for (int sx = -1; sx <= 1; sx += 2) {
        mb.BoxMinMax(I, Vec3(sx * dh - (sx > 0 ? 0 : 0.12f), 0.32f, fz - 0.05f), Vec3(sx * dh + (sx > 0 ? 0.12f : 0), kDoorH + 0.12f, fz + 0.01f), trim);
        mb.BoxMinMax(I, Vec3(sx * dh - 0.02f, 0.32f, fz), Vec3(sx * dh + 0.02f, kDoorH, -d / 2 + t), trim * 0.9f);
    }
    mb.BoxMinMax(I, Vec3(-dh - 0.16f, kDoorH, fz - 0.06f), Vec3(dh + 0.16f, kDoorH + 0.2f, fz + 0.01f), trim);
    mb.BoxMinMax(I, Vec3(-dh, kDoorH - 0.02f, fz), Vec3(dh, kDoorH, -d / 2 + t), trim * 0.9f);
    mb.sway = BM_DECK;
    mb.BoxMinMax(I, Vec3(-dh, 0.28f, fz - 0.02f), Vec3(dh, kFloorY, -d / 2 + t + 0.01f), kWeathered * 0.9f);
    // door leaves, swung open into the room
    mb.sway = BM_TRIM;
    const float hingeZ = -d / 2 + t;
    if (type == INT_SALOON) {   // batwing doors
        for (int s = -1; s <= 1; s += 2) {
            Mat4 H = Mat4::RotationY(s * 1.0f) * T(s * dh, 0, hingeZ);
            float x0 = s < 0 ? 0.0f : -dh + 0.02f, x1 = s < 0 ? dh - 0.02f : 0.0f;
            mb.BoxMinMax(H, Vec3(x0, 0.95f, 0.0f), Vec3(x1, 2.05f, 0.04f), kWoodDark * 1.4f);
            for (float y = 1.15f; y < 1.95f; y += 0.12f) mb.BoxMinMax(H, Vec3(x0 + 0.05f, y, -0.005f), Vec3(x1 - 0.05f, y + 0.05f, 0.045f), kWoodDark * 1.1f);
        }
    } else {
        Mat4 H = Mat4::RotationY(-2.8f) * T(-dh, 0, hingeZ);   // swung right back against the wall
        mb.BoxMinMax(H, Vec3(0.0f, kFloorY + 0.02f, 0.0f), Vec3(dh * 2 - 0.04f, kDoorH - 0.04f, 0.05f), kTrimDark * 1.4f);
        for (int r = 0; r < 3; r++) mb.BoxMinMax(H, Vec3(0.1f, kFloorY + 0.15f + r * 0.72f, -0.01f), Vec3(dh * 2 - 0.14f, kFloorY + 0.75f + r * 0.72f, 0.06f), kTrimDark * 1.15f);
        mb.BoxMinMax(H, Vec3(dh * 2 - 0.18f, 1.25f, -0.05f), Vec3(dh * 2 - 0.12f, 1.31f, 0.0f), kBrass);
    }
    // floor, wainscot and chair rail, ceiling and beams
    mb.sway = BM_DECK;
    mb.BoxMinMax(I, Vec3(-w / 2 + t, kFloorY - 0.06f, -d / 2 + t), Vec3(w / 2 - t, kFloorY, d / 2 - t), kWoodPlank * 0.8f);
    const Vec3 wain = kWoodDark * 1.5f;
    auto wainscot = [&](Vec3 a, Vec3 b) {
        mb.sway = BM_BOARDS; mb.BoxMinMax(I, Vec3(a.x, kFloorY, a.z), Vec3(b.x, 1.15f, b.z), wain);
        mb.sway = BM_TRIM; mb.BoxMinMax(I, Vec3(a.x, 1.15f, a.z), Vec3(b.x, 1.21f, b.z), kWoodDark);
    };
    float wi = 0.025f;
    wainscot(Vec3(-w / 2 + t, 0, -d / 2 + t), Vec3(-w / 2 + t + wi, 0, d / 2 - t));
    wainscot(Vec3(w / 2 - t - wi, 0, -d / 2 + t), Vec3(w / 2 - t, 0, d / 2 - t));
    wainscot(Vec3(-w / 2 + t, 0, d / 2 - t - wi), Vec3(w / 2 - t, 0, d / 2 - t));
    wainscot(Vec3(-w / 2 + t, 0, -d / 2 + t), Vec3(-dh - 0.12f, 0, -d / 2 + t + wi));
    wainscot(Vec3(dh + 0.12f, 0, -d / 2 + t), Vec3(w / 2 - t, 0, -d / 2 + t + wi));
    mb.sway = BM_BOARDS;
    mb.BoxMinMax(I, Vec3(-w / 2 + t, ceil, -d / 2 + t), Vec3(w / 2 - t, ceil + 0.08f, d / 2 - t), kWoodPlank * 0.62f);
    mb.sway = BM_TRIM;
    for (float z = -d / 2 + 1.6f; z < d / 2 - 1.0f; z += 2.4f) mb.BoxMinMax(I, Vec3(-w / 2 + t, ceil - 0.2f, z - 0.09f), Vec3(w / 2 - t, ceil, z + 0.09f), kWoodDark * 1.2f);
    // the windows seen from inside: panes that show the daylight outside
    gUnlitGlass = 0.975f;
    for (int i = 0; i < 2; i++) {
        float z = Lerp(-d / 4, d / 4, (float)i);
        Window(mb, Mat4::RotationY(-PI / 2), z, 1.25f, w / 2 - t, 1.0f, 1.35f, false, trim);
        Window(mb, Mat4::RotationY(PI / 2), -z, 1.25f, w / 2 - t, 1.0f, 1.35f, false, trim);
    }
    float side = std::max(1.7f, w * 0.3f);
    Window(mb, Mat4::RotationY(PI), -side, 0.95f, d / 2 - t, 1.5f, 1.8f, false, trim);
    Window(mb, Mat4::RotationY(PI), side, 0.95f, d / 2 - t, 1.5f, 1.8f, false, trim);
    gUnlitGlass = BM_GLASS;
    // furniture
    Rng rng((u32)(type * 977 + (int)(w * 13)));
    for (const Furn& f : L.furn) Furniture(mb, f, ceil, rng);
    mb.sway = 0;
}

MeshBuilder FalseFront(float w, float d, float h, float frontH, Vec3 wall, Vec3 sign, bool twoStory, bool balcony, const char* name, Vec3 trim, bool tin, int interior = 0) {
    MeshBuilder mb;
    Mat4 I = Mat4::Identity();
    float fz = -d / 2 - 0.2f;
    mb.sway = BM_STONE;
    mb.BoxMinMax(I, Vec3(-w / 2 - 0.06f, -0.6f, -d / 2), Vec3(w / 2 + 0.06f, 0.32f, d / 2 + 0.06f), kFootStone);
    mb.sway = BM_CLAPBOARD;
    if (!interior) mb.BoxMinMax(I, Vec3(-w / 2, 0.32f, -d / 2), Vec3(w / 2, h, d / 2), wall);
    mb.sway = BM_TRIM;
    for (int sx = -1; sx <= 1; sx += 2) {   // back corner boards
        mb.BoxMinMax(I, Vec3(sx * w / 2 - 0.08f, 0.32f, d / 2 - 0.08f), Vec3(sx * w / 2 + 0.08f, h, d / 2 + 0.08f), trim);
        mb.BoxMinMax(I, Vec3(sx * w / 2 - 0.08f, h - 0.3f, -d / 2), Vec3(sx * w / 2 + 0.08f, h, d / 2), trim);   // frieze board under the eaves
    }
    GableRoof(mb, Mat4::RotationY(PI / 2), d - 0.1f, w, h, 1.4f, 0.4f, tin ? BM_TIN : BM_SHINGLE, tin ? kTin : kShingle, BM_CLAPBOARD, wall, trim, 0.0f);
    // false front facade with pilasters and a bracketed cornice
    float top = h + frontH;
    mb.sway = BM_CLAPBOARD;
    if (interior) InteriorShell(mb, interior, w, d, h, fz, top, wall, trim);
    else mb.BoxMinMax(I, Vec3(-w / 2 - 0.1f, 0.32f, fz), Vec3(w / 2 + 0.1f, top, -d / 2), wall * 1.03f);
    mb.sway = BM_TRIM;
    for (int sx = -1; sx <= 1; sx += 2) {
        mb.BoxMinMax(I, Vec3(sx * (w / 2 + 0.1f) - 0.18f, 0.32f, fz - 0.06f), Vec3(sx * (w / 2 + 0.1f) + 0.18f, top - 0.4f, fz + 0.01f), trim);
        mb.BoxMinMax(I, Vec3(sx * (w / 2 + 0.1f) - 0.24f, 0.32f, fz - 0.09f), Vec3(sx * (w / 2 + 0.1f) + 0.24f, 0.62f, fz + 0.01f), trim);   // plinth
    }
    mb.BoxMinMax(I, Vec3(-w / 2 - 0.3f, top - 0.45f, fz - 0.08f), Vec3(w / 2 + 0.3f, top - 0.1f, fz + 0.01f), trim);       // frieze
    for (float x = -w / 2 - 0.15f; x <= w / 2 + 0.16f; x += 0.75f)                                                         // brackets
        mb.BoxMinMax(I, Vec3(x - 0.05f, top - 0.42f, fz - 0.4f), Vec3(x + 0.05f, top - 0.02f, fz - 0.08f), trim);
    mb.BoxMinMax(I, Vec3(-w / 2 - 0.42f, top - 0.04f, fz - 0.52f), Vec3(w / 2 + 0.42f, top + 0.16f, fz + 0.01f), kTrimDark); // cap
    mb.BoxMinMax(I, Vec3(-w / 2 - 0.3f, h + 0.02f, fz - 0.14f), Vec3(w / 2 + 0.3f, h + 0.16f, fz + 0.01f), trim);         // belt course
    // sign board with lettering
    float sy0 = h + 0.3f, sy1 = top - 0.6f;
    mb.sway = BM_SIGN;
    mb.BoxMinMax(I, Vec3(-w * 0.38f, sy0, fz - 0.07f), Vec3(w * 0.38f, sy1, fz + 0.01f), sign);
    mb.sway = BM_TRIM;
    mb.BoxMinMax(I, Vec3(-w * 0.38f - 0.07f, sy0 - 0.07f, fz - 0.1f), Vec3(w * 0.38f + 0.07f, sy0, fz + 0.01f), kTrimDark);
    mb.BoxMinMax(I, Vec3(-w * 0.38f - 0.07f, sy1, fz - 0.1f), Vec3(w * 0.38f + 0.07f, sy1 + 0.07f, fz + 0.01f), kTrimDark);
    mb.BoxMinMax(I, Vec3(-w * 0.38f - 0.07f, sy0, fz - 0.1f), Vec3(-w * 0.38f, sy1, fz + 0.01f), kTrimDark);
    mb.BoxMinMax(I, Vec3(w * 0.38f, sy0, fz - 0.1f), Vec3(w * 0.38f + 0.07f, sy1, fz + 0.01f), kTrimDark);
    mb.sway = BM_SIGN;
    Lettering(mb, I, name, 0, (sy0 + sy1) * 0.5f, fz - 0.07f, w * 0.66f, (sy1 - sy0) * 0.62f, Vec3(0.78f, 0.72f, 0.58f), sign * 0.4f);
    // storefront: glazed door between tall display windows
    if (!interior) Door(mb, I, 0, 0.35f, fz, 1.15f, 2.35f, kTrimDark * 1.4f, trim, true);
    float side = std::max(1.7f, w * 0.3f);
    Window(mb, I, -side, 0.95f, fz, 1.5f, 1.8f, true, trim);
    Window(mb, I, side, 0.95f, fz, 1.5f, 1.8f, true, trim);
    if (twoStory) {
        for (int i = -1; i <= 1; i++) Window(mb, I, i * w * 0.3f, h * 0.55f + 0.4f, fz, 0.95f, 1.45f, true, trim);
        if (balcony) {
            float by = h * 0.5f;
            mb.sway = BM_DECK;
            mb.BoxMinMax(I, Vec3(-w / 2 - 0.3f, by, fz - 2.6f), Vec3(w / 2 + 0.3f, by + 0.18f, fz), kWeathered);
            mb.sway = BM_TRIM;
            mb.BoxMinMax(I, Vec3(-w / 2 - 0.3f, by + 0.92f, fz - 2.62f), Vec3(w / 2 + 0.3f, by + 1.02f, fz - 2.5f), trim);
            mb.BoxMinMax(I, Vec3(-w / 2 - 0.3f, by + 0.24f, fz - 2.6f), Vec3(w / 2 + 0.3f, by + 0.3f, fz - 2.54f), trim);
            for (float x = -w / 2; x <= w / 2 + 0.01f; x += 0.3f)
                mb.BoxMinMax(I, Vec3(x - 0.022f, by + 0.3f, fz - 2.585f), Vec3(x + 0.022f, by + 0.92f, fz - 2.545f), trim);
        }
    }
    // side windows (rotated frame: the side wall's face sits at z = -w/2)
    for (int i = 0; i < 2; i++) {
        float z = Lerp(-d / 4, d / 4, (float)i);
        Window(mb, Mat4::RotationY(-PI / 2), z, 1.25f, -w / 2, 1.0f, 1.35f, true, trim);
        Window(mb, Mat4::RotationY(PI / 2), -z, 1.25f, -w / 2, 1.0f, 1.35f, true, trim);
    }
    Porch(mb, w, fz, balcony ? h * 0.5f : 3.2f, trim, tin);
    return mb;
}

// Round-log cabin with saddle-notched corners, chinking, shingle roof and a small porch.
MeshBuilder Cabin(float w, float d, Vec3 wall, bool chimney, bool walkIn = false) {
    MeshBuilder mb;
    Mat4 I = Mat4::Identity();
    Rng rng((u32)(w * 100 + d * 7));
    const float base = 0.3f, course = 0.29f, rad = 0.155f;
    const int courses = 9;
    float eave = base + courses * course;
    mb.sway = BM_STONE;
    mb.BoxMinMax(I, Vec3(-w / 2 - 0.1f, -0.6f, -d / 2 - 0.1f), Vec3(w / 2 + 0.1f, base, d / 2 + 0.1f), kFootStone);
    const InteriorShape S = GetInteriorShape(INT_CABIN, w, d, 0);
    mb.sway = BM_SIGN;   // chinking between the logs
    if (walkIn) HollowWalls(mb, w - 0.08f, d - 0.08f, base, eave, 0.04f, S.doorHalf, S.doorTop, Vec3(0.62f, 0.57f, 0.48f), BM_SIGN);
    else mb.BoxMinMax(I, Vec3(-w / 2 + 0.04f, base, -d / 2 + 0.04f), Vec3(w / 2 - 0.04f, eave, d / 2 - 0.04f), Vec3(0.62f, 0.57f, 0.48f));
    mb.sway = BM_TRIM;
    mb.sway = BM_TRIM;
    auto log = [&](Vec3 a, Vec3 b, float r, Vec3 col) {
        Vec3 mid = (a + b) * 0.5f + Vec3(0, rng.Range(-0.01f, 0.01f), 0);
        float rm = r * rng.Range(0.95f, 1.06f);
        std::vector<LoftRing> R = {LoftRing(a, r, r, r, 2, col), LoftRing(mid, rm, rm, rm, 2, col), LoftRing(b, r * 0.94f, r * 0.94f, r * 0.94f, 2, col)};
        LoftRing c0 = R.front(); c0.ru = c0.rwPos = c0.rwNeg = r * 0.7f; c0.c = a - Normalize(b - a) * 0.03f;
        LoftRing c1 = R.back(); c1.ru = c1.rwPos = c1.rwNeg = r * 0.66f; c1.c = b + Normalize(b - a) * 0.03f;
        LoftRing e0 = c0; e0.ru = e0.rwPos = e0.rwNeg = 0; e0.c = a - Normalize(b - a) * 0.035f;
        LoftRing e1 = c1; e1.ru = e1.rwPos = e1.rwNeg = 0; e1.c = b + Normalize(b - a) * 0.035f;
        R.insert(R.begin(), c0); R.insert(R.begin(), e0); R.push_back(c1); R.push_back(e1);
        mb.Loft(I, R, 10, Vec3(0, 1, 0));
    };
    for (int i = 0; i < courses; i++) {
        float y = base + i * course + rad;
        for (int sz = -1; sz <= 1; sz += 2) {
            Vec3 c = wall * rng.Range(0.82f, 1.15f);
            if (walkIn && sz < 0 && y - rad < S.doorTop) {   // the front logs stop at the doorway
                log(Vec3(-w / 2 - 0.32f, y, sz * d / 2), Vec3(-S.doorHalf - 0.03f, y, sz * d / 2), rad, c);
                log(Vec3(S.doorHalf + 0.03f, y, sz * d / 2), Vec3(w / 2 + 0.32f, y, sz * d / 2), rad, c * rng.Range(0.92f, 1.08f));
            } else
                log(Vec3(-w / 2 - 0.32f, y, sz * d / 2), Vec3(w / 2 + 0.32f, y, sz * d / 2), rad, c);
        }
        for (int sx = -1; sx <= 1; sx += 2) {
            Vec3 c = wall * rng.Range(0.82f, 1.15f);
            log(Vec3(sx * w / 2, y + course * 0.5f, -d / 2 - 0.32f), Vec3(sx * w / 2, y + course * 0.5f, d / 2 + 0.32f), rad, c);
        }
    }
    GableRoof(mb, I, w, d, eave + 0.1f, 1.9f, 0.55f, BM_SHINGLE, kShingle, BM_BOARDS, kWeathered, kWeathered * 0.9f);
    float fz = -d / 2 - rad;
    if (walkIn) {
        OpenDoorway(mb, fz, -d / 2 + S.wallT, S.doorHalf, base, S.doorTop, S.floor, kWeathered * 0.8f, kWeathered * 0.75f);
        InteriorFill(mb, INT_CABIN, w, d, eave, kWoodPlank * 0.7f, kWeathered * 0.85f, true,
                     {Vec4(0, -w * 0.3f, 1.1f, PaneWH(0.8f, 0.95f)), Vec4(0, w * 0.3f, 1.1f, PaneWH(0.8f, 0.95f))});
    } else
        Door(mb, I, 0, base, fz, 1.0f, 2.05f, kWeathered * 0.8f, kWeathered * 0.75f);
    Window(mb, I, -w * 0.3f, 1.1f, fz, 0.8f, 0.95f, true, kWeathered * 0.8f);
    Window(mb, I, w * 0.3f, 1.1f, fz, 0.8f, 0.95f, true, kWeathered * 0.8f);
    if (chimney) {
        mb.sway = BM_STONE;
        mb.BoxMinMax(I, Vec3(w / 2 - 0.05f, -0.4f, -0.55f), Vec3(w / 2 + 0.85f, eave - 0.4f, 0.55f), kFootStone);
        mb.BoxMinMax(I, Vec3(w / 2 + 0.05f, eave - 0.4f, -0.4f), Vec3(w / 2 + 0.7f, eave + 2.6f, 0.4f), kFootStone);
        mb.BoxMinMax(I, Vec3(w / 2 + 0.0f, eave + 2.6f, -0.45f), Vec3(w / 2 + 0.75f, eave + 2.75f, 0.45f), kFootStone * 0.85f);
    }
    // porch with a shed roof on two posts
    mb.sway = BM_DECK;
    mb.BoxMinMax(I, Vec3(-w / 2, 0.15f, fz - 1.9f), Vec3(w / 2, 0.3f, fz), kWeathered);
    mb.sway = BM_TRIM;
    for (int sx = -1; sx <= 1; sx += 2)
        mb.BoxMinMax(I, Vec3(sx * (w / 2 - 0.3f) - 0.08f, 0.3f, fz - 1.8f), Vec3(sx * (w / 2 - 0.3f) + 0.08f, 2.3f, fz - 1.64f), kWeathered);
    mb.BoxMinMax(I, Vec3(-w / 2, 2.25f, fz - 1.82f), Vec3(w / 2, 2.4f, fz - 1.62f), kWeathered);
    mb.sway = BM_SHINGLE;
    mb.Quad(I, Vec3(-w / 2 - 0.2f, 2.4f, fz - 2.1f), Vec3(w / 2 + 0.2f, 2.4f, fz - 2.1f), Vec3(w / 2 + 0.2f, 2.85f, fz), Vec3(-w / 2 - 0.2f, 2.85f, fz), kShingle);
    mb.sway = BM_BOARDS;
    mb.Quad(I, Vec3(-w / 2 - 0.2f, 2.38f, fz - 2.1f), Vec3(-w / 2 - 0.2f, 2.83f, fz), Vec3(w / 2 + 0.2f, 2.83f, fz), Vec3(w / 2 + 0.2f, 2.38f, fz - 2.1f), kWeathered * 0.7f);
    mb.sway = 0;
    return mb;
}

// Painted clapboard frame house with a front porch.
MeshBuilder FrameHouse(float w, float d, Vec3 wall, Vec3 trim, bool walkIn = false) {
    MeshBuilder mb;
    Mat4 I = Mat4::Identity();
    const float h = 3.2f;
    mb.sway = BM_STONE;
    mb.BoxMinMax(I, Vec3(-w / 2 - 0.06f, -0.6f, -d / 2 - 0.06f), Vec3(w / 2 + 0.06f, 0.45f, d / 2 + 0.06f), kFootStone);
    const InteriorShape S = GetInteriorShape(INT_HOUSE, w, d, h);
    mb.sway = BM_CLAPBOARD;
    if (walkIn) HollowWalls(mb, w, d, 0.45f, h, S.wallT, S.doorHalf, S.doorTop, wall, BM_CLAPBOARD);
    else mb.BoxMinMax(I, Vec3(-w / 2, 0.45f, -d / 2), Vec3(w / 2, h, d / 2), wall);
    mb.sway = BM_TRIM;
    for (int sx = -1; sx <= 1; sx += 2)
        for (int sz = -1; sz <= 1; sz += 2)
            mb.BoxMinMax(I, Vec3(sx * w / 2 - 0.08f, 0.45f, sz * d / 2 - 0.08f), Vec3(sx * w / 2 + 0.08f, h, sz * d / 2 + 0.08f), trim);
    GableRoof(mb, I, w, d, h, 2.0f, 0.45f, BM_SHINGLE, kShingle, BM_CLAPBOARD, wall, trim);
    float fz = -d / 2;
    if (walkIn) {
        OpenDoorway(mb, fz, -d / 2 + S.wallT, S.doorHalf, 0.45f, S.doorTop, S.floor, trim, kTrimDark * 1.6f);
        // papered walls and a wainscot inside
        mb.sway = BM_SIGN;
        const float t = S.wallT, ix = w / 2 - t, iz = d / 2 - t;
        Vec3 paper(0.52f, 0.47f, 0.36f), wain = kWoodPlank * 0.65f;
        auto lining = [&](Vec3 a, Vec3 b, Vec3 col) { mb.BoxMinMax(I, a, b, col); };
        lining(Vec3(-ix, 1.15f, iz - 0.01f), Vec3(ix, S.ceil, iz), paper);
        lining(Vec3(-ix, 1.15f, -iz), Vec3(-ix + 0.01f, S.ceil, iz), paper);
        lining(Vec3(ix - 0.01f, 1.15f, -iz), Vec3(ix, S.ceil, iz), paper);
        lining(Vec3(-ix, 1.15f, -iz), Vec3(-S.doorHalf, S.ceil, -iz + 0.01f), paper);
        lining(Vec3(S.doorHalf, 1.15f, -iz), Vec3(ix, S.ceil, -iz + 0.01f), paper);
        mb.sway = BM_BOARDS;
        lining(Vec3(-ix, S.floor, iz - 0.03f), Vec3(ix, 1.15f, iz), wain);
        lining(Vec3(-ix, S.floor, -iz), Vec3(-ix + 0.03f, 1.15f, iz), wain);
        lining(Vec3(ix - 0.03f, S.floor, -iz), Vec3(ix, 1.15f, iz), wain);
        lining(Vec3(-ix, S.floor, -iz), Vec3(-S.doorHalf, 1.15f, -iz + 0.03f), wain);
        lining(Vec3(S.doorHalf, S.floor, -iz), Vec3(ix, 1.15f, -iz + 0.03f), wain);
        InteriorFill(mb, INT_HOUSE, w, d, h, kWoodPlank * 0.85f, wall * 0.95f, false,
                     {Vec4(0, -w * 0.3f, 1.2f, PaneWH(0.9f, 1.4f)), Vec4(0, w * 0.3f, 1.2f, PaneWH(0.9f, 1.4f)),
                      Vec4(1, 0, 1.2f, PaneWH(0.9f, 1.4f)), Vec4(2, 0, 1.2f, PaneWH(0.9f, 1.4f))});
    } else
        Door(mb, I, 0, 0.45f, fz, 1.0f, 2.2f, kTrimDark * 1.6f, trim, true);
    Window(mb, I, -w * 0.3f, 1.2f, fz, 0.9f, 1.4f, true, trim);
    Window(mb, I, w * 0.3f, 1.2f, fz, 0.9f, 1.4f, true, trim);
    Window(mb, Mat4::RotationY(-PI / 2), 0, 1.2f, -w / 2, 0.9f, 1.4f, true, trim);
    Window(mb, Mat4::RotationY(PI / 2), 0, 1.2f, -w / 2, 0.9f, 1.4f, true, trim);
    mb.sway = BM_DECK;
    mb.BoxMinMax(I, Vec3(-w / 2, 0.3f, fz - 2.0f), Vec3(w / 2, 0.45f, fz), kWeathered);
    mb.sway = BM_TRIM;
    for (int i = 0; i < 3; i++) {
        float x = Lerp(-w / 2 + 0.2f, w / 2 - 0.2f, i / 2.0f);
        mb.BoxMinMax(I, Vec3(x - 0.07f, 0.45f, fz - 1.9f), Vec3(x + 0.07f, 2.6f, fz - 1.76f), trim);
    }
    mb.BoxMinMax(I, Vec3(-w / 2, 1.0f, fz - 1.88f), Vec3(w / 2, 1.06f, fz - 1.8f), trim);   // porch rail
    for (float x = -w / 2 + 0.1f; x < w / 2; x += 0.22f)
        if (fabsf(x) > 0.6f) mb.BoxMinMax(I, Vec3(x - 0.02f, 0.45f, fz - 1.86f), Vec3(x + 0.02f, 1.0f, fz - 1.82f), trim);
    mb.sway = BM_SHINGLE;
    mb.Quad(I, Vec3(-w / 2 - 0.25f, 2.62f, fz - 2.2f), Vec3(w / 2 + 0.25f, 2.62f, fz - 2.2f), Vec3(w / 2 + 0.25f, 3.1f, fz), Vec3(-w / 2 - 0.25f, 3.1f, fz), kShingle);
    mb.sway = BM_BOARDS;
    mb.Quad(I, Vec3(-w / 2 - 0.25f, 2.6f, fz - 2.2f), Vec3(-w / 2 - 0.25f, 3.08f, fz), Vec3(w / 2 + 0.25f, 3.08f, fz), Vec3(w / 2 + 0.25f, 2.6f, fz - 2.2f), kWeathered * 0.75f);
    mb.sway = 0;
    return mb;
}

// ---- realistic trees: bark-textured limbs and alpha-tested foliage cards (mesh.hlsl, Foliage.cpp)
// Vertex encoding: |normal| = 1 ordinary, 2 + 0.4*ao foliage card (colour = u, v, layer/8; the normal is
// the canopy's rounded normal so the crown shades as one soft mass), 3 conifer bark, 4 broadleaf bark
// (colour = bark tint). Vertex alpha stays the wind sway weight.
constexpr float kBarkPine = 3.0f, kBarkLeaf = 4.0f;

void Limb(MeshBuilder& mb, Vec3 A, Vec3 B, float rA, float rB, int seg, Vec3 tint, float kind, float swayA, float swayB, int rings = 1, Rng* rng = nullptr, float wobble = 0) {
    Vec3 d = Normalize(B - A);
    Vec3 ref = fabsf(d.y) < 0.9f ? Vec3(0, 1, 0) : Vec3(1, 0, 0);
    Vec3 u = Normalize(Cross(ref, d)), w = Cross(d, u);
    u32 base = (u32)mb.v.size();
    for (int r = 0; r <= rings; r++) {
        float t = (float)r / rings;
        Vec3 c = Lerp(A, B, t);
        if (rng && wobble > 0 && r > 0 && r < rings) c += (u * rng->Range(-1, 1) + w * rng->Range(-1, 1)) * wobble;
        float rad = Lerp(rA, rB, t);
        for (int s = 0; s < seg; s++) {
            float a = TAU * s / seg;
            Vec3 n = w * cosf(a) + u * sinf(a);
            mb.AddVertex(c + n * rad, n * kind, tint, Lerp(swayA, swayB, t));
        }
    }
    for (int r = 0; r < rings; r++)
        for (int s = 0; s < seg; s++) {
            u32 bi = base + r * seg + s, bj = base + r * seg + (s + 1) % seg;
            u32 ti = bi + seg, tj = bj + seg;
            mb.idx.insert(mb.idx.end(), {bj, ti, tj, bj, bi, ti});
        }
}

struct Crown { Vec3 c, r; };
// One double-sided foliage card: v runs from `base` along `along`, u across.
void Card(MeshBuilder& mb, Vec3 base, Vec3 along, Vec3 across, float len, float wid, int layer, float sway0, float sway1, const Crown& cr, float ao0, float ao1) {
    Vec3 p[4] = {base - across * (wid * 0.5f), base + across * (wid * 0.5f), base + along * len + across * (wid * 0.5f), base + along * len - across * (wid * 0.5f)};
    const float uu[4] = {0, 1, 1, 0}, vv[4] = {0, 0, 1, 1};
    u32 b0 = (u32)mb.v.size();
    for (int k = 0; k < 4; k++) {
        Vec3 q = p[k] - cr.c;
        Vec3 n = Normalize(Vec3(q.x / cr.r.x, q.y / cr.r.y, q.z / cr.r.z) + Vec3(0, 0.2f, 0));
        float ao = Clamp(vv[k] < 0.5f ? ao0 : ao1, 0.0f, 1.0f);
        mb.AddVertex(p[k], n * (2.0f + 0.4f * ao), Vec3(uu[k], vv[k], layer / 8.0f), vv[k] < 0.5f ? sway0 : sway1);
    }
    mb.idx.insert(mb.idx.end(), {b0, b0 + 1, b0 + 2, b0, b0 + 2, b0 + 3, b0, b0 + 2, b0 + 1, b0, b0 + 3, b0 + 2});
}

// Ponderosa-style pine: tall clear trunk, whorls of drooping branches clad in needle sprays.
void Pine(MeshBuilder& mb, Rng& rng, float height, bool lod) {
    const Vec3 bark(0.33f, 0.22f, 0.15f);
    Limb(mb, Vec3(0, -0.3f, 0), Vec3(0, height * 0.97f, 0), height * 0.024f, height * 0.004f, lod ? 5 : 9, bark, kBarkPine, 0, 0.12f, lod ? 1 : 4, &rng, height * 0.004f);
    float crownBase = height * rng.Range(0.28f, 0.36f);
    Crown cr{Vec3(0, (crownBase + height) * 0.5f, 0), Vec3(height * 0.24f, (height - crownBase) * 0.55f, height * 0.24f)};
    int whorls = lod ? 6 : 13;
    for (int wI = 0; wI < whorls; wI++) {
        float t = (wI + rng.Range(-0.2f, 0.2f)) / (whorls - 1);
        t = Clamp(t, 0.0f, 1.0f);
        float y = Lerp(crownBase, height * 0.95f, t);
        float len = (height * 0.27f * powf(1.0f - t, 0.85f) + 0.7f) * rng.Range(0.85f, 1.1f);
        int nb = lod ? 4 : rng.Int(5, 7);
        float a0 = rng.Range(0, TAU);
        for (int bI = 0; bI < nb; bI++) {
            float a = a0 + bI * TAU / nb + rng.Range(-0.3f, 0.3f);
            Vec3 h(cosf(a), 0, sinf(a));
            Vec3 dir = Normalize(h + Vec3(0, Lerp(-0.35f, 0.45f, t) + rng.Range(-0.1f, 0.1f), 0));
            Vec3 root(h.x * height * 0.012f, y, h.z * height * 0.012f);
            float swayR = 0.04f + 0.10f * t, swayT = swayR + 0.12f;
            if (!lod) Limb(mb, root, root + dir * len * 0.92f, 0.035f + 0.07f * (1 - t), 0.012f, 4, bark * 0.9f, kBarkPine, swayR, swayT);
            Vec3 side = Normalize(Cross(Vec3(0, 1, 0), dir));
            Vec3 up = Normalize(Cross(dir, side));
            int nc = lod ? 1 : std::max(1, (int)(len / 1.5f + 0.5f));
            for (int c = 0; c < nc; c++) {
                float s0 = len * (lod ? 0.05f : (float)c / nc * 0.8f);
                float L = lod ? len * 1.05f : std::min(len - s0 + 0.3f, 2.4f);
                float W = L * (lod ? 1.05f : 0.85f);
                Vec3 b = root + dir * s0 + Vec3(0, -0.15f * s0 / std::max(len, 0.1f), 0);
                float ao0 = Clamp(0.25f + 0.75f * (s0 / std::max(len, 0.1f)), 0.0f, 1.0f) * Lerp(0.6f, 1.0f, t);
                float ao1 = Lerp(0.6f, 1.0f, t);
                // flat spray plus one tilted copy, so the branch reads from the side and from below
                float tilt = rng.Range(-0.25f, 0.25f);
                Vec3 acrossA = Normalize(side + up * tilt);
                Card(mb, b, dir, acrossA, L, W, 0, swayR, swayT, cr, ao0, ao1);
                Vec3 acrossB = Normalize(side * 0.35f + up * (tilt > 0 ? -1.0f : 1.0f));
                Card(mb, b, dir, acrossB, L, W * 0.8f, 0, swayR, swayT, cr, ao0, ao1);
            }
        }
    }
    // leader
    Vec3 top(0, height * 0.9f, 0);
    for (int k = 0; k < 2; k++) {
        float a = k * PI * 0.5f + 0.3f;
        Card(mb, top, Vec3(0, 1, 0), Vec3(cosf(a), 0, sinf(a)), height * 0.14f, height * 0.08f, 0, 0.18f, 0.3f, cr, 0.9f, 1.0f);
    }
}

// Aspen: pale slender trunk, loose oval crown of fluttering leaf clusters.
void Aspen(MeshBuilder& mb, Rng& rng, float height, int leafLayer, bool lod) {
    const Vec3 bark(0.62f, 0.60f, 0.54f);
    Limb(mb, Vec3(0, -0.2f, 0), Vec3(0, height * 0.9f, 0), 0.17f, 0.04f, lod ? 5 : 8, bark, kBarkLeaf, 0, 0.15f, lod ? 1 : 3, &rng, 0.08f);
    Crown cr{Vec3(0, height * 0.68f, 0), Vec3(height * 0.22f, height * 0.3f, height * 0.22f)};
    if (!lod)
        for (int i = 0; i < 6; i++) {
            float a = rng.Range(0, TAU), y = height * rng.Range(0.45f, 0.8f);
            Vec3 dir = Normalize(Vec3(cosf(a), rng.Range(0.6f, 1.2f), sinf(a)));
            Vec3 r0(0, y, 0);
            Limb(mb, r0, r0 + dir * height * rng.Range(0.15f, 0.25f), 0.05f, 0.012f, 4, bark * 0.8f, kBarkLeaf, 0.1f, 0.25f);
        }
    int cards = lod ? 16 : 85;
    for (int i = 0; i < cards; i++) {
        Vec3 q = rng.InSphere();
        float rr = Length(q);
        q = q * (0.55f + 0.45f / std::max(rr, 0.3f) * rr);   // bias toward the shell
        Vec3 pos = cr.c + Vec3(q.x * cr.r.x, q.y * cr.r.y, q.z * cr.r.z);
        Vec3 out = Normalize(pos - Vec3(0, pos.y - 0.3f * (pos.y - cr.c.y), 0) + Vec3(0, 0.6f, 0));
        Vec3 side = Normalize(Cross(rng.OnSphere(), out));
        float L = (lod ? 3.0f : 1.7f) * rng.Range(0.85f, 1.2f) * height / 10.0f;
        Vec3 b = pos - out * L * 0.35f;
        float ao = Clamp(0.25f + 0.85f * Length(q) * Length(q), 0.0f, 1.0f) * Lerp(0.75f, 1.0f, (q.y + 1) * 0.5f);
        Card(mb, b, out, side, L, L, leafLayer, 0.3f, 0.45f, cr, ao * 0.8f, ao);
    }
}

// Oak: thick short trunk, spreading limbs, broad clumped crown.
// spread > 1 widens the crown into a valley-oak umbrella; nl lobes give each variant its own silhouette
void Oak(MeshBuilder& mb, Rng& rng, float height, bool lod, float spread = 1.0f, int nl = 5) {
    const Vec3 bark(0.24f, 0.19f, 0.14f);
    float trunkTop = height * Lerp(0.42f, 0.34f, Saturate(spread - 1.0f));
    Limb(mb, Vec3(0, -0.3f, 0), Vec3(0, trunkTop, 0), 0.55f, 0.38f, lod ? 6 : 10, bark, kBarkLeaf, 0, 0.02f, lod ? 1 : 3, &rng, 0.06f);
    std::vector<Crown> lobes;
    for (int i = 0; i < nl; i++) {
        float a = i * TAU / nl + rng.Range(-0.4f, 0.4f);
        float rr = height * rng.Range(0.2f, 0.34f) * spread;
        // outer lobes sit lower and flatter, so the crown droops at its edge instead of reading as a ball
        float y = height * (rng.Range(0.6f, 0.78f) - 0.08f * (spread - 1.0f) - 0.05f * (rr / (height * 0.34f * spread)));
        Vec3 c(cosf(a) * rr, y, sinf(a) * rr);
        float lr = height * rng.Range(0.17f, 0.25f);
        lobes.push_back({c, Vec3(lr, lr * rng.Range(0.6f, 0.8f), lr)});
        Vec3 r0(0, trunkTop * 0.95f, 0);
        if (!lod) {
            Vec3 mid = Lerp(r0, c, 0.55f) + Vec3(0, height * 0.04f, 0);
            Limb(mb, r0, mid, 0.26f, 0.15f, 6, bark, kBarkLeaf, 0.02f, 0.06f);
            Limb(mb, mid, c, 0.15f, 0.05f, 5, bark, kBarkLeaf, 0.06f, 0.14f);
        }
    }
    lobes.push_back({Vec3(rng.Range(-0.05f, 0.05f) * height, height * 0.85f, rng.Range(-0.05f, 0.05f) * height), Vec3(height * 0.24f, height * 0.16f, height * 0.24f)});
    Crown whole{Vec3(0, height * 0.7f, 0), Vec3(height * 0.48f * spread, height * 0.3f, height * 0.48f * spread)};
    int cards = lod ? 34 : (int)(120 * spread);
    for (int i = 0; i < cards; i++) {
        const Crown& L0 = lobes[i % lobes.size()];
        Vec3 q = rng.InSphere();
        q = q * (0.6f + 0.4f * Length(q));
        Vec3 pos = L0.c + Vec3(q.x * L0.r.x, q.y * L0.r.y, q.z * L0.r.z);
        Vec3 out = Normalize((pos - whole.c) * 0.6f + Normalize(q + Vec3(0, 0.3f, 0)));
        Vec3 side = Normalize(Cross(rng.OnSphere(), out));
        float L = (lod ? 3.2f : 2.2f) * rng.Range(0.85f, 1.2f) * height / 11.0f;
        Vec3 b = pos - out * L * 0.35f;
        Vec3 qw = pos - whole.c;
        float shell = Clamp(Length(Vec3(qw.x / whole.r.x, qw.y / whole.r.y, qw.z / whole.r.z)), 0.0f, 1.2f);
        float ao = Clamp(0.2f + 0.8f * shell * shell, 0.0f, 1.0f) * Lerp(0.7f, 1.0f, Clamp((qw.y / whole.r.y + 1) * 0.5f, 0.0f, 1.0f));
        Card(mb, b, out, side, L, L, 3, 0.2f, 0.32f, whole, ao * 0.8f, ao);
    }
}

void Rock(MeshBuilder& mb, Rng& rng, float r, Vec3 col) {
    mb.Icosphere(Mat4::Identity(), r, 1, col, 0.3f, &rng, Vec3(rng.Range(0.9f, 1.4f), rng.Range(0.55f, 0.9f), rng.Range(0.9f, 1.3f)));
}
}  // namespace

void World::BuildMeshes(Renderer& r) {
    Rng rng(seed * 31 + 7);
    MeshBuilder mb;
    for (int i = 0; i < 3; i++) { mb.Clear(); Pine(mb, rng, 14.0f + i * 2.5f, false); m.pine[i] = r.AddMesh(mb, "pine"); }
    mb.Clear(); Pine(mb, rng, 16.0f, true); m.pineLod = r.AddMesh(mb, "pineLod");
    mb.Clear(); Aspen(mb, rng, 10.0f, 2, false); m.aspen[0] = r.AddMesh(mb, "aspenGold");
    mb.Clear(); Aspen(mb, rng, 9.0f, 1, false); m.aspen[1] = r.AddMesh(mb, "aspenGreen");
    mb.Clear(); Aspen(mb, rng, 10.0f, 2, true); m.aspenLod = r.AddMesh(mb, "aspenLod");
    // three oaks (round, broad valley oak, tall and uneven); each LOD is grown from its own seed
    {
        static const struct { u32 seed; float h, spread; int lobes; } kOak[3] = {{311, 11.0f, 1.0f, 5}, {529, 10.0f, 1.45f, 7}, {877, 12.5f, 0.85f, 4}};
        for (int k = 0; k < 3; k++) {
            Rng a(kOak[k].seed), b(kOak[k].seed);
            mb.Clear(); Oak(mb, a, kOak[k].h, false, kOak[k].spread, kOak[k].lobes); m.oak[k] = r.AddMesh(mb, k == 0 ? "oak" : (k == 1 ? "oakBroad" : "oakTall"));
            mb.Clear(); Oak(mb, b, kOak[k].h, true, kOak[k].spread, kOak[k].lobes); m.oakLod[k] = r.AddMesh(mb, k == 0 ? "oakLod" : (k == 1 ? "oakBroadLod" : "oakTallLod"));
        }
    }
    {   // dead tree
        mb.Clear();
        mb.Cylinder(Mat4::Identity(), 0.3f, 0.12f, 7.0f, 6, Vec3(0.30f, 0.27f, 0.24f), false);
        for (int i = 0; i < 4; i++) {
            Mat4 mm = Mat4::RotationZ(rng.Range(0.6f, 1.1f)) * Mat4::RotationY(rng.Range(0, TAU)) * T(0, rng.Range(3.0f, 6.0f), 0);
            mb.Cylinder(mm, 0.1f, 0.03f, rng.Range(1.5f, 2.6f), 4, Vec3(0.30f, 0.27f, 0.24f), false);
        }
        m.deadTree = r.AddMesh(mb, "deadTree");
    }
    {   // saguaro-style cactus
        mb.Clear();
        Vec3 g(0.16f, 0.26f, 0.12f);
        mb.Cylinder(Mat4::Identity(), 0.32f, 0.28f, 5.5f, 8, g, true);
        mb.Sphere(T(0, 5.5f, 0), 0.28f, 8, 4, g);
        for (int s = -1; s <= 1; s += 2) {
            float y = rng.Range(2.0f, 3.2f);
            mb.Cylinder(Mat4::RotationZ(s * PI / 2) * T(0.0f, y, 0), 0.2f, 0.2f, 0.9f, 6, g, false);
            mb.Cylinder(T(s * 0.9f, y - 0.1f, 0), 0.2f, 0.18f, 1.8f, 6, g, true);
            mb.Sphere(T(s * 0.9f, y + 1.7f, 0), 0.18f, 6, 3, g);
        }
        m.cactus = r.AddMesh(mb, "cactus");
    }
    {   // sagebrush shrub
        mb.Clear();
        for (int i = 0; i < 5; i++) {
            mb.sway = 0.3f;
            mb.Icosphere(T(rng.Range(-0.5f, 0.5f), rng.Range(0.3f, 0.6f), rng.Range(-0.5f, 0.5f)), rng.Range(0.35f, 0.6f), 0, Vec3(0.32f, 0.34f, 0.24f) * rng.Range(0.8f, 1.1f), 0.3f, &rng, Vec3(1, 0.7f, 1));
        }
        mb.sway = 0;
        m.shrub = r.AddMesh(mb, "shrub");
    }
    {   // juniper
        mb.Clear();
        mb.Cylinder(Mat4::Identity(), 0.2f, 0.1f, 2.0f, 5, kBark, false, 0.2f, &rng);
        for (int i = 0; i < 4; i++) {
            mb.sway = 0.15f;
            mb.Icosphere(T(rng.Range(-0.8f, 0.8f), rng.Range(1.6f, 3.2f), rng.Range(-0.8f, 0.8f)), rng.Range(0.8f, 1.3f), 1, Vec3(0.10f, 0.16f, 0.09f), 0.3f, &rng);
        }
        mb.sway = 0;
        m.juniper = r.AddMesh(mb, "juniper");
    }
    for (int i = 0; i < 4; i++) {
        mb.Clear();
        Rock(mb, rng, 1.0f, i < 2 ? Vec3(0.40f, 0.38f, 0.35f) : Vec3(0.55f, 0.30f, 0.18f));
        m.rock[i] = r.AddMesh(mb, "rock");
    }
    {   // tall sandstone spire / big boulder
        mb.Clear();
        mb.Icosphere(Mat4::Identity(), 1.0f, 2, Vec3(0.60f, 0.32f, 0.18f), 0.12f, &rng, Vec3(0.8f, 2.2f, 0.8f));
        mb.Icosphere(T(0, 2.0f, 0), 1.1f, 1, Vec3(0.65f, 0.38f, 0.22f), 0.15f, &rng, Vec3(1.2f, 0.5f, 1.2f));
        m.bigRock = r.AddMesh(mb, "spire");
    }
    {   // fallen log
        mb.Clear();
        mb.Cylinder(Mat4::RotationZ(PI / 2) * T(2.5f, 0.35f, 0), 0.35f, 0.3f, 5.0f, 7, kBark * 1.2f, true);
        m.log = r.AddMesh(mb, "log");
    }

    // --- buildings
    mb = FalseFront(12, 16, 7.5f, 2.6f, Vec3(0.40f, 0.27f, 0.17f), Vec3(0.42f, 0.10f, 0.07f), true, true, "SALOON", kTrimWhite * 0.9f, false, INT_SALOON); m.saloon = r.AddMesh(mb, "saloon");
    mb = FalseFront(9, 12, 4.4f, 2.4f, Vec3(0.52f, 0.48f, 0.40f), Vec3(0.12f, 0.24f, 0.15f), false, false, "GENERAL STORE", kTrimDark * 1.8f, true, INT_STORE); m.store = r.AddMesh(mb, "store");
    mb = FalseFront(8, 10, 4.2f, 1.8f, Vec3(0.38f, 0.36f, 0.33f), Vec3(0.10f, 0.11f, 0.22f), false, false, "SHERIFF", kTrimWhite, true, INT_SHERIFF); m.sheriff = r.AddMesh(mb, "sheriff");
    mb = FalseFront(11, 14, 7.8f, 2.0f, Vec3(0.60f, 0.56f, 0.48f), Vec3(0.26f, 0.17f, 0.09f), true, true, "HOTEL", kTrimDark * 2.0f, false, INT_HOTEL); m.hotel = r.AddMesh(mb, "hotel");
    mb = FalseFront(9, 11, 5.0f, 2.2f, Vec3(0.44f, 0.18f, 0.12f), Vec3(0.16f, 0.14f, 0.10f), false, false, "BANK", kTrimWhite, true, INT_BANK); m.bank = r.AddMesh(mb, "bank");
    mb = Cabin(7, 6, Vec3(0.40f, 0.29f, 0.19f), true, true); m.house[0] = r.AddMesh(mb, "house");
    mb = FrameHouse(9, 7, Vec3(0.55f, 0.52f, 0.45f), kTrimDark * 2.2f, true); m.house[1] = r.AddMesh(mb, "house2");
    mb = Cabin(6, 5, Vec3(0.36f, 0.26f, 0.17f), true, true); m.cabin = r.AddMesh(mb, "cabin");
    {   // red barn: painted vertical boards, big doors with white cross bracing, hay loft
        mb.Clear();
        Mat4 I = Mat4::Identity();
        Vec3 red(0.40f, 0.09f, 0.06f);
        mb.sway = BM_STONE;
        mb.BoxMinMax(I, Vec3(-6.05f, -0.6f, -8.05f), Vec3(6.05f, 0.4f, 8.05f), kFootStone);
        const InteriorShape S = GetInteriorShape(INT_BARN, 12, 16, 9);
        HollowWalls(mb, 12, 16, 0.4f, 5, S.wallT, S.doorHalf, S.doorTop, red, BM_BOARDS);
        GableRoof(mb, Mat4::RotationY(PI / 2), 16, 12, 5, 4.5f, 0.6f, BM_TIN, kTin * 0.9f, BM_BOARDS, red, kTrimWhite);
        mb.sway = BM_TRIM;
        Vec3 wt = kTrimWhite;
        float fz = -8.0f;
        // the two doors are slid open along an iron track
        mb.BoxMinMax(I, Vec3(-4.6f, 0.45f, fz - 0.16f), Vec3(-2.3f, 4.2f, fz - 0.1f), red * 0.9f);
        mb.BoxMinMax(I, Vec3(2.3f, 0.45f, fz - 0.16f), Vec3(4.6f, 4.2f, fz - 0.1f), red * 0.9f);
        mb.BoxMinMax(I, Vec3(-4.9f, 4.25f, fz - 0.14f), Vec3(4.9f, 4.35f, fz - 0.02f), kIron);
        auto beam = [&](Vec3 a, Vec3 b) { Vec3 d = b - a; float l = Length(d); mb.Box(OrientTo((a + b) * 0.5f, d, Vec3(0, 0, -1)), Vec3(0.09f, 0.03f, l * 0.5f), wt); };
        fz -= 0.1f;
        for (int sx = -1; sx <= 1; sx += 2) {
            float x0 = sx * 4.6f, xm = sx * 2.3f;
            beam(Vec3(x0, 0.45f, fz - 0.09f), Vec3(x0, 4.2f, fz - 0.09f));
            beam(Vec3(x0, 0.5f, fz - 0.09f), Vec3(xm, 0.5f, fz - 0.09f));
            beam(Vec3(x0, 4.15f, fz - 0.09f), Vec3(xm, 4.15f, fz - 0.09f));
            beam(Vec3(x0, 2.3f, fz - 0.09f), Vec3(xm, 2.3f, fz - 0.09f));
            beam(Vec3(x0, 0.5f, fz - 0.1f), Vec3(xm, 2.3f, fz - 0.1f));
            beam(Vec3(xm, 2.3f, fz - 0.1f), Vec3(x0, 4.15f, fz - 0.1f));
        }
        fz += 0.1f;
        OpenDoorway(mb, fz, fz + S.wallT, S.doorHalf, 0.4f, S.doorTop, S.floor, wt, red, false);
        mb.sway = BM_DECK;   // plank ramp up to the threshold
        mb.Quad(I, Vec3(-2.4f, 0.02f, fz - S.porchDepth), Vec3(2.4f, 0.02f, fz - S.porchDepth), Vec3(2.4f, S.floor - 0.04f, fz), Vec3(-2.4f, S.floor - 0.04f, fz), kWeathered * 0.85f);
        mb.BoxMinMax(I, Vec3(-2.4f, -0.3f, fz - S.porchDepth), Vec3(2.4f, 0.02f, fz), kWeathered * 0.7f);
        InteriorFill(mb, INT_BARN, 12, 16, 9, Vec3(0.3f, 0.24f, 0.17f), kWeathered * 0.8f, true, {});
        mb.sway = BM_TRIM;
        mb.BoxMinMax(I, Vec3(-1.0f, 6.0f, fz - 0.06f), Vec3(1.0f, 7.6f, fz - 0.005f), red * 0.85f);   // loft door
        beam(Vec3(-1.0f, 6.0f, fz - 0.09f), Vec3(1.0f, 7.6f, fz - 0.09f));
        beam(Vec3(1.0f, 6.0f, fz - 0.09f), Vec3(-1.0f, 7.6f, fz - 0.09f));
        mb.BoxMinMax(I, Vec3(-0.15f, 8.2f, fz - 1.2f), Vec3(0.15f, 8.4f, fz + 0.1f), kWeathered);    // hay hood beam
        mb.sway = 0;
        m.barn = r.AddMesh(mb, "barn");
    }
    {   // church: white clapboard, tall glazed windows, belfry with louvres and a shingled spire
        mb.Clear();
        Mat4 I = Mat4::Identity();
        Vec3 white(0.74f, 0.72f, 0.66f);
        mb.sway = BM_STONE;
        mb.BoxMinMax(I, Vec3(-5.06f, -0.6f, -9.06f), Vec3(5.06f, 0.5f, 9.06f), kFootStone);
        const InteriorShape S = GetInteriorShape(INT_CHURCH, 10, 18, 12);
        HollowWalls(mb, 10, 18, 0.5f, 6, S.wallT, S.doorHalf, S.doorTop, white, BM_CLAPBOARD);
        GableRoof(mb, Mat4::RotationY(PI / 2), 18, 10, 6, 4.0f, 0.4f, BM_SHINGLE, kShingle * 0.9f, BM_CLAPBOARD, white, white);
        mb.sway = BM_CLAPBOARD;                                                                              // tower, with the passage through it
        mb.BoxMinMax(I, Vec3(-1.8f, 0.5f, -11), Vec3(-S.doorHalf, 11, -7.4f), white);
        mb.BoxMinMax(I, Vec3(S.doorHalf, 0.5f, -11), Vec3(1.8f, 11, -7.4f), white);
        mb.BoxMinMax(I, Vec3(-S.doorHalf, S.doorTop, -11), Vec3(S.doorHalf, 11, -7.4f), white);
        mb.sway = BM_DECK;
        mb.BoxMinMax(I, Vec3(-S.doorHalf, S.floor - 0.08f, -11), Vec3(S.doorHalf, S.floor, -7.4f), kWoodPlank * 0.75f);
        mb.sway = BM_STONE;                                                                                  // the step
        mb.BoxMinMax(I, Vec3(-S.porchHalf, -0.4f, -11 - S.porchDepth), Vec3(S.porchHalf, S.porchY, -11), kFootStone);
        mb.sway = BM_TRIM;
        mb.BoxMinMax(I, Vec3(-2.0f, 11, -11.2f), Vec3(2.0f, 11.25f, -7.2f), white);
        for (int k = 0; k < 4; k++) {                                                                        // belfry corner posts
            float x = (k & 1) ? 1.55f : -1.55f, z = (k & 2) ? -7.65f : -10.75f;
            mb.BoxMinMax(I, Vec3(x - 0.15f, 11.25f, z - 0.15f), Vec3(x + 0.15f, 13.4f, z + 0.15f), white);
        }
        for (int k = 0; k < 7; k++)                                                                          // louvres
            for (int side = 0; side < 4; side++) {
                float y = 11.5f + k * 0.27f;
                Mat4 sm = Mat4::RotationY(side * PI / 2) * T(0, 0, -9.2f);
                mb.Box(Mat4::RotationX(0.5f) * T(0, y, -1.45f) * sm, Vec3(1.35f, 0.02f, 0.13f), white * 0.8f);
            }
        mb.BoxMinMax(I, Vec3(-1.9f, 13.4f, -11.1f), Vec3(1.9f, 13.65f, -7.3f), white);
        mb.sway = BM_SHINGLE;
        mb.Cone(Mat4::RotationY(PI / 4) * T(0, 13.65f, -9.2f), 2.5f, 6.0f, 4, kShingle * 0.85f);
        mb.sway = BM_TRIM;
        mb.BoxMinMax(I, Vec3(-0.06f, 19.4f, -9.26f), Vec3(0.06f, 21.0f, -9.14f), kIron);
        mb.BoxMinMax(I, Vec3(-0.4f, 20.3f, -9.26f), Vec3(0.4f, 20.42f, -9.14f), kIron);
        OpenDoorway(mb, -11.0f, -7.4f, S.doorHalf, 0.5f, S.doorTop, S.floor, white, kTrimDark * 1.5f);
        InteriorFill(mb, INT_CHURCH, 10, 18, 12, kWoodPlank * 0.7f, white * 0.92f, true,
                     {Vec4(1, -5, 2.0f, PaneWH(1.1f, 2.6f)), Vec4(1, 0, 2.0f, PaneWH(1.1f, 2.6f)), Vec4(1, 5, 2.0f, PaneWH(1.1f, 2.6f)),
                      Vec4(2, -5, 2.0f, PaneWH(1.1f, 2.6f)), Vec4(2, 0, 2.0f, PaneWH(1.1f, 2.6f)), Vec4(2, 5, 2.0f, PaneWH(1.1f, 2.6f))});
        Window(mb, I, 0, 7.0f, -11.0f, 1.0f, 1.8f, true, white);
        for (int i = 0; i < 3; i++) {
            float z = -5 + i * 5;
            Window(mb, Mat4::RotationY(-PI / 2), z, 2.0f, -5.0f, 1.1f, 2.6f, true, white);
            Window(mb, Mat4::RotationY(PI / 2), -z, 2.0f, -5.0f, 1.1f, 2.6f, true, white);
        }
        mb.sway = 0;
        m.church = r.AddMesh(mb, "church");
    }
    {   // water tower
        mb.Clear();
        Mat4 I = Mat4::Identity();
        for (int i = 0; i < 4; i++) {
            float x = (i & 1) ? 1.6f : -1.6f, z = (i & 2) ? 1.6f : -1.6f;
            mb.BoxMinMax(I, Vec3(x - 0.15f, 0, z - 0.15f), Vec3(x + 0.15f, 7.5f, z + 0.15f), kWoodDark);
        }
        mb.BoxMinMax(I, Vec3(-1.7f, 3.5f, -1.7f), Vec3(1.7f, 3.65f, 1.7f), kWoodDark);
        mb.Cylinder(T(0, 7.5f, 0), 2.4f, 2.3f, 3.8f, 12, kWoodPlank, true);
        for (int b = 0; b < 3; b++) mb.Cylinder(T(0, 7.9f + b * 1.3f, 0), 2.44f, 2.44f, 0.12f, 12, kIron, false);
        mb.Cone(T(0, 11.3f, 0), 2.7f, 1.4f, 12, kRoof);
        m.waterTower = r.AddMesh(mb, "waterTower");
    }
    {   // windmill tower + blades
        mb.Clear();
        Mat4 I = Mat4::Identity();
        for (int i = 0; i < 4; i++) {
            float sx = (i & 1) ? 1 : -1, sz = (i & 2) ? 1 : -1;
            Vec3 a(sx * 1.6f, 0, sz * 1.6f), b(sx * 0.35f, 9.5f, sz * 0.35f);
            Vec3 d = b - a; float len = Length(d);
            Mat4 leg = OrientTo((a + b) * 0.5f, d, Vec3(1, 0, 0));
            mb.Box(leg, Vec3(0.07f, 0.07f, len * 0.5f), Vec3(0.25f, 0.24f, 0.22f));
        }
        for (int k = 1; k < 4; k++) {
            float y = k * 2.4f, hw = Lerp(1.6f, 0.35f, y / 9.5f);
            mb.BoxMinMax(I, Vec3(-hw, y, -hw), Vec3(hw, y + 0.08f, -hw + 0.08f), Vec3(0.25f, 0.24f, 0.22f));
            mb.BoxMinMax(I, Vec3(-hw, y, hw - 0.08f), Vec3(hw, y + 0.08f, hw), Vec3(0.25f, 0.24f, 0.22f));
        }
        mb.Box(T(0, 9.8f, 0.3f), Vec3(0.3f, 0.3f, 0.6f), kIron);
        mb.Box(T(0, 9.9f, 1.8f), Vec3(0.04f, 0.6f, 1.0f), Vec3(0.55f, 0.15f, 0.1f));   // tail vane
        m.windmillBase = r.AddMesh(mb, "windmill");
        mb.Clear();
        mb.Cylinder(Mat4::RotationX(PI / 2) * T(0, 0, 0), 0.25f, 0.25f, 0.4f, 8, kIron, true);
        for (int i = 0; i < 14; i++) {
            float a = i * TAU / 14;
            Mat4 bm = Mat4::RotationZ(a);
            mb.Quad(bm, Vec3(-0.12f, 0.4f, 0), Vec3(0.12f, 0.4f, 0.02f), Vec3(0.28f, 2.4f, 0.08f), Vec3(-0.28f, 2.4f, 0), Vec3(0.7f, 0.68f, 0.62f));
            mb.Quad(bm, Vec3(-0.28f, 2.4f, 0), Vec3(0.28f, 2.4f, 0.08f), Vec3(0.12f, 0.4f, 0.02f), Vec3(-0.12f, 0.4f, 0), Vec3(0.6f, 0.58f, 0.52f));
        }
        mb.Cylinder(Mat4::RotationX(PI / 2) * T(0, 0, 0), 2.45f, 2.45f, 0.06f, 16, kIron, false);
        m.windmillBlades = r.AddMesh(mb, "windmillBlades");
    }
    {   // stable / open shed
        mb.Clear();
        Mat4 I = Mat4::Identity();
        for (int i = 0; i < 4; i++) for (int j = 0; j < 2; j++)
            mb.BoxMinMax(I, Vec3(-6 + i * 4 - 0.12f, 0, -3 + j * 6 - 0.12f), Vec3(-6 + i * 4 + 0.12f, 3.2f + j * 0.6f, -3 + j * 6 + 0.12f), kWoodDark);
        mb.Quad(I, Vec3(-6.5f, 3.2f, -3.4f), Vec3(6.5f, 3.2f, -3.4f), Vec3(6.5f, 3.9f, 3.4f), Vec3(-6.5f, 3.9f, 3.4f), kRoof);
        mb.Quad(I, Vec3(-6.5f, 3.1f, -3.4f), Vec3(-6.5f, 3.8f, 3.4f), Vec3(6.5f, 3.8f, 3.4f), Vec3(6.5f, 3.1f, -3.4f), kRoof * 0.7f);
        mb.BoxMinMax(I, Vec3(-6, 0, 2.8f), Vec3(6, 2.2f, 3.0f), kWoodPlank * 0.8f);
        for (int k = 0; k < 5; k++) mb.Box(T(-5 + k * 2.5f, 0.4f, 1.5f), Vec3(0.5f, 0.4f, 0.4f), Vec3(0.75f, 0.62f, 0.25f));   // hay bales
        m.stable = r.AddMesh(mb, "stable");
    }
    // --- small props
    mb.Clear(); mb.BoxMinMax(Mat4::Identity(), Vec3(-2, 0, -1.4f), Vec3(2, 0.35f, 1.4f), kWoodPlank * 0.85f); m.boardwalk = r.AddMesh(mb, "boardwalk");
    mb.Clear(); mb.BoxMinMax(Mat4::Identity(), Vec3(-1.5f, 0.9f, -0.05f), Vec3(1.5f, 1.0f, 0.05f), kWoodDark);
    mb.BoxMinMax(Mat4::Identity(), Vec3(-1.5f, 0, -0.06f), Vec3(-1.38f, 1.0f, 0.06f), kWoodDark);
    mb.BoxMinMax(Mat4::Identity(), Vec3(1.38f, 0, -0.06f), Vec3(1.5f, 1.0f, 0.06f), kWoodDark); m.hitchPost = r.AddMesh(mb, "hitch");
    mb.Clear(); mb.Cylinder(Mat4::Identity(), 0.32f, 0.32f, 0.95f, 10, kWoodPlank, true);
    mb.Cylinder(T(0, 0.15f, 0), 0.335f, 0.335f, 0.07f, 10, kIron, false); mb.Cylinder(T(0, 0.75f, 0), 0.335f, 0.335f, 0.07f, 10, kIron, false);
    m.barrel = r.AddMesh(mb, "barrel");
    mb.Clear(); mb.Box(T(0, 0.4f, 0), Vec3(0.4f), kWoodPlank * 1.1f);
    mb.Box(T(0, 0.4f, 0), Vec3(0.42f, 0.06f, 0.42f), kWoodDark); m.crate = r.AddMesh(mb, "crate");
    {   // lamp post with a lantern that glows at night
        mb.Clear();
        mb.BoxMinMax(Mat4::Identity(), Vec3(-0.07f, 0, -0.07f), Vec3(0.07f, 3.0f, 0.07f), kWoodDark);
        mb.BoxMinMax(Mat4::Identity(), Vec3(-0.05f, 2.9f, -0.05f), Vec3(0.05f, 3.0f, 0.6f), kWoodDark);
        // a hanging lantern under the arm: tin font, glass globe in a wire guard, smoke cap and bail
        mb.BoxMinMax(Mat4::Identity(), Vec3(-0.006f, 2.82f, 0.544f), Vec3(0.006f, 2.9f, 0.556f), kIron);
        mb.Cylinder(T(0, 2.4f, 0.55f), 0.1f, 0.11f, 0.07f, 14, kIron * 1.3f);
        mb.Cylinder(T(0, 2.66f, 0.55f), 0.11f, 0.1f, 0.03f, 14, kIron * 1.3f);
        mb.Cone(T(0, 2.69f, 0.55f), 0.1f, 0.1f, 14, kIron);
        for (int i = 0; i < 4; i++) {
            float a2 = PI / 4 + i * PI / 2;
            mb.BoxMinMax(Mat4::Identity(), Vec3(cosf(a2) * 0.095f - 0.004f, 2.47f, 0.55f + sinf(a2) * 0.095f - 0.004f),
                         Vec3(cosf(a2) * 0.095f + 0.004f, 2.66f, 0.55f + sinf(a2) * 0.095f + 0.004f), kIron);
        }
        mb.sway = 1.0f;
        mb.Cylinder(T(0, 2.47f, 0.55f), 0.055f, 0.085f, 0.095f, 14, kWindow, false);
        mb.Cylinder(T(0, 2.565f, 0.55f), 0.085f, 0.055f, 0.095f, 14, kWindow, false);
        mb.sway = 0;
        m.lamp = r.AddMesh(mb, "lamp");
    }
    {   // covered wagon
        mb.Clear();
        Mat4 I = Mat4::Identity();
        mb.BoxMinMax(I, Vec3(-0.9f, 0.7f, -2.0f), Vec3(0.9f, 1.3f, 2.0f), kWoodPlank);
        for (int i = 0; i < 4; i++) {
            float x = (i & 1) ? 1.0f : -1.0f, z = (i & 2) ? 1.4f : -1.4f;
            float rr = (i & 2) ? 0.62f : 0.5f;
            mb.Cylinder(Mat4::RotationZ(PI / 2) * T(x + (x > 0 ? 0.06f : 0.06f), rr, z), rr, rr, 0.12f, 12, kWoodDark, true);
        }
        for (int k = 0; k < 8; k++) {   // canvas hoops as a half cylinder
            float a0 = PI * k / 8, a1 = PI * (k + 1) / 8;
            Vec3 p0(cosf(a0) * 1.0f, 1.3f + sinf(a0) * 1.2f, -1.8f), p1(cosf(a1) * 1.0f, 1.3f + sinf(a1) * 1.2f, -1.8f);
            Vec3 q0 = p0 + Vec3(0, 0, 3.6f), q1 = p1 + Vec3(0, 0, 3.6f);
            mb.Quad(I, p0, q0, q1, p1, kCanvas);
            mb.Quad(I, p0, p1, q1, q0, kCanvas * 0.8f);
        }
        mb.BoxMinMax(I, Vec3(-0.05f, 0.8f, -3.6f), Vec3(0.05f, 0.9f, -2.0f), kWoodDark);   // tongue
        m.wagon = r.AddMesh(mb, "wagon");
    }
    {   // Territorial Express stagecoach (front +z): a lacquered body slung between big wheels, driver's box up front
        mb.Clear();
        Mat4 I = Mat4::Identity();
        const Vec3 lacquer(0.36f, 0.07f, 0.05f), gold(0.62f, 0.47f, 0.18f), leather(0.17f, 0.11f, 0.07f), under(0.22f, 0.16f, 0.10f);
        auto wheelAt = [&](float x, float y, float z, float r) {
            mb.Cylinder(Mat4::RotationZ(PI / 2) * T(x, y, z), r, r, 0.09f, 14, kWoodDark, false);                        // felloe
            mb.Cylinder(Mat4::RotationZ(PI / 2) * T(x - 0.01f, y, z), r * 0.93f, r * 0.93f, 0.11f, 14, kIron * 1.4f, false);
            mb.Cylinder(Mat4::RotationZ(PI / 2) * T(x - 0.06f, y, z), 0.11f, 0.11f, 0.2f, 8, under, true);   // hub
            for (int k = 0; k < 8; k++) {                                                 // spokes
                float a = k * PI / 8;
                mb.Box(Mat4::RotationX(a) * T(x + 0.04f, y, z), Vec3(0.025f, r * 0.9f, 0.035f), gold * 0.8f);
            }
        };
        // each wheel alone, its hub at the origin, for the coach on the road (drawn turning)
        mb.Clear(); wheelAt(0, 0, 0, 0.78f); m.coachWheelBig = r.AddMesh(mb, "coach wheel");
        mb.Clear(); wheelAt(0, 0, 0, 0.56f); m.coachWheelSmall = r.AddMesh(mb, "coach wheel small");
        mb.Clear();
        auto wheel = [&](float x, float z, float rr) { wheelAt(x, rr, z, rr); };
        for (int pass = 0; pass < 2; pass++) {   // pass 0: whole coach (the wreck); pass 1: body only (wheels drawn turning)
        const bool withWheels = pass == 0;
        mb.Clear();
        if (withWheels) {
            wheel(-0.98f, -1.25f, 0.78f); wheel(0.98f - 0.09f, -1.25f, 0.78f);
            wheel(-0.92f, 1.35f, 0.56f); wheel(0.92f - 0.09f, 1.35f, 0.56f);
        }
        mb.BoxMinMax(I, Vec3(-0.9f, 0.70f, -1.30f), Vec3(0.9f, 0.78f, -1.20f), under);   // axles
        mb.BoxMinMax(I, Vec3(-0.85f, 0.50f, 1.30f), Vec3(0.85f, 0.58f, 1.40f), under);
        mb.BoxMinMax(I, Vec3(-0.08f, 0.62f, -1.6f), Vec3(0.08f, 0.76f, 1.6f), under);     // perch
        // the body: an egg-shaped shell lofted from cross-sections - sides bowed out at the waist and tucked in
        // below, the bottom swept up toward both ends - hung on leather thoroughbraces between front and rear jacks
        {
            const int NZ = 14;
            const float z0 = -1.15f, z1 = 0.85f, zc = (z0 + z1) * 0.5f, hz = (z1 - z0) * 0.5f, yt = 2.25f;
            auto section = [&](float z, std::vector<Vec3>& out) {
                float t = (z - zc) / hz, yb = 1.02f + 0.3f * t * t;
                float pinch = 1.0f - 0.06f * t * t;                       // ends slightly narrower
                const float prof[][2] = {{0.70f, yt}, {0.76f, 1.85f}, {0.795f, 1.45f}, {0.75f, yb + 0.16f}, {0.6f, yb + 0.03f}, {0.3f, yb}};
                out.clear();
                for (int k = 0; k < 6; k++) out.push_back(Vec3(-prof[k][0] * pinch, prof[k][1], z));
                for (int k = 5; k >= 0; k--) out.push_back(Vec3(prof[k][0] * pinch, prof[k][1], z));
            };
            std::vector<Vec3> A, B;
            auto quad2 = [&](Vec3 p, Vec3 q, Vec3 r2, Vec3 s2, Vec3 c) { mb.Quad(I, p, q, r2, s2, c); mb.Quad(I, p, s2, r2, q, c); };
            for (int i = 0; i < NZ; i++) {
                float za = z0 + (z1 - z0) * i / NZ, zb = z0 + (z1 - z0) * (i + 1) / NZ;
                section(za, A); section(zb, B);
                for (size_t k = 0; k + 1 < A.size(); k++) {
                    Vec3 c = (A[k].y < 1.3f && A[k + 1].y < 1.3f) ? lacquer * 0.7f : lacquer;
                    quad2(A[k], A[k + 1], B[k + 1], B[k], c);
                }
                if (i == 0 || i == NZ - 1) {                              // end panels
                    std::vector<Vec3>& E = i == 0 ? A : B;
                    Vec3 cen(0, 1.7f, E[0].z);
                    for (size_t k = 0; k + 1 < E.size(); k++) { mb.Tri(I, cen, E[k], E[k + 1], lacquer * 0.9f); mb.Tri(I, cen, E[k + 1], E[k], lacquer * 0.9f); }
                    mb.Tri(I, cen, E.back(), E[0], lacquer * 0.9f); mb.Tri(I, cen, E[0], E.back(), lacquer * 0.9f);
                }
            }
            // gold pinstripe along the waist, and a scroll panel framing the lower side
            for (int sd = -1; sd <= 1; sd += 2) {
                mb.BoxMinMax(I, Vec3(sd * 0.80f - 0.012f, 1.43f, z0 + 0.08f), Vec3(sd * 0.80f + 0.012f, 1.46f, z1 - 0.08f), gold);
                mb.BoxMinMax(I, Vec3(sd * 0.787f - 0.01f, 1.22f, -0.95f), Vec3(sd * 0.787f + 0.01f, 1.24f, 0.7f), gold * 0.9f);
                // thoroughbraces: two leather straps per side slung under the body from the rear jack to the front one
                for (int k = 0; k < 10; k++) {
                    float za = -1.55f + 3.0f * k / 10, zb = -1.55f + 3.0f * (k + 1) / 10;
                    auto sag = [](float z) { float t = (z + 0.05f) / 1.5f; return 0.92f + 0.13f * t * t; };
                    float xx = sd * 0.42f;
                    mb.Quad(I, Vec3(xx - 0.05f, sag(za), za), Vec3(xx + 0.05f, sag(za), za), Vec3(xx + 0.05f, sag(zb), zb), Vec3(xx - 0.05f, sag(zb), zb), leather);
                    mb.Quad(I, Vec3(xx - 0.05f, sag(za) - 0.04f, za), Vec3(xx - 0.05f, sag(zb) - 0.04f, zb), Vec3(xx + 0.05f, sag(zb) - 0.04f, zb), Vec3(xx + 0.05f, sag(za) - 0.04f, za), leather * 0.8f);
                }
                mb.BoxMinMax(I, Vec3(sd * 0.42f - 0.05f, 0.72f, -1.6f), Vec3(sd * 0.42f + 0.05f, 1.25f, -1.5f), under);   // rear jack
                mb.BoxMinMax(I, Vec3(sd * 0.42f - 0.05f, 0.55f, 1.4f), Vec3(sd * 0.42f + 0.05f, 1.25f, 1.5f), under);     // front jack
            }
        }
        for (int sd = -1; sd <= 1; sd += 2) {   // windows and door panels
            mb.BoxMinMax(I, Vec3(sd * 0.76f - 0.015f, 1.62f, -0.92f), Vec3(sd * 0.76f + 0.015f, 2.10f, -0.48f), Vec3(0.03f, 0.03f, 0.04f));
            mb.BoxMinMax(I, Vec3(sd * 0.76f - 0.015f, 1.62f, 0.22f), Vec3(sd * 0.76f + 0.015f, 2.10f, 0.62f), Vec3(0.03f, 0.03f, 0.04f));
            for (float wz : {-0.94f, -0.46f, 0.2f, 0.64f})                                                                    // window frames
                mb.BoxMinMax(I, Vec3(sd * 0.762f - 0.02f, 1.6f, wz - 0.02f), Vec3(sd * 0.762f + 0.02f, 2.12f, wz + 0.02f), gold * 0.75f);
            mb.BoxMinMax(I, Vec3(sd * 0.79f - 0.012f, 1.25f, -0.36f), Vec3(sd * 0.79f + 0.012f, 1.42f, 0.11f), lacquer * 1.2f);   // door, lower panel
            mb.BoxMinMax(I, Vec3(sd * 0.77f - 0.012f, 1.47f, -0.36f), Vec3(sd * 0.77f + 0.012f, 2.14f, -0.33f), gold * 0.75f);   // door edges
            mb.BoxMinMax(I, Vec3(sd * 0.77f - 0.012f, 1.47f, 0.08f), Vec3(sd * 0.77f + 0.012f, 2.14f, 0.11f), gold * 0.75f);
            mb.BoxMinMax(I, Vec3(sd * 0.80f - 0.01f, 1.50f, -0.08f), Vec3(sd * 0.80f + 0.02f, 1.55f, 0.0f), gold);               // handle
        }
        mb.BoxMinMax(I, Vec3(-0.80f, 2.25f, -1.22f), Vec3(0.80f, 2.32f, 0.92f), kWoodDark);   // roof
        for (int sd = -1; sd <= 1; sd += 2) mb.BoxMinMax(I, Vec3(sd * 0.76f - 0.03f, 2.32f, -1.15f), Vec3(sd * 0.76f + 0.03f, 2.48f, 0.85f), kIron * 1.5f);   // luggage rail
        mb.Box(T(0.15f, 2.52f, -0.55f), Vec3(0.42f, 0.2f, 0.3f), kCanvas * 0.8f);              // baggage under a tarp
        mb.Box(T(-0.3f, 2.47f, 0.25f), Vec3(0.28f, 0.15f, 0.22f), leather);
        // rear boot and the driver's box
        mb.BoxMinMax(I, Vec3(-0.65f, 1.05f, -1.75f), Vec3(0.65f, 1.85f, -1.15f), leather);
        mb.BoxMinMax(I, Vec3(-0.75f, 1.55f, 0.85f), Vec3(0.75f, 1.65f, 1.55f), kWoodDark);       // footboard deck
        mb.BoxMinMax(I, Vec3(-0.72f, 1.80f, 0.85f), Vec3(0.72f, 1.92f, 1.30f), leather);         // seat
        mb.BoxMinMax(I, Vec3(-0.72f, 1.92f, 0.85f), Vec3(0.72f, 2.30f, 0.93f), leather * 0.9f);  // seat back
        mb.Quad(I, Vec3(-0.72f, 1.55f, 1.55f), Vec3(0.72f, 1.55f, 1.55f), Vec3(0.72f, 1.25f, 1.95f), Vec3(-0.72f, 1.25f, 1.95f), kWoodDark);   // foot rest
        mb.BoxMinMax(I, Vec3(-0.05f, 0.75f, 1.6f), Vec3(0.05f, 0.85f, 4.3f), under);             // tongue
        mb.BoxMinMax(I, Vec3(-0.8f, 0.78f, 3.0f), Vec3(0.8f, 0.85f, 3.08f), under);              // whiffletree
        for (int sd = -1; sd <= 1; sd += 2) {   // coach lamps on brackets: a brass-capped glass drum
            mb.BoxMinMax(I, Vec3(sd * 0.76f - 0.02f, 1.86f, 0.9f), Vec3(sd * 0.86f, 1.89f, 0.94f), kIron);
            mb.Cylinder(T(sd * 0.86f, 1.8f, 0.95f), 0.07f, 0.07f, 0.04f, 10, gold);
            mb.Cylinder(T(sd * 0.86f, 2.04f, 0.95f), 0.08f, 0.05f, 0.05f, 10, gold);
            mb.Cone(T(sd * 0.86f, 2.09f, 0.95f), 0.03f, 0.06f, 8, kIron);
            mb.sway = 1.0f;   // lamps glow at dusk
            mb.Cylinder(T(sd * 0.86f, 1.84f, 0.95f), 0.065f, 0.065f, 0.2f, 10, kWindow * 0.55f, false);
            mb.sway = 0;
        }
        if (withWheels) m.coach = r.AddMesh(mb, "coach");
        else m.coachBody = r.AddMesh(mb, "coach body");
        }
    }
    mb.Clear(); mb.BoxMinMax(Mat4::Identity(), Vec3(-0.08f, 0, -0.08f), Vec3(0.08f, 1.3f, 0.08f), kWoodDark);
    mb.BoxMinMax(Mat4::Identity(), Vec3(-0.06f, 0.5f, 0), Vec3(0.06f, 0.62f, 3.0f), kWoodPlank * 0.8f);
    mb.BoxMinMax(Mat4::Identity(), Vec3(-0.06f, 1.0f, 0), Vec3(0.06f, 1.12f, 3.0f), kWoodPlank * 0.8f); m.fence = r.AddMesh(mb, "fence");
    {   // canvas tent
        mb.Clear();
        mb.Prism(Mat4::Identity(), 3.0f, 2.2f, 3.6f, kCanvas);
        mb.BoxMinMax(Mat4::Identity(), Vec3(-0.04f, 0, -1.9f), Vec3(0.04f, 2.3f, -1.82f), kWoodDark);
        mb.BoxMinMax(Mat4::Identity(), Vec3(-0.04f, 0, 1.82f), Vec3(0.04f, 2.3f, 1.9f), kWoodDark);
        m.tent = r.AddMesh(mb, "tent");
    }
    {   // campfire: stones and logs (flames are particles)
        mb.Clear();
        for (int i = 0; i < 9; i++) {
            float a = i * TAU / 9;
            mb.Icosphere(T(cosf(a) * 0.75f, 0.1f, sinf(a) * 0.75f), 0.2f, 0, kStone * 0.8f, 0.3f, &rng);
        }
        for (int i = 0; i < 3; i++) mb.Cylinder(Mat4::RotationZ(1.2f) * Mat4::RotationY(i * TAU / 3) * T(0, 0.05f, 0), 0.08f, 0.06f, 0.9f, 5, kBark * 0.6f, true);
        m.campfire = r.AddMesh(mb, "campfire");
    }
    {   // vista cairn with a flag
        mb.Clear();
        float y = 0;
        for (int i = 0; i < 5; i++) {
            float rr = 0.55f - i * 0.08f;
            mb.Icosphere(T(rng.Range(-0.05f, 0.05f), y + rr * 0.6f, 0), rr, 1, kStone * rng.Range(0.8f, 1.1f), 0.2f, &rng, Vec3(1, 0.65f, 1));
            y += rr * 1.1f;
        }
        mb.BoxMinMax(Mat4::Identity(), Vec3(-0.03f, 0, -0.03f), Vec3(0.03f, 3.2f, 0.03f), kWoodDark);
        m.cairn = r.AddMesh(mb, "cairn");
        mb.Clear();
        mb.sway = 0.5f;
        mb.Quad(Mat4::Identity(), Vec3(0, 2.4f, 0), Vec3(0, 2.4f, 0.9f), Vec3(0, 3.1f, 0.9f), Vec3(0, 3.1f, 0), Vec3(0.75f, 0.15f, 0.1f));
        mb.Quad(Mat4::Identity(), Vec3(0, 2.4f, 0), Vec3(0, 3.1f, 0), Vec3(0, 3.1f, 0.9f), Vec3(0, 2.4f, 0.9f), Vec3(0.6f, 0.12f, 0.08f));
        mb.sway = 0;
        m.flag = r.AddMesh(mb, "flag");
    }
    {   // signpost
        mb.Clear();
        mb.BoxMinMax(Mat4::Identity(), Vec3(-0.07f, 0, -0.07f), Vec3(0.07f, 2.6f, 0.07f), kWoodDark);
        mb.BoxMinMax(Mat4::Identity(), Vec3(0, 2.0f, -0.04f), Vec3(1.2f, 2.3f, 0.04f), kWoodPlank);
        mb.BoxMinMax(Mat4::RotationY(2.2f), Vec3(0, 1.5f, -0.04f), Vec3(1.1f, 1.8f, 0.04f), kWoodPlank * 0.9f);
        m.signpost = r.AddMesh(mb, "signpost");
    }
    {   // bounty board
        mb.Clear();
        Mat4 I = Mat4::Identity();
        mb.BoxMinMax(I, Vec3(-1.3f, 0, -0.08f), Vec3(-1.15f, 2.6f, 0.08f), kWoodDark);
        mb.BoxMinMax(I, Vec3(1.15f, 0, -0.08f), Vec3(1.3f, 2.6f, 0.08f), kWoodDark);
        mb.BoxMinMax(I, Vec3(-1.2f, 1.0f, -0.05f), Vec3(1.2f, 2.4f, 0.05f), kWoodPlank);
        mb.Prism(T(0, 2.55f, 0), 2.9f, 0.4f, 0.5f, kRoof);
        Vec3 paper(0.85f, 0.80f, 0.65f);
        mb.BoxMinMax(I, Vec3(-1.0f, 1.3f, -0.08f), Vec3(-0.3f, 2.2f, -0.05f), paper);
        mb.BoxMinMax(I, Vec3(-0.1f, 1.2f, -0.08f), Vec3(0.55f, 2.05f, -0.05f), paper * 0.95f);
        mb.BoxMinMax(I, Vec3(0.65f, 1.45f, -0.08f), Vec3(1.05f, 2.25f, -0.05f), paper * 0.9f);
        m.bounty = r.AddMesh(mb, "bountyBoard");
    }
    mb.Clear(); mb.BoxMinMax(Mat4::Identity(), Vec3(-1.5f, 0, -0.45f), Vec3(1.5f, 0.7f, 0.45f), kWoodPlank);
    mb.BoxMinMax(Mat4::Identity(), Vec3(-1.4f, 0.55f, -0.35f), Vec3(1.4f, 0.66f, 0.35f), Vec3(0.12f, 0.16f, 0.18f)); m.trough = r.AddMesh(mb, "trough");
    {   // stone well
        mb.Clear();
        mb.Cylinder(Mat4::Identity(), 0.9f, 0.9f, 0.9f, 10, kStone, true, 0.05f, &rng);
        mb.BoxMinMax(Mat4::Identity(), Vec3(-0.9f, 0, -0.06f), Vec3(-0.8f, 2.2f, 0.06f), kWoodDark);
        mb.BoxMinMax(Mat4::Identity(), Vec3(0.8f, 0, -0.06f), Vec3(0.9f, 2.2f, 0.06f), kWoodDark);
        mb.Prism(T(0, 2.1f, 0), 2.2f, 0.7f, 1.2f, kRoof);
        m.well = r.AddMesh(mb, "well");
    }
    mb.Clear(); mb.BoxMinMax(Mat4::Identity(), Vec3(-1.0f, 0.42f, -0.22f), Vec3(1.0f, 0.5f, 0.22f), kWoodPlank);
    mb.BoxMinMax(Mat4::Identity(), Vec3(-0.9f, 0, -0.2f), Vec3(-0.8f, 0.42f, 0.2f), kWoodDark);
    mb.BoxMinMax(Mat4::Identity(), Vec3(0.8f, 0, -0.2f), Vec3(0.9f, 0.42f, 0.2f), kWoodDark); m.bench = r.AddMesh(mb, "bench");
    BuildLandmarkMeshes(r);
}

// ------------------------------------------------------------------ town landmarks
// What each town lives on, so no two look alike from the road: Copper Gulch's and Whitepine's mines,
// Elk Pass's sawmill, Riverbend's grain elevator and ferry, Sweetwater's stockyard, and Bitter Springs,
// an adobe town around a plaza with a mission at its head. All front faces -z, like the buildings.
namespace {
const Vec3 kTimber(0.30f, 0.22f, 0.15f), kFreshPine(0.56f, 0.43f, 0.28f), kBarkLog(0.24f, 0.16f, 0.10f);
// linear albedo: mud plaster is a good deal darker than it looks in a photo (0.6 already reads as white paint here)
const Vec3 kAdobe(0.40f, 0.27f, 0.18f), kAdobeLight(0.47f, 0.34f, 0.23f), kAdobeRose(0.44f, 0.27f, 0.21f), kWhitewash(0.58f, 0.55f, 0.48f);

// a squared timber from a to b
void Timber(MeshBuilder& mb, Vec3 a, Vec3 b, float r, Vec3 col) {
    Vec3 d = b - a; float l = Length(d);
    if (l < 1e-4f) return;
    Vec3 up = fabsf(d.y) > 0.9f * l ? Vec3(0, 0, 1) : Vec3(0, 1, 0);
    mb.Box(OrientTo((a + b) * 0.5f, d, up), Vec3(r, r, l * 0.5f), col);
}
// a round log from a to b
void RoundLog(MeshBuilder& mb, Vec3 a, Vec3 b, float r, Vec3 col, int seg = 8) {
    Vec3 d = b - a; float l = Length(d);
    if (l < 1e-4f) return;
    Vec3 up = fabsf(d.y) > 0.9f * l ? Vec3(0, 0, 1) : Vec3(0, 1, 0);
    mb.Cylinder(Mat4::RotationX(PI / 2) * OrientTo(a, d, up), r, r * 0.92f, l, seg, col, true);
}

// Mine headframe over the shaft (origin), sheave wheel on top, hoist house behind it on +z.
MeshBuilder Headframe() {
    MeshBuilder mb;
    Mat4 I = Mat4::Identity();
    mb.sway = BM_TRIM;
    // cribbed shaft collar
    for (int k = 0; k < 3; k++) {
        float y = k * 0.24f;
        mb.BoxMinMax(I, Vec3(-2.2f, y, -2.2f), Vec3(2.2f, y + 0.24f, -1.9f), kTimber * (k & 1 ? 0.8f : 1.0f));
        mb.BoxMinMax(I, Vec3(-2.2f, y, 1.9f), Vec3(2.2f, y + 0.24f, 2.2f), kTimber * (k & 1 ? 0.8f : 1.0f));
        mb.BoxMinMax(I, Vec3(-2.2f, y, -1.9f), Vec3(-1.9f, y + 0.24f, 1.9f), kTimber * (k & 1 ? 1.0f : 0.8f));
        mb.BoxMinMax(I, Vec3(1.9f, y, -1.9f), Vec3(2.2f, y + 0.24f, 1.9f), kTimber * (k & 1 ? 1.0f : 0.8f));
    }
    mb.sway = 0;
    mb.BoxMinMax(I, Vec3(-1.9f, 0.05f, -1.9f), Vec3(1.9f, 0.1f, 1.9f), Vec3(0.02f, 0.018f, 0.015f));   // the black of the shaft
    mb.sway = BM_TRIM;
    const float top = 15.0f;
    auto leg = [&](int sx, int sz, float y) { float f = y / top; return Vec3(sx * Lerp(1.7f, 0.85f, f), 0.72f + y * (1 - 0.72f / top), sz * Lerp(1.7f, 0.85f, f)); };
    for (int sx = -1; sx <= 1; sx += 2)
        for (int sz = -1; sz <= 1; sz += 2) Timber(mb, leg(sx, sz, 0), leg(sx, sz, top), 0.17f, kTimber);
    const float girts[] = {3.8f, 7.4f, 11.0f, 14.2f};
    for (int g = 0; g < 4; g++) {
        float y = girts[g];
        Timber(mb, leg(-1, -1, y), leg(1, -1, y), 0.11f, kTimber * 0.9f);
        Timber(mb, leg(-1, 1, y), leg(1, 1, y), 0.11f, kTimber * 0.9f);
        Timber(mb, leg(-1, -1, y), leg(-1, 1, y), 0.11f, kTimber * 0.9f);
        Timber(mb, leg(1, -1, y), leg(1, 1, y), 0.11f, kTimber * 0.9f);
        float y0 = g == 0 ? 0.8f : girts[g - 1];
        for (int sz = -1; sz <= 1; sz += 2) {   // cross bracing on the front and back faces
            Timber(mb, leg(-1, sz, y0), leg(1, sz, y), 0.07f, kTimber * 0.85f);
            Timber(mb, leg(1, sz, y0), leg(-1, sz, y), 0.07f, kTimber * 0.85f);
        }
    }
    // the back legs: long struts down to the hoist house, braced across
    for (int sx = -1; sx <= 1; sx += 2) {
        Timber(mb, leg(sx, 1, 13.6f), Vec3(sx * 1.7f, 0.3f, 9.4f), 0.15f, kTimber);
        Timber(mb, Vec3(sx * 1.25f, 7.0f, 5.0f), leg(sx, 1, 7.4f), 0.09f, kTimber * 0.9f);
    }
    Timber(mb, Vec3(-1.45f, 4.6f, 7.0f), Vec3(1.45f, 4.6f, 7.0f), 0.09f, kTimber * 0.9f);
    // head platform and the sheave
    mb.sway = BM_DECK;
    mb.BoxMinMax(I, Vec3(-1.2f, top, -1.2f), Vec3(1.2f, top + 0.15f, 1.2f), kWeathered);
    mb.sway = BM_TRIM;
    for (int sx = -1; sx <= 1; sx += 2) {
        Timber(mb, Vec3(sx * 0.32f, top + 0.3f, -1.1f), Vec3(sx * 0.32f, top + 0.3f, 1.1f), 0.12f, kTimber);
        mb.BoxMinMax(I, Vec3(sx * 0.32f - 0.14f, top + 0.4f, -0.14f), Vec3(sx * 0.32f + 0.14f, top + 0.75f, 0.14f), kIron);   // bearing blocks
        for (int sz = -1; sz <= 1; sz += 2) Timber(mb, Vec3(sx * 1.15f, top + 0.15f, sz * 1.15f), Vec3(sx * 1.15f, top + 1.1f, sz * 1.15f), 0.05f, kTimber);   // rail posts
        Timber(mb, Vec3(sx * 1.15f, top + 1.05f, -1.15f), Vec3(sx * 1.15f, top + 1.05f, 1.15f), 0.04f, kTimber);
    }
    const float sy = top + 1.95f, sr = 1.3f;
    mb.Cylinder(Mat4::RotationZ(PI / 2) * T(0.07f, sy, 0), sr, sr, 0.14f, 22, kIron * 1.3f, false);      // rim
    mb.Cylinder(Mat4::RotationZ(PI / 2) * T(0.09f, sy, 0), sr - 0.1f, sr - 0.1f, 0.18f, 22, kIron, false);
    mb.Cylinder(Mat4::RotationZ(PI / 2) * T(0.35f, sy, 0), 0.12f, 0.12f, 0.7f, 8, kIron, true);         // axle
    for (int k = 0; k < 6; k++) mb.Box(Mat4::RotationX(k * PI / 6) * T(0, sy, 0), Vec3(0.035f, sr - 0.1f, 0.05f), kIron * 1.2f);
    // the cage at the collar and the hoisting rope down to the drum
    for (int sx = -1; sx <= 1; sx += 2)
        for (int sz = -1; sz <= 1; sz += 2) mb.BoxMinMax(I, Vec3(sx * 0.6f - 0.04f, 0.72f, sz * 0.7f - 0.04f), Vec3(sx * 0.6f + 0.04f, 3.1f, sz * 0.7f + 0.04f), kIron);
    mb.BoxMinMax(I, Vec3(-0.64f, 3.0f, -0.74f), Vec3(0.64f, 3.12f, 0.74f), kIron);
    Timber(mb, Vec3(0, sy - sr, -0.02f), Vec3(0, 3.12f, 0), 0.025f, kIron);
    Timber(mb, Vec3(0, sy + 0.1f, sr * 0.95f), Vec3(0, 2.4f, 11.6f), 0.025f, kIron);
    // hoist house
    const float hz = 13.6f, hw = 3.5f, hd = 3.0f, hh = 4.0f;
    const Vec3 boards = kWeathered * 1.05f;
    mb.sway = BM_STONE;
    mb.BoxMinMax(I, Vec3(-hw - 0.08f, -0.6f, hz - hd - 0.08f), Vec3(hw + 0.08f, 0.3f, hz + hd + 0.08f), kFootStone);
    mb.sway = BM_BOARDS;
    mb.BoxMinMax(I, Vec3(-hw, 0.3f, hz - hd), Vec3(hw, hh, hz + hd), boards);
    GableRoof(mb, Mat4::RotationY(PI / 2) * T(0, 0, hz), hd * 2, hw * 2, hh, 1.7f, 0.45f, BM_TIN, kTin, BM_BOARDS, boards, kTrimDark * 1.5f);
    Door(mb, I, 1.6f, 0.3f, hz - hd, 1.3f, 2.3f, kTrimDark * 1.3f, kTrimDark * 1.6f);
    mb.sway = 0;
    mb.BoxMinMax(I, Vec3(-0.8f, 1.9f, hz - hd - 0.02f), Vec3(0.8f, 2.9f, hz - hd + 0.01f), Vec3(0.02f, 0.018f, 0.015f));   // where the rope goes in
    for (int i = 0; i < 2; i++) {
        float z = hz - 1.4f + i * 2.8f;
        Window(mb, Mat4::RotationY(-PI / 2), z, 1.3f, -hw, 0.9f, 1.1f, true, kTrimDark * 1.6f);
        Window(mb, Mat4::RotationY(PI / 2), -z, 1.3f, -hw, 0.9f, 1.1f, true, kTrimDark * 1.6f);
    }
    mb.sway = BM_TRIM;
    mb.Cylinder(T(2.2f, hh + 0.5f, hz + 1.2f), 0.32f, 0.28f, 5.2f, 10, kIron * 1.1f, true);   // boiler stack
    mb.Cylinder(T(2.2f, hh + 5.7f, hz + 1.2f), 0.4f, 0.4f, 0.12f, 10, kIron, true);
    mb.sway = 0;
    return mb;
}

// Ore bin on legs with a chute down to the track (toward -z).
MeshBuilder OreBin() {
    MeshBuilder mb;
    Mat4 I = Mat4::Identity();
    mb.sway = BM_TRIM;
    for (int ix = -1; ix <= 1; ix++)
        for (int sz = -1; sz <= 1; sz += 2) Timber(mb, Vec3(ix * 2.2f, 0, sz * 1.7f), Vec3(ix * 2.2f, 3.3f, sz * 1.7f), 0.14f, kTimber);
    for (int sz = -1; sz <= 1; sz += 2) {
        Timber(mb, Vec3(-2.2f, 1.2f, sz * 1.7f), Vec3(0, 3.0f, sz * 1.7f), 0.07f, kTimber * 0.85f);
        Timber(mb, Vec3(2.2f, 1.2f, sz * 1.7f), Vec3(0, 3.0f, sz * 1.7f), 0.07f, kTimber * 0.85f);
    }
    mb.sway = BM_BOARDS;
    const Vec3 bc = kWeathered * 0.95f;
    mb.BoxMinMax(I, Vec3(-2.5f, 3.3f, -2.0f), Vec3(2.5f, 6.2f, -1.86f), bc);
    mb.BoxMinMax(I, Vec3(-2.5f, 3.3f, 1.86f), Vec3(2.5f, 5.6f, 2.0f), bc);
    mb.BoxMinMax(I, Vec3(-2.5f, 3.3f, -1.86f), Vec3(-2.36f, 5.9f, 1.86f), bc);
    mb.BoxMinMax(I, Vec3(2.36f, 3.3f, -1.86f), Vec3(2.5f, 5.9f, 1.86f), bc);
    mb.BoxMinMax(I, Vec3(-2.4f, 3.2f, -1.9f), Vec3(2.4f, 3.35f, 1.9f), bc * 0.8f);
    mb.sway = BM_TIN;   // shed roof
    mb.Quad(I, Vec3(-2.8f, 6.35f, -2.3f), Vec3(2.8f, 6.35f, -2.3f), Vec3(2.8f, 5.75f, 2.3f), Vec3(-2.8f, 5.75f, 2.3f), kTin * 0.9f);
    mb.sway = BM_BOARDS;
    mb.Quad(I, Vec3(-2.8f, 6.33f, -2.3f), Vec3(-2.8f, 5.73f, 2.3f), Vec3(2.8f, 5.73f, 2.3f), Vec3(2.8f, 6.33f, -2.3f), bc * 0.7f);
    // the chute: a sloping trough with a gate at the top
    Vec3 c0(0, 3.6f, -2.0f), c1(0, 1.75f, -4.6f);
    Vec3 dir = Normalize(c1 - c0), side(1, 0, 0), up = Cross(dir, side);
    auto P = [&](Vec3 base, float x, float y) { return base + side * x + up * y; };
    mb.Quad(I, P(c0, -0.5f, 0), P(c0, 0.5f, 0), P(c1, 0.5f, 0), P(c1, -0.5f, 0), bc * 0.85f);
    mb.Quad(I, P(c0, -0.5f, 0), P(c1, -0.5f, 0), P(c1, 0.5f, 0), P(c0, 0.5f, 0), bc * 0.6f);
    for (int sx = -1; sx <= 1; sx += 2) {
        mb.Quad(I, P(c0, sx * 0.5f, 0), P(c1, sx * 0.5f, 0), P(c1, sx * 0.5f, 0.45f), P(c0, sx * 0.5f, 0.45f), bc * 0.8f);
        mb.Quad(I, P(c0, sx * 0.5f, 0.45f), P(c1, sx * 0.5f, 0.45f), P(c1, sx * 0.5f, 0), P(c0, sx * 0.5f, 0), bc * 0.8f);
    }
    mb.sway = BM_TRIM;
    Timber(mb, Vec3(-0.6f, 0, -4.3f), Vec3(-0.6f, 1.8f, -4.3f), 0.08f, kTimber);
    Timber(mb, Vec3(0.6f, 0, -4.3f), Vec3(0.6f, 1.8f, -4.3f), 0.08f, kTimber);
    Timber(mb, Vec3(-0.7f, 1.7f, -4.3f), Vec3(0.7f, 1.7f, -4.3f), 0.07f, kTimber);
    for (float y = 0.3f; y < 3.3f; y += 0.35f) Timber(mb, Vec3(2.62f, y, -0.3f), Vec3(2.62f, y, 0.3f), 0.025f, kTimber);   // ladder
    Timber(mb, Vec3(2.62f, 0, -0.3f), Vec3(2.62f, 3.6f, -0.3f), 0.035f, kTimber);
    Timber(mb, Vec3(2.62f, 0, 0.3f), Vec3(2.62f, 3.6f, 0.3f), 0.035f, kTimber);
    mb.sway = BM_STONE;
    mb.Icosphere(T(0, 5.4f, 0), 1.4f, 1, Vec3(0.36f, 0.27f, 0.22f), 0.25f, nullptr, Vec3(1.5f, 0.35f, 1.2f));   // ore heaped in the bin
    mb.sway = 0;
    return mb;
}

// 12 m of mine track along z
MeshBuilder Rails() {
    MeshBuilder mb;
    Mat4 I = Mat4::Identity();
    mb.sway = BM_TRIM;
    for (float z = -5.8f; z <= 5.81f; z += 0.65f) mb.BoxMinMax(I, Vec3(-0.75f, 0, z - 0.1f), Vec3(0.75f, 0.12f, z + 0.1f), kTimber * 0.8f);
    for (int sx = -1; sx <= 1; sx += 2) mb.BoxMinMax(I, Vec3(sx * 0.45f - 0.035f, 0.12f, -6), Vec3(sx * 0.45f + 0.035f, 0.22f, 6), kIron * 1.6f);
    mb.sway = 0;
    return mb;
}

MeshBuilder OreCart() {
    MeshBuilder mb;
    mb.sway = BM_TRIM;
    const Vec3 rust(0.30f, 0.16f, 0.10f);
    mb.TaperedBox(T(0, 0.42f, 0), Vec3(0.42f, 0, 0.6f), Vec3(0.58f, 0, 0.82f), 0.72f, rust);
    mb.BoxMinMax(Mat4::Identity(), Vec3(-0.62f, 1.1f, -0.86f), Vec3(0.62f, 1.16f, 0.86f), rust * 0.8f);   // lip
    for (int sx = -1; sx <= 1; sx += 2)
        for (int sz = -1; sz <= 1; sz += 2) mb.Cylinder(Mat4::RotationZ(PI / 2) * T(sx * 0.45f + (sx > 0 ? 0.07f : 0.07f), 0.24f, sz * 0.4f), 0.2f, 0.2f, 0.12f, 10, kIron, true);
    mb.sway = BM_STONE;
    mb.Icosphere(T(0, 1.12f, 0), 0.6f, 1, Vec3(0.34f, 0.26f, 0.21f), 0.25f, nullptr, Vec3(0.9f, 0.4f, 1.3f));
    mb.sway = 0;
    return mb;
}

// Open-sided mill shed with the saw, the log carriage and a steam boiler behind (+z).
MeshBuilder Sawmill() {
    MeshBuilder mb;
    Mat4 I = Mat4::Identity();
    const float L = 10.0f, D = 4.5f, H = 4.2f;
    mb.sway = BM_STONE;
    for (float x = -L; x <= L + 0.01f; x += 4.0f)
        for (int sz = -1; sz <= 1; sz += 2) mb.BoxMinMax(I, Vec3(x - 0.35f, -0.4f, sz * D - 0.35f), Vec3(x + 0.35f, 0.25f, sz * D + 0.35f), kFootStone);
    mb.sway = BM_DECK;
    mb.BoxMinMax(I, Vec3(-L - 0.2f, 0.25f, -D - 0.2f), Vec3(L + 0.2f, 0.55f, D + 0.2f), kWeathered);
    mb.sway = BM_TRIM;
    for (float x = -L; x <= L + 0.01f; x += 4.0f) {
        for (int sz = -1; sz <= 1; sz += 2) Timber(mb, Vec3(x, 0.55f, sz * D), Vec3(x, H, sz * D), 0.15f, kTimber);
        Timber(mb, Vec3(x, H, -D - 0.2f), Vec3(x, H, D + 0.2f), 0.12f, kTimber * 0.9f);
        for (int sz = -1; sz <= 1; sz += 2) {   // knee braces
            if (x > -L) Timber(mb, Vec3(x, H - 1.0f, sz * D), Vec3(x - 1.0f, H, sz * D), 0.06f, kTimber * 0.85f);
            if (x < L) Timber(mb, Vec3(x, H - 1.0f, sz * D), Vec3(x + 1.0f, H, sz * D), 0.06f, kTimber * 0.85f);
        }
    }
    for (int sz = -1; sz <= 1; sz += 2) Timber(mb, Vec3(-L - 0.2f, H, sz * D), Vec3(L + 0.2f, H, sz * D), 0.12f, kTimber * 0.9f);
    GableRoof(mb, I, 2 * L, 2 * D, H, 2.2f, 0.55f, BM_TIN, kTin * 0.95f, BM_BOARDS, kWeathered, kTrimDark * 1.5f);
    // the carriage track and a log riding on it toward the saw
    for (int sz = -1; sz <= 1; sz += 2) mb.BoxMinMax(I, Vec3(-L + 0.5f, 0.55f, sz * 0.7f - 0.1f), Vec3(L - 0.5f, 0.75f, sz * 0.7f + 0.1f), kTimber);
    mb.BoxMinMax(I, Vec3(-5.5f, 0.75f, -0.9f), Vec3(-1.5f, 1.0f, 0.9f), kTimber * 1.1f);
    for (int k = 0; k < 3; k++) mb.BoxMinMax(I, Vec3(-5.3f + k * 1.6f, 1.0f, 0.55f), Vec3(-4.9f + k * 1.6f, 1.7f, 0.85f), kIron);   // dogs holding the log
    RoundLog(mb, Vec3(-6.5f, 1.45f, 0), Vec3(-0.6f, 1.45f, 0), 0.45f, kBarkLog, 10);
    // the saw: a big blade in its frame, driven off a shaft from the engine
    mb.Cylinder(Mat4::RotationX(PI / 2) * T(1.2f, 1.75f, -1.25f), 1.05f, 1.05f, 0.04f, 24, Vec3(0.42f, 0.42f, 0.44f), true);
    mb.Cylinder(Mat4::RotationX(PI / 2) * T(1.2f, 1.75f, -1.6f), 0.1f, 0.1f, 7.8f, 8, kIron, true);
    mb.BoxMinMax(I, Vec3(0.2f, 0.55f, -1.7f), Vec3(0.4f, 1.6f, -1.1f), kTimber);
    mb.BoxMinMax(I, Vec3(2.0f, 0.55f, -1.7f), Vec3(2.2f, 1.6f, -1.1f), kTimber);
    mb.BoxMinMax(I, Vec3(0.2f, 1.5f, -1.75f), Vec3(2.2f, 1.62f, -1.05f), kTimber);
    // fresh-sawn boards and slabs stacked inside
    for (int k = 0; k < 6; k++) mb.BoxMinMax(I, Vec3(3.5f, 0.55f + k * 0.07f, -3.6f + (k & 1) * 0.05f), Vec3(8.5f, 0.61f + k * 0.07f, -2.6f + (k & 1) * 0.05f), kFreshPine * (0.92f + 0.03f * k));
    // boiler house behind: brick setting, the boiler and a tall stack
    mb.sway = BM_STONE;
    mb.BoxMinMax(I, Vec3(-2.6f, -0.3f, 5.6f), Vec3(2.6f, 1.0f, 8.4f), Vec3(0.46f, 0.26f, 0.2f));
    mb.sway = BM_TRIM;
    mb.Cylinder(Mat4::RotationZ(PI / 2) * T(2.2f, 1.85f, 7.0f), 0.85f, 0.85f, 4.4f, 16, kIron * 1.5f, true);
    for (int k = 0; k < 4; k++) mb.Cylinder(Mat4::RotationZ(PI / 2) * T(1.6f - k * 1.1f, 1.85f, 7.0f), 0.88f, 0.88f, 0.08f, 16, kIron, false);
    mb.Cylinder(T(-1.6f, 2.5f, 7.0f), 0.32f, 0.28f, 9.5f, 10, kIron * 1.2f, true);
    mb.Cylinder(T(-1.6f, 12.0f, 7.0f), 0.42f, 0.42f, 0.14f, 10, kIron, true);
    mb.Cylinder(T(0.8f, 2.6f, 7.0f), 0.25f, 0.25f, 0.9f, 8, kIron * 1.3f, true);   // steam dome
    mb.sway = 0;
    return mb;
}

// Stickered stack of fresh lumber (along x)
MeshBuilder LumberStack() {
    MeshBuilder mb;
    Mat4 I = Mat4::Identity();
    mb.sway = BM_TRIM;
    for (int k = -1; k <= 1; k++) mb.BoxMinMax(I, Vec3(k * 1.7f - 0.15f, 0, -1.3f), Vec3(k * 1.7f + 0.15f, 0.25f, 1.3f), kTimber * 0.8f);
    float y = 0.25f;
    Rng rng(91);
    for (int layer = 0; layer < 9; layer++) {
        for (int b = 0; b < 8; b++) {
            float z0 = -1.2f + b * 0.3f;
            mb.BoxMinMax(I, Vec3(-2.0f + rng.Range(-0.05f, 0.05f), y, z0 + 0.01f), Vec3(2.0f + rng.Range(-0.05f, 0.05f), y + 0.06f, z0 + 0.28f), kFreshPine * rng.Range(0.88f, 1.08f));
        }
        y += 0.06f;
        for (int k = -1; k <= 1; k++) mb.BoxMinMax(I, Vec3(k * 1.7f - 0.03f, y, -1.25f), Vec3(k * 1.7f + 0.03f, y + 0.035f, 1.25f), kFreshPine * 0.7f);   // stickers
        y += 0.035f;
    }
    mb.sway = BM_TIN;   // a sheet of tin to keep the rain off
    mb.Quad(I, Vec3(-2.2f, y + 0.02f, -1.4f), Vec3(2.2f, y + 0.02f, -1.4f), Vec3(2.2f, y + 0.12f, 1.4f), Vec3(-2.2f, y + 0.12f, 1.4f), kTin * 0.85f);
    mb.sway = 0;
    return mb;
}

// Log deck: a pyramid of barked logs on skids (along x)
MeshBuilder LogDeck() {
    MeshBuilder mb;
    Rng rng(57);
    mb.sway = BM_TRIM;
    for (int sz = -1; sz <= 1; sz += 2) mb.BoxMinMax(Mat4::Identity(), Vec3(-2.6f, 0, sz * 1.2f - 0.15f), Vec3(2.6f, 0.2f, sz * 1.2f + 0.15f), kTimber * 0.8f);
    mb.sway = 0;
    const int rows[] = {4, 3, 2, 1};
    float y = 0.2f;
    for (int row = 0; row < 4; row++) {
        int n = rows[row];
        for (int i = 0; i < n; i++) {
            float r = rng.Range(0.3f, 0.38f), z = (i - (n - 1) * 0.5f) * 0.72f, x0 = rng.Range(-3.6f, -3.2f), x1 = rng.Range(3.2f, 3.6f);
            RoundLog(mb, Vec3(x0, y + r, z), Vec3(x1, y + r, z), r, kBarkLog * rng.Range(0.85f, 1.15f), 9);
            mb.Cylinder(Mat4::RotationZ(PI / 2) * T(x0 + 0.005f, y + r, z), r * 0.88f, r * 0.88f, 0.01f, 9, kFreshPine * 1.1f, true);   // cut ends
            mb.Cylinder(Mat4::RotationZ(-PI / 2) * T(x1 - 0.005f, y + r, z), r * 0.88f, r * 0.88f, 0.01f, 9, kFreshPine * 1.1f, true);
        }
        y += 0.6f;
    }
    return mb;
}

// Grain elevator: a tin-clad bin tower with a headhouse, the company's name up top, a driveway shed on +x.
MeshBuilder Elevator(const char* name) {
    MeshBuilder mb;
    Mat4 I = Mat4::Identity();
    mb.sway = BM_STONE;
    mb.BoxMinMax(I, Vec3(-3.5f, -0.6f, -3.5f), Vec3(3.5f, 0.5f, 3.5f), kFootStone);
    mb.sway = BM_TIN;
    const Vec3 tin = kTin * 0.95f;
    mb.BoxMinMax(I, Vec3(-3.2f, 0.5f, -3.2f), Vec3(3.2f, 15.0f, 3.2f), tin);
    GableRoof(mb, I, 6.4f, 6.4f, 15.0f, 1.2f, 0.3f, BM_TIN, kTin * 0.8f, BM_TIN, tin, kTrimDark * 1.4f);
    mb.BoxMinMax(I, Vec3(-1.5f, 15.6f, -2.6f), Vec3(1.5f, 19.4f, 2.6f), tin);   // headhouse
    GableRoof(mb, Mat4::RotationY(PI / 2), 5.2f, 3.0f, 19.4f, 1.0f, 0.3f, BM_TIN, kTin * 0.8f, BM_TIN, tin, kTrimDark * 1.4f);
    for (int sx = -1; sx <= 1; sx += 2) Window(mb, Mat4::RotationY(sx * PI / 2), 0, 17.2f, -1.5f, 0.8f, 1.0f, false, kTrimDark * 1.6f);
    // the sign, painted on a dark board across the front
    mb.sway = BM_SIGN;
    mb.BoxMinMax(I, Vec3(-2.9f, 11.4f, -3.28f), Vec3(2.9f, 13.4f, -3.2f), Vec3(0.12f, 0.11f, 0.1f));
    Lettering(mb, I, name, 0, 12.4f, -3.28f, 5.2f, 1.2f, Vec3(0.82f, 0.78f, 0.68f), Vec3(0.05f, 0.05f, 0.05f));
    // driveway shed on +x, open at the front
    mb.sway = BM_BOARDS;
    const Vec3 boards = kWeathered;
    mb.BoxMinMax(I, Vec3(3.2f, 0.3f, 2.4f), Vec3(8.4f, 5.4f, 2.6f), boards);
    mb.BoxMinMax(I, Vec3(8.2f, 0.3f, -2.6f), Vec3(8.4f, 5.4f, 2.6f), boards);
    mb.BoxMinMax(I, Vec3(3.2f, 4.2f, -2.6f), Vec3(8.4f, 5.4f, -2.4f), boards);
    mb.sway = BM_TRIM;
    Timber(mb, Vec3(5.8f, 0.3f, -2.5f), Vec3(5.8f, 4.2f, -2.5f), 0.12f, kTimber);
    mb.sway = BM_TIN;
    mb.Quad(I, Vec3(3.2f, 6.1f, -2.9f), Vec3(8.8f, 5.3f, -2.9f), Vec3(8.8f, 5.3f, 2.9f), Vec3(3.2f, 6.1f, 2.9f), kTin * 0.85f);
    mb.sway = BM_BOARDS;
    mb.Quad(I, Vec3(3.2f, 6.08f, -2.9f), Vec3(3.2f, 6.08f, 2.9f), Vec3(8.8f, 5.28f, 2.9f), Vec3(8.8f, 5.28f, -2.9f), boards * 0.7f);
    mb.sway = BM_DECK;
    mb.BoxMinMax(I, Vec3(3.3f, 0.0f, -2.5f), Vec3(8.2f, 0.32f, 2.4f), kWeathered * 0.9f);
    // the loading spout out over the wagon road
    mb.sway = BM_TRIM;
    RoundLog(mb, Vec3(-2.2f, 13.6f, -3.25f), Vec3(-4.2f, 4.2f, -6.4f), 0.17f, kIron * 1.8f, 8);
    Timber(mb, Vec3(-4.2f, 0, -6.4f), Vec3(-4.2f, 4.3f, -6.4f), 0.1f, kTimber);
    mb.sway = 0;
    return mb;
}

// Ferry landing: a plank dock on pilings running out along +z (deck at y = 0)
MeshBuilder Dock() {
    MeshBuilder mb;
    Mat4 I = Mat4::Identity();
    mb.sway = BM_TRIM;
    for (float z = 0; z <= 14.01f; z += 2.8f)
        for (int sx = -1; sx <= 1; sx += 2) mb.Cylinder(T(sx * 1.45f, -3.5f, z), 0.16f, 0.15f, 3.95f, 8, kTimber * 0.75f, true);
    for (int sx = -1; sx <= 1; sx += 2) mb.BoxMinMax(I, Vec3(sx * 1.45f - 0.1f, -0.32f, -0.2f), Vec3(sx * 1.45f + 0.1f, -0.1f, 14.2f), kTimber * 0.8f);
    mb.sway = BM_DECK;
    mb.BoxMinMax(I, Vec3(-1.6f, -0.1f, -0.2f), Vec3(1.6f, 0.0f, 14.3f), kWeathered);
    // a plank ramp down to the bank
    mb.Quad(I, Vec3(-1.4f, -1.0f, -3.2f), Vec3(1.4f, -1.0f, -3.2f), Vec3(1.4f, 0.0f, -0.2f), Vec3(-1.4f, 0.0f, -0.2f), kWeathered * 0.9f);
    mb.Quad(I, Vec3(-1.4f, -1.06f, -3.2f), Vec3(-1.4f, -0.06f, -0.2f), Vec3(1.4f, -0.06f, -0.2f), Vec3(1.4f, -1.06f, -3.2f), kWeathered * 0.6f);
    mb.sway = BM_TRIM;
    for (int sx = -1; sx <= 1; sx += 2) {
        mb.Cylinder(T(sx * 1.35f, 0, 13.8f), 0.14f, 0.12f, 0.6f, 8, kTimber * 0.7f, true);   // bollards
        mb.Cylinder(T(sx * 1.35f, 0, 7.0f), 0.14f, 0.12f, 0.6f, 8, kTimber * 0.7f, true);
    }
    // the ferry bell on its post at the shore end
    Timber(mb, Vec3(1.45f, 0, 0.3f), Vec3(1.45f, 2.6f, 0.3f), 0.07f, kTimber);
    Timber(mb, Vec3(1.45f, 2.55f, 0.3f), Vec3(0.95f, 2.55f, 0.3f), 0.05f, kTimber);
    mb.Cone(Mat4::RotationX(PI) * T(0.95f, 2.5f, 0.3f), 0.17f, 0.3f, 10, Vec3(0.5f, 0.38f, 0.16f));
    mb.sway = 0;
    return mb;
}

// Cable ferry: a flat scow with rails and a capstan (deck at y = 0.3, long axis z)
MeshBuilder Ferry() {
    MeshBuilder mb;
    Mat4 I = Mat4::Identity();
    mb.sway = BM_BOARDS;
    const Vec3 hull = kTimber * 0.7f;
    mb.BoxMinMax(I, Vec3(-2.1f, -0.7f, -4.0f), Vec3(2.1f, 0.25f, 4.0f), hull);
    mb.Quad(I, Vec3(-2.1f, 0.25f, -4.0f), Vec3(2.1f, 0.25f, -4.0f), Vec3(2.1f, -0.7f, -4.0f), Vec3(-2.1f, 0.05f, -4.9f), hull * 0.9f);   // raked ends (aprons)
    mb.Quad(I, Vec3(2.1f, 0.25f, 4.0f), Vec3(-2.1f, 0.25f, 4.0f), Vec3(-2.1f, -0.7f, 4.0f), Vec3(2.1f, 0.05f, 4.9f), hull * 0.9f);
    mb.sway = BM_DECK;
    mb.BoxMinMax(I, Vec3(-2.0f, 0.25f, -3.9f), Vec3(2.0f, 0.32f, 3.9f), kWeathered);
    mb.sway = BM_TRIM;
    for (int sx = -1; sx <= 1; sx += 2) {
        for (float z = -3.6f; z <= 3.61f; z += 1.2f) Timber(mb, Vec3(sx * 1.95f, 0.32f, z), Vec3(sx * 1.95f, 1.2f, z), 0.04f, kTimber);
        Timber(mb, Vec3(sx * 1.95f, 1.18f, -3.7f), Vec3(sx * 1.95f, 1.18f, 3.7f), 0.05f, kTimber);
    }
    mb.Cylinder(T(1.2f, 0.32f, 0), 0.25f, 0.22f, 0.9f, 10, kTimber, true);   // capstan for the cable
    Timber(mb, Vec3(1.2f, 1.1f, -0.7f), Vec3(1.2f, 1.1f, 0.7f), 0.04f, kTimber);
    mb.sway = 0;
    return mb;
}

// Loading chute for the stockyard: a cleated ramp between plank sides, rising along +z
MeshBuilder Chute() {
    MeshBuilder mb;
    Mat4 I = Mat4::Identity();
    mb.sway = BM_DECK;
    mb.Quad(I, Vec3(-0.55f, 0.05f, -3.5f), Vec3(0.55f, 0.05f, -3.5f), Vec3(0.55f, 1.4f, 2.0f), Vec3(-0.55f, 1.4f, 2.0f), kWeathered);
    mb.BoxMinMax(I, Vec3(-0.6f, 1.3f, 2.0f), Vec3(0.6f, 1.4f, 3.2f), kWeathered);
    mb.sway = BM_TRIM;
    for (float t = 0.08f; t < 1.0f; t += 0.11f) {   // cleats
        float z = Lerp(-3.5f, 2.0f, t), y = Lerp(0.05f, 1.4f, t);
        mb.BoxMinMax(I, Vec3(-0.55f, y, z - 0.04f), Vec3(0.55f, y + 0.05f, z + 0.04f), kTimber);
    }
    for (int sx = -1; sx <= 1; sx += 2) {
        for (float z = -3.5f; z <= 3.21f; z += 1.34f) {
            float base = Lerp(0.0f, 1.4f, Saturate((z + 3.5f) / 5.5f));
            Timber(mb, Vec3(sx * 0.7f, 0, z), Vec3(sx * 0.7f, base + 1.7f, z), 0.08f, kTimber);
        }
        for (int k = 0; k < 4; k++) {
            float dy = 0.4f + k * 0.38f;
            Timber(mb, Vec3(sx * 0.74f, dy, -3.5f), Vec3(sx * 0.74f, dy + 1.4f, 2.0f), 0.025f, kWeathered * 1.1f);
            Timber(mb, Vec3(sx * 0.74f, 1.4f + dy, 2.0f), Vec3(sx * 0.74f, 1.4f + dy, 3.2f), 0.025f, kWeathered * 1.1f);
        }
    }
    mb.sway = 0;
    return mb;
}

// Adobe for Bitter Springs. Walk-in version: the same shell, doorway, porch and window contract as
// FalseFront (so the interior layouts, colliders and floors all agree), dressed as plastered adobe with a
// parapet, vigas, canales and a portal of peeled posts.
MeshBuilder AdobeWalkIn(float w, float d, float h, Vec3 wall, Vec3 signCol, const char* name, bool twoStory, int interior) {
    MeshBuilder mb;
    Mat4 I = Mat4::Identity();
    const float fz = -d / 2 - 0.2f, top = h + 0.75f, t = kWallT;
    const Vec3 trim = kTrimDark * 1.7f;
    mb.sway = BM_STONE;
    mb.BoxMinMax(I, Vec3(-w / 2 - 0.08f, -0.6f, -d / 2), Vec3(w / 2 + 0.08f, 0.32f, d / 2 + 0.08f), Vec3(0.5f, 0.42f, 0.34f));
    InteriorShell(mb, interior, w, d, h, fz, top, wall, trim, BM_PLASTER);
    mb.sway = BM_PLASTER;
    // parapet round the flat roof, and the mud roof itself
    mb.BoxMinMax(I, Vec3(-w / 2, h, d / 2 - 0.3f), Vec3(w / 2, top - 0.15f, d / 2), wall);
    mb.BoxMinMax(I, Vec3(-w / 2, h, -d / 2), Vec3(-w / 2 + 0.3f, top - 0.15f, d / 2 - 0.3f), wall);
    mb.BoxMinMax(I, Vec3(w / 2 - 0.3f, h, -d / 2), Vec3(w / 2, top - 0.15f, d / 2 - 0.3f), wall);
    mb.BoxMinMax(I, Vec3(-w / 2 + 0.3f, h - 0.2f, -d / 2 + 0.1f), Vec3(w / 2 - 0.3f, h - 0.05f, d / 2 - 0.3f), wall * 0.82f);
    mb.BoxMinMax(I, Vec3(-w / 2 - 0.1f, top - 0.12f, fz - 0.06f), Vec3(w / 2 + 0.1f, top + 0.02f, -d / 2 + t), wall * 0.95f);   // rounded cap on the front
    // vigas: the roof beams, their ends standing out of the walls
    mb.sway = BM_TRIM;
    for (float x = -w / 2 + 0.7f; x < w / 2 - 0.5f; x += 1.0f) {
        mb.Cylinder(Mat4::RotationX(-PI / 2) * T(x, h - 0.45f, fz + 0.2f), 0.12f, 0.1f, 0.85f, 7, kTimber * 1.1f, true);
        mb.Cylinder(Mat4::RotationX(PI / 2) * T(x, h - 0.45f, d / 2 - 0.2f), 0.12f, 0.1f, 0.75f, 7, kTimber * 1.1f, true);
    }
    for (int i = 0; i < 2; i++) {   // canales: wooden drain spouts through the side parapets
        float z = Lerp(-d / 4, d / 4, (float)i) + 0.6f;
        mb.BoxMinMax(I, Vec3(w / 2 - 0.1f, h - 0.1f, z - 0.13f), Vec3(w / 2 + 0.75f, h + 0.06f, z + 0.13f), kTimber);
        mb.BoxMinMax(I, Vec3(-w / 2 - 0.75f, h - 0.1f, z - 0.13f), Vec3(-w / 2 + 0.1f, h + 0.06f, z + 0.13f), kTimber);
    }
    // windows: the same places as the false fronts (the interiors' panes expect them there)
    float side = std::max(1.7f, w * 0.3f);
    Window(mb, I, -side, 0.95f, fz, 1.5f, 1.8f, true, trim);
    Window(mb, I, side, 0.95f, fz, 1.5f, 1.8f, true, trim);
    for (int i = 0; i < 2; i++) {
        float z = Lerp(-d / 4, d / 4, (float)i);
        Window(mb, Mat4::RotationY(-PI / 2), z, 1.25f, -w / 2, 1.0f, 1.35f, true, trim);
        Window(mb, Mat4::RotationY(PI / 2), -z, 1.25f, -w / 2, 1.0f, 1.35f, true, trim);
    }
    if (twoStory)
        for (int i = -1; i <= 1; i++) Window(mb, I, i * w * 0.3f, h * 0.55f + 0.4f, fz, 0.95f, 1.45f, true, trim);
    // the business's name, painted straight onto the plaster above the portal
    float sy0 = twoStory ? h - 1.55f : h - 1.2f, sy1 = sy0 + 0.75f;
    mb.sway = BM_SIGN;
    mb.BoxMinMax(I, Vec3(-w * 0.36f, sy0, fz - 0.03f), Vec3(w * 0.36f, sy1, fz + 0.01f), signCol);
    Lettering(mb, I, name, 0, (sy0 + sy1) * 0.5f, fz - 0.03f, w * 0.62f, (sy1 - sy0) * 0.62f, Vec3(0.86f, 0.8f, 0.66f), signCol * 0.4f);
    // portal: flagstone deck (the false fronts' porch, so floors agree), peeled posts with corbels, a latilla roof
    const float depth = 2.8f, x0 = -w / 2 - 0.3f, x1 = w / 2 + 0.3f, ze = fz - depth, roofY = 3.1f;
    mb.sway = BM_STONE;
    mb.BoxMinMax(I, Vec3(x0, 0.0f, ze), Vec3(x1, 0.35f, fz), Vec3(0.55f, 0.45f, 0.36f));
    mb.BoxMinMax(I, Vec3(-0.9f, 0.0f, ze - 0.62f), Vec3(0.9f, 0.12f, ze - 0.3f), Vec3(0.5f, 0.42f, 0.34f));
    mb.BoxMinMax(I, Vec3(-0.9f, 0.12f, ze - 0.32f), Vec3(0.9f, 0.24f, ze), Vec3(0.5f, 0.42f, 0.34f));
    mb.sway = BM_TRIM;
    int posts = std::max(3, (int)(w / 3.0f) + 1);
    for (int i = 0; i < posts; i++) {
        float x = Lerp(-w / 2, w / 2, i / float(posts - 1)), pz = ze + 0.22f;
        mb.Cylinder(T(x, 0.35f, pz), 0.13f, 0.11f, roofY - 0.55f, 8, kTimber * 1.15f, true);
        mb.BoxMinMax(I, Vec3(x - 0.45f, roofY - 0.42f, pz - 0.12f), Vec3(x + 0.45f, roofY - 0.22f, pz + 0.12f), kTimber);   // zapata
    }
    mb.BoxMinMax(I, Vec3(x0, roofY - 0.22f, ze + 0.06f), Vec3(x1, roofY, ze + 0.38f), kTimber);
    for (float x = x0 + 0.25f; x < x1; x += 0.8f) mb.Cylinder(Mat4::RotationX(PI / 2) * T(x, roofY + 0.07f, ze - 0.15f), 0.08f, 0.08f, depth + 0.15f, 6, kTimber * 1.1f, true);
    mb.sway = BM_BOARDS;   // latillas laid across the vigas, mud on top
    mb.BoxMinMax(I, Vec3(x0 - 0.1f, roofY + 0.15f, ze - 0.2f), Vec3(x1 + 0.1f, roofY + 0.22f, fz), kWeathered * 1.05f);
    mb.sway = BM_PLASTER;
    mb.BoxMinMax(I, Vec3(x0 - 0.1f, roofY + 0.22f, ze - 0.2f), Vec3(x1 + 0.1f, roofY + 0.32f, fz), wall * 0.85f);
    mb.sway = BM_TRIM;   // hitching rail
    mb.BoxMinMax(I, Vec3(-w / 2, 0.92f, ze - 0.95f), Vec3(w / 2, 1.02f, ze - 0.85f), kWeathered);
    mb.BoxMinMax(I, Vec3(-w / 2, 0, ze - 0.96f), Vec3(-w / 2 + 0.12f, 1.02f, ze - 0.84f), kWeathered);
    mb.BoxMinMax(I, Vec3(w / 2 - 0.12f, 0, ze - 0.96f), Vec3(w / 2, 1.02f, ze - 0.84f), kWeathered);
    mb.sway = 0;
    return mb;
}

// A solid adobe home: flat roof, parapet, vigas, a plank door, small deep windows; one has a horno oven.
MeshBuilder AdobeHouse(float w, float d, float h, Vec3 wall, bool horno, bool portal) {
    MeshBuilder mb;
    Mat4 I = Mat4::Identity();
    const Vec3 trim = kTrimDark * 1.7f;
    mb.sway = BM_PLASTER;
    mb.BoxMinMax(I, Vec3(-w / 2, -0.4f, -d / 2), Vec3(w / 2, h, d / 2), wall);
    mb.BoxMinMax(I, Vec3(-w / 2, h, -d / 2), Vec3(w / 2, h + 0.55f, -d / 2 + 0.3f), wall);
    mb.BoxMinMax(I, Vec3(-w / 2, h, d / 2 - 0.3f), Vec3(w / 2, h + 0.55f, d / 2), wall);
    mb.BoxMinMax(I, Vec3(-w / 2, h, -d / 2 + 0.3f), Vec3(-w / 2 + 0.3f, h + 0.55f, d / 2 - 0.3f), wall);
    mb.BoxMinMax(I, Vec3(w / 2 - 0.3f, h, -d / 2 + 0.3f), Vec3(w / 2, h + 0.55f, d / 2 - 0.3f), wall);
    mb.sway = BM_TRIM;
    for (float x = -w / 2 + 0.6f; x < w / 2 - 0.4f; x += 0.95f)
        mb.Cylinder(Mat4::RotationX(-PI / 2) * T(x, h - 0.35f, -d / 2 + 0.05f), 0.11f, 0.09f, 0.7f, 7, kTimber * 1.1f, true);
    mb.BoxMinMax(I, Vec3(w / 2 - 0.1f, h - 0.05f, -0.13f), Vec3(w / 2 + 0.7f, h + 0.1f, 0.13f), kTimber);   // canal
    Door(mb, I, -w * 0.18f, 0.0f, -d / 2, 1.0f, 2.2f, Vec3(0.24f, 0.30f, 0.32f), trim);   // a blue-green door, as the old towns paint them
    Window(mb, I, w * 0.22f, 1.0f, -d / 2, 0.7f, 0.9f, true, Vec3(0.24f, 0.30f, 0.32f));
    Window(mb, Mat4::RotationY(-PI / 2), 0, 1.0f, -w / 2, 0.7f, 0.9f, true, trim);
    if (portal) {
        const float ze = -d / 2 - 2.2f, ry = 2.7f;
        for (int i = 0; i < 3; i++) {
            float x = Lerp(-w / 2 + 0.3f, w / 2 - 0.3f, i * 0.5f);
            mb.Cylinder(T(x, 0, ze + 0.2f), 0.12f, 0.1f, ry - 0.2f, 8, kTimber * 1.15f, true);
            mb.BoxMinMax(I, Vec3(x - 0.4f, ry - 0.35f, ze + 0.08f), Vec3(x + 0.4f, ry - 0.18f, ze + 0.32f), kTimber);
        }
        mb.BoxMinMax(I, Vec3(-w / 2, ry - 0.18f, ze + 0.06f), Vec3(w / 2, ry, ze + 0.34f), kTimber);
        mb.sway = BM_BOARDS;
        mb.BoxMinMax(I, Vec3(-w / 2 - 0.1f, ry, ze - 0.1f), Vec3(w / 2 + 0.1f, ry + 0.08f, -d / 2), kWeathered);
        mb.sway = BM_PLASTER;
        mb.BoxMinMax(I, Vec3(-w / 2 - 0.1f, ry + 0.08f, ze - 0.1f), Vec3(w / 2 + 0.1f, ry + 0.18f, -d / 2), wall * 0.85f);
    }
    if (horno) {   // beehive oven beside the door
        mb.sway = BM_PLASTER;
        Vec3 c(w / 2 + 1.3f, 0, -d / 2 + 1.0f);
        mb.Cylinder(T(c.x, -0.2f, c.z), 0.95f, 0.95f, 0.65f, 12, wall * 0.95f, true);
        mb.Ellipsoid(T(c.x, 0.45f, c.z), Vec3(0.85f, 0.75f, 0.85f), 12, 6, wall * 0.95f);
        mb.sway = 0;
        mb.BoxMinMax(I, Vec3(c.x - 0.22f, 0.5f, c.z - 0.9f), Vec3(c.x + 0.22f, 0.85f, c.z - 0.6f), Vec3(0.03f, 0.025f, 0.02f));
    }
    // a string of red chiles drying by the door
    mb.sway = 0;
    for (int k = 0; k < 6; k++) mb.Ellipsoid(T(-w * 0.18f + 0.85f, 2.0f - k * 0.16f, -d / 2 - 0.12f), Vec3(0.06f, 0.09f, 0.06f), 6, 4, Vec3(0.45f, 0.06f, 0.03f));
    return mb;
}

// Mission church: whitewashed nave, buttresses, a stepped espadana with two bells over the door (front -z).
MeshBuilder Mission() {
    MeshBuilder mb;
    Mat4 I = Mat4::Identity();
    const Vec3 wall = kWhitewash;
    const float w = 10.0f, d = 20.0f, h = 7.0f, fz = -d / 2;
    mb.sway = BM_STONE;
    mb.BoxMinMax(I, Vec3(-w / 2 - 0.1f, -0.6f, -d / 2 - 0.1f), Vec3(w / 2 + 0.1f, 0.4f, d / 2 + 0.1f), Vec3(0.5f, 0.44f, 0.38f));
    mb.BoxMinMax(I, Vec3(-2.2f, -0.4f, fz - 2.2f), Vec3(2.2f, 0.25f, fz), Vec3(0.5f, 0.44f, 0.38f));   // the step
    mb.sway = BM_PLASTER;
    mb.BoxMinMax(I, Vec3(-w / 2, 0.4f, -d / 2 + 0.6f), Vec3(w / 2, h, d / 2), wall);
    mb.BoxMinMax(I, Vec3(-w / 2 + 0.3f, h - 0.2f, -d / 2 + 0.7f), Vec3(w / 2 - 0.3f, h + 0.05f, d / 2 - 0.3f), wall * 0.8f);
    for (int sx = -1; sx <= 1; sx += 2) {
        mb.BoxMinMax(I, Vec3(sx > 0 ? w / 2 - 0.3f : -w / 2, h, -d / 2 + 0.6f), Vec3(sx > 0 ? w / 2 : -w / 2 + 0.3f, h + 0.5f, d / 2), wall);
        for (int k = 0; k < 3; k++) {   // buttresses
            float z = -d / 2 + 4.5f + k * 6.0f;
            mb.TaperedBox(T(sx * (w / 2 + 0.45f), 0.4f, z), Vec3(0.55f, 0, 0.7f), Vec3(0.3f, 0, 0.55f), h - 1.2f, wall * 0.97f);
        }
    }
    // the facade and its stepped bell gable
    mb.BoxMinMax(I, Vec3(-w / 2 - 0.9f, 0.4f, fz), Vec3(w / 2 + 0.9f, h + 1.2f, fz + 0.9f), wall);
    mb.BoxMinMax(I, Vec3(-3.8f, h + 1.2f, fz), Vec3(3.8f, h + 2.4f, fz + 0.9f), wall);
    mb.BoxMinMax(I, Vec3(-2.4f, h + 2.4f, fz), Vec3(2.4f, h + 4.4f, fz + 0.9f), wall);
    mb.BoxMinMax(I, Vec3(-1.0f, h + 4.4f, fz), Vec3(1.0f, h + 5.1f, fz + 0.9f), wall);
    for (int sx = -1; sx <= 1; sx += 2)   // corner piers
        mb.BoxMinMax(I, Vec3(sx * (w / 2 + 0.9f) - 0.6f, 0.4f, fz - 0.3f), Vec3(sx * (w / 2 + 0.9f) + 0.6f, h + 1.8f, fz + 0.9f), wall * 1.02f);
    mb.sway = 0;
    for (int sx = -1; sx <= 1; sx += 2) {   // bell openings, and the bells hanging in them
        float bx = sx * 1.15f;
        mb.BoxMinMax(I, Vec3(bx - 0.5f, h + 2.7f, fz - 0.01f), Vec3(bx + 0.5f, h + 4.0f, fz + 0.9f), Vec3(0.03f, 0.025f, 0.02f));
        mb.Cone(Mat4::RotationX(PI) * T(bx, h + 3.85f, fz + 0.45f), 0.34f, 0.65f, 12, Vec3(0.5f, 0.38f, 0.16f));
    }
    mb.sway = BM_TRIM;
    mb.BoxMinMax(I, Vec3(-0.06f, h + 5.1f, fz + 0.39f), Vec3(0.06f, h + 6.4f, fz + 0.51f), kTimber);   // cross
    mb.BoxMinMax(I, Vec3(-0.42f, h + 5.85f, fz + 0.39f), Vec3(0.42f, h + 5.97f, fz + 0.51f), kTimber);
    mb.sway = 0;
    mb.Cylinder(Mat4::RotationX(-PI / 2) * T(0, h - 1.0f, fz + 0.02f), 0.55f, 0.55f, 0.05f, 16, Vec3(0.03f, 0.03f, 0.035f), true);   // choir window
    Door(mb, I, -0.62f, 0.25f, fz, 1.2f, 3.3f, kTimber * 0.9f, kTimber * 0.7f);
    Door(mb, I, 0.62f, 0.25f, fz, 1.2f, 3.3f, kTimber * 0.9f, kTimber * 0.7f);
    mb.sway = BM_TRIM;   // vigas along the nave
    for (float z = -d / 2 + 1.5f; z < d / 2 - 0.5f; z += 1.2f)
        for (int sx = -1; sx <= 1; sx += 2) mb.Cylinder(Mat4::RotationZ(sx > 0 ? -PI / 2 : PI / 2) * T(sx * (w / 2 - 0.05f), h - 0.5f, z), 0.12f, 0.1f, 0.7f, 7, kTimber * 1.1f, true);
    for (int i = 0; i < 3; i++) {
        float z = -d / 2 + 3.0f + i * 6.0f;
        Window(mb, Mat4::RotationY(-PI / 2), z, 2.6f, -w / 2, 0.8f, 1.6f, true, kTimber);
        Window(mb, Mat4::RotationY(PI / 2), -z, 2.6f, -w / 2, 0.8f, 1.6f, true, kTimber);
    }
    mb.sway = 0;
    return mb;
}
}  // namespace

void World::BuildLandmarkMeshes(Renderer& r) {
    Rng rng(seed * 53 + 11);
    MeshBuilder mb;
    m.headframe = r.AddMesh(Headframe(), "headframe");
    m.hoistHouse = m.headframe;
    m.oreBin = r.AddMesh(OreBin(), "ore bin");
    m.rails = r.AddMesh(Rails(), "rails");
    m.oreCart = r.AddMesh(OreCart(), "ore cart");
    mb.Clear();
    mb.Icosphere(T(0, -1.2f, 0), 1.0f, 2, Vec3(0.30f, 0.28f, 0.27f), 0.08f, &rng, Vec3(10, 4.2f, 7.5f));      // grey waste rock
    mb.Icosphere(T(5.5f, -0.6f, 2.0f), 1.0f, 1, Vec3(0.36f, 0.24f, 0.17f), 0.12f, &rng, Vec3(4.5f, 2.4f, 4));  // fresh, rust-stained dump
    m.tailings = r.AddMesh(mb, "tailings");
    m.sawmill = r.AddMesh(Sawmill(), "sawmill");
    m.lumber = r.AddMesh(LumberStack(), "lumber");
    m.logDeck = r.AddMesh(LogDeck(), "log deck");
    mb.Clear();
    mb.Cone(Mat4::Identity(), 2.6f, 1.9f, 14, Vec3(0.6f, 0.48f, 0.3f), 0.12f, &rng);
    m.sawdust = r.AddMesh(mb, "sawdust");
    m.elevator = r.AddMesh(Elevator("RIVERBEND GRAIN"), "elevator");
    m.dock = r.AddMesh(Dock(), "dock");
    m.ferry = r.AddMesh(Ferry(), "ferry");
    m.chute = r.AddMesh(Chute(), "chute");
    m.adobeSaloon = r.AddMesh(AdobeWalkIn(12, 16, 5.2f, kAdobe, Vec3(0.36f, 0.08f, 0.06f), "CANTINA", false, INT_SALOON), "adobe saloon");
    m.adobeStore = r.AddMesh(AdobeWalkIn(9, 12, 4.4f, kAdobeLight, Vec3(0.10f, 0.22f, 0.24f), "TRADING POST", false, INT_STORE), "adobe store");
    m.adobeSheriff = r.AddMesh(AdobeWalkIn(8, 10, 4.2f, kAdobeRose, Vec3(0.12f, 0.12f, 0.2f), "SHERIFF", false, INT_SHERIFF), "adobe sheriff");
    m.adobeHotel = r.AddMesh(AdobeWalkIn(11, 14, 7.8f, kAdobeLight, Vec3(0.3f, 0.18f, 0.08f), "ADOBE HOUSE HOTEL", true, INT_HOTEL), "adobe hotel");
    m.adobeHouse[0] = r.AddMesh(AdobeHouse(7, 6, 3.4f, kAdobeRose, true, false), "adobe house");
    m.adobeHouse[1] = r.AddMesh(AdobeHouse(8, 7, 3.6f, kAdobe, false, true), "adobe house2");
    m.mission = r.AddMesh(Mission(), "mission");
}
