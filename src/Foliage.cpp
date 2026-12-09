// Procedural foliage card textures (t15, a Texture2DArray), painted on the CPU at startup:
//   layer 0  conifer spray: twig with side shoots, dense needles and needle tufts at the tips
//   layer 1  broadleaf cluster, summer green (aspen)
//   layer 2  broadleaf cluster, autumn gold (aspen)
//   layer 3  oak cluster: darker lobed leaves
// Card UVs: u across the card, v from the branch end (0) to the tip (1).
// Mips keep alpha-test coverage constant so distant trees do not thin out.
#include "Renderer.h"
#include <cmath>

namespace {
constexpr int kFolN = 512, kFolLayers = 4;

struct Painter {
    int N;
    std::vector<float> c;   // straight rgb + alpha
    explicit Painter(int n) : N(n), c((size_t)n * n * 4, 0.0f) {}
    void Over(int x, int y, Vec3 col, float cov) {
        if (x < 0 || y < 0 || x >= N || y >= N || cov <= 0) return;
        float* p = &c[((size_t)y * N + x) * 4];
        float a = p[3], na = cov + a * (1 - cov);
        for (int k = 0; k < 3; k++) p[k] = (col[k] * cov + p[k] * a * (1 - cov)) / std::max(na, 1e-5f);
        p[3] = na;
    }
    // tapered anti-aliased stroke, widths in pixels, colours lerped along it; uv coords
    void Stroke(Vec2 a, Vec2 b, float w0, float w1, Vec3 c0, Vec3 c1) {
        Vec2 A = a * (float)N, B = b * (float)N;
        float m = std::max(w0, w1) * 0.5f + 1.5f;
        int x0 = (int)floorf(std::min(A.x, B.x) - m), x1 = (int)ceilf(std::max(A.x, B.x) + m);
        int y0 = (int)floorf(std::min(A.y, B.y) - m), y1 = (int)ceilf(std::max(A.y, B.y) + m);
        Vec2 d = B - A;
        float L2 = std::max(d.x * d.x + d.y * d.y, 1e-6f);
        for (int y = y0; y <= y1; y++)
            for (int x = x0; x <= x1; x++) {
                Vec2 p((float)x + 0.5f, (float)y + 0.5f);
                Vec2 ap = p - A;
                float t = Clamp((ap.x * d.x + ap.y * d.y) / L2, 0.0f, 1.0f);
                Vec2 q = A + d * t;
                float dist = sqrtf((p.x - q.x) * (p.x - q.x) + (p.y - q.y) * (p.y - q.y));
                float hw = Lerp(w0, w1, t) * 0.5f;
                float cov = Clamp(hw + 0.5f - dist, 0.0f, 1.0f);
                if (hw < 0.5f) cov *= hw * 2.0f;     // sub-pixel strokes fade instead of vanishing
                Over(x, y, Lerp(c0, c1, t), cov);
            }
    }
    // leaf blade from base point along dir; lobes > 0 gives an oak outline
    void Leaf(Vec2 base, Vec2 dir, float len, float wid, Vec3 col, float lobes, Rng& rng) {
        Vec2 side(-dir.y, dir.x);
        Vec2 A = base * (float)N;
        float L = len * N, W = wid * N;
        float ext = L + W + 2;
        int x0 = (int)(A.x - ext), x1 = (int)(A.x + ext), y0 = (int)(A.y - ext), y1 = (int)(A.y + ext);
        float shade = rng.Range(0.8f, 1.15f);
        for (int y = y0; y <= y1; y++)
            for (int x = x0; x <= x1; x++) {
                Vec2 p((float)x + 0.5f - A.x, (float)y + 0.5f - A.y);
                float u = (p.x * dir.x + p.y * dir.y) / L;            // 0..1 along the blade
                float v = (p.x * side.x + p.y * side.y);               // pixels across
                if (u < 0 || u > 1) continue;
                float prof = powf(sinf(PI * powf(u, 0.75f)), 0.85f);
                if (lobes > 0) prof *= 0.62f + 0.38f * fabsf(sinf(u * PI * lobes));
                float hw = W * 0.5f * prof;
                float cov = Clamp(hw + 0.5f - fabsf(v), 0.0f, 1.0f);
                if (cov <= 0) continue;
                // light from one side of the midrib, darker rim, pale vein
                float across = v / std::max(hw, 0.5f);
                float lit = 0.88f + 0.22f * across;
                float rim = 1.0f - 0.25f * powf(fabsf(across), 4.0f);
                float vein = 1.0f + 0.25f * Clamp(1.2f - fabsf(v), 0.0f, 1.0f) * (1 - u);
                Over(x, y, col * (shade * lit * rim * vein), cov);
            }
    }
};

Vec2 Rot(Vec2 d, float a) { float c = cosf(a), s = sinf(a); return Vec2(d.x * c - d.y * s, d.x * s + d.y * c); }
Vec2 Nrm(Vec2 d) { float l = sqrtf(d.x * d.x + d.y * d.y); return l > 0 ? d / l : Vec2(0, 1); }

void PaintConifer(Painter& P, Rng& rng) {
    const Vec3 twigC(0.17f, 0.11f, 0.065f);
    auto needleCol = [&](float tipBias) {
        Vec3 c = Lerp(Vec3(0.055f, 0.12f, 0.045f), Vec3(0.12f, 0.20f, 0.065f), rng.F());
        return c * (0.85f + 0.3f * tipBias);
    };
    // needles along a twig: pairs angled forward, longer toward the tip, ending in a tuft
    auto needles = [&](Vec2 a, Vec2 b, float baseLen) {
        Vec2 d = Nrm(b - a);
        float L = sqrtf((b.x - a.x) * (b.x - a.x) + (b.y - a.y) * (b.y - a.y));
        int n = (int)(L / 0.0085f);
        for (int i = 0; i < n; i++) {
            float t = (i + rng.F()) / n;
            Vec2 p = a + (b - a) * t;
            for (int s = -1; s <= 1; s += 2) {
                float ang = s * rng.Range(0.55f, 1.05f);
                Vec2 nd = Rot(d, ang);
                float len = baseLen * rng.Range(0.75f, 1.1f) * (0.75f + 0.45f * t);
                Vec3 c = needleCol(t);
                P.Stroke(p, p + nd * len, 2.0f, 0.7f, c * 0.8f, c * 1.15f);
            }
        }
        for (int k = 0; k < 18; k++) {   // tip tuft
            Vec2 nd = Rot(d, rng.Range(-1.1f, 1.1f));
            Vec3 c = needleCol(1);
            P.Stroke(b, b + nd * baseLen * rng.Range(0.9f, 1.4f), 1.8f, 0.6f, c * 0.85f, c * 1.2f);
        }
    };
    Vec2 a(0.5f, 0.02f);
    float bend = rng.Range(-0.05f, 0.05f);
    Vec2 tip(0.5f + bend, 0.93f);
    // side shoots first so the main stem draws over them
    std::vector<std::pair<Vec2, Vec2>> twigs;
    int side = 1;
    for (float s = 0.08f; s < 0.82f; s += rng.Range(0.06f, 0.085f)) {
        Vec2 p = a + (tip - a) * s;
        Vec2 d = Nrm(Rot(Nrm(tip - a), side * rng.Range(0.75f, 1.0f)));
        float len = 0.36f * (1 - s * 0.7f) * rng.Range(0.8f, 1.1f);
        Vec2 e = p + d * len;
        e.x = Clamp(e.x, 0.08f, 0.92f);
        twigs.push_back({p, e});
        side = -side;
    }
    for (auto& t : twigs) P.Stroke(t.first, t.second, 3.0f, 1.2f, twigC, twigC * 1.2f);
    for (auto& t : twigs) needles(t.first, t.second, 0.06f);
    P.Stroke(a, tip, 6.0f, 2.0f, twigC * 0.9f, twigC * 1.1f);
    needles(a + (tip - a) * 0.15f, tip, 0.07f);
}

void PaintBroadleaf(Painter& P, Rng& rng, int kind) {
    const Vec3 twigC = kind == 3 ? Vec3(0.14f, 0.10f, 0.07f) : Vec3(0.30f, 0.27f, 0.22f);
    auto leafCol = [&]() {
        if (kind == 1) return Lerp(Vec3(0.16f, 0.26f, 0.06f), Vec3(0.30f, 0.38f, 0.09f), rng.F());
        if (kind == 2) {
            float g = rng.F();
            if (g < 0.15f) return Vec3(0.36f, 0.36f, 0.08f);                          // a few still green
            return Lerp(Vec3(0.58f, 0.36f, 0.05f), Vec3(0.78f, 0.58f, 0.10f), rng.F());
        }
        return Lerp(Vec3(0.08f, 0.15f, 0.04f), Vec3(0.16f, 0.23f, 0.06f), rng.F());
    };
    float leafLen = kind == 3 ? 0.11f : 0.085f, leafWid = kind == 3 ? 0.065f : 0.075f, lobes = kind == 3 ? 4.5f : 0.0f;
    Vec2 root(0.5f, 0.03f);
    int twigs = rng.Int(4, 6);
    std::vector<std::pair<Vec2, Vec2>> segs;
    for (int i = 0; i < twigs; i++) {
        float ang = Lerp(-0.9f, 0.9f, (i + 0.5f) / twigs) + rng.Range(-0.15f, 0.15f);
        Vec2 d = Rot(Vec2(0, 1), ang);
        Vec2 e = root + d * rng.Range(0.55f, 0.85f);
        e.x = Clamp(e.x, 0.1f, 0.9f); e.y = Clamp(e.y, 0.2f, 0.92f);
        segs.push_back({root, e});
        for (int k = 0; k < 2; k++) {   // sub-twigs
            Vec2 p = root + (e - root) * rng.Range(0.35f, 0.75f);
            Vec2 sd = Rot(d, (k ? 1 : -1) * rng.Range(0.5f, 0.9f));
            Vec2 se = p + sd * rng.Range(0.15f, 0.25f);
            se.x = Clamp(se.x, 0.08f, 0.92f); se.y = Clamp(se.y, 0.08f, 0.94f);
            segs.push_back({p, se});
        }
    }
    for (auto& s : segs) P.Stroke(s.first, s.second, 3.0f, 1.0f, twigC, twigC * 1.1f);
    // leaves on short stalks along every twig, denser toward the ends
    for (auto& s : segs) {
        Vec2 d = Nrm(s.second - s.first);
        float L = sqrtf((s.second.x - s.first.x) * (s.second.x - s.first.x) + (s.second.y - s.first.y) * (s.second.y - s.first.y));
        int n = (int)(L / 0.035f) + 2;
        for (int i = 0; i < n; i++) {
            float t = Lerp(0.25f, 1.0f, (i + rng.F()) / n);
            Vec2 p = s.first + (s.second - s.first) * t;
            Vec2 ld = Rot(d, rng.Range(-1.3f, 1.3f));
            Vec2 b = p + ld * 0.015f;
            P.Stroke(p, b, 1.2f, 1.0f, twigC, twigC);
            float sc = rng.Range(0.8f, 1.15f);
            Vec2 lb = b;
            Vec2 tipP = lb + ld * leafLen * sc;
            if (tipP.x < 0.02f || tipP.x > 0.98f || tipP.y < 0.02f || tipP.y > 0.98f) continue;
            P.Leaf(lb, ld, leafLen * sc, leafWid * sc, leafCol(), lobes, rng);
        }
        // terminal leaf
        P.Leaf(s.second, d, leafLen, leafWid, leafCol(), lobes, rng);
    }
}

float Coverage(const std::vector<float>& a, int n, float scale) {
    int c = 0;
    for (int i = 0; i < n * n; i++) c += a[i] * scale > 0.5f;
    return (float)c / (n * n);
}
u8 ToSrgb8(float v) {
    v = Clamp(v, 0.0f, 1.0f);
    float s = v <= 0.0031308f ? v * 12.92f : 1.055f * powf(v, 1 / 2.4f) - 0.055f;
    return (u8)(s * 255 + 0.5f);
}
}  // namespace

void Renderer::BuildFoliageTexture() {
    std::vector<u8> out;
    int mips = 0;
    for (int n = kFolN; n >= 1; n >>= 1) mips++;
    for (int layer = 0; layer < kFolLayers; layer++) {
        Painter P(kFolN);
        Rng rng(1234 + layer * 77);
        if (layer == 0) PaintConifer(P, rng);
        else PaintBroadleaf(P, rng, layer);
        // bleed the average foliage colour under transparent texels (no dark halos when filtering)
        Vec3 avg(0); float aw = 0;
        for (int i = 0; i < kFolN * kFolN; i++) { float a = P.c[i * 4 + 3]; avg += Vec3(P.c[i * 4], P.c[i * 4 + 1], P.c[i * 4 + 2]) * a; aw += a; }
        avg = avg / std::max(aw, 1e-3f);
        for (int i = 0; i < kFolN * kFolN; i++) {
            float a = P.c[i * 4 + 3];
            for (int k = 0; k < 3; k++) P.c[i * 4 + k] = Lerp(avg[k], P.c[i * 4 + k], Clamp(a * 4.0f, 0.0f, 1.0f));
        }
        std::vector<float> col = P.c;
        std::vector<float> alpha0((size_t)kFolN * kFolN);
        for (int i = 0; i < kFolN * kFolN; i++) alpha0[i] = col[i * 4 + 3];
        float cov0 = Coverage(alpha0, kFolN, 1.0f);
        int n = kFolN;
        for (int m = 0; m < mips; m++) {
            // coverage-preserving alpha scale for this mip
            std::vector<float> al((size_t)n * n);
            for (int i = 0; i < n * n; i++) al[i] = col[i * 4 + 3];
            float lo = 0.5f, hi = 4.0f, sc = 1.0f;
            if (m > 0) {
                for (int it = 0; it < 14; it++) { sc = 0.5f * (lo + hi); if (Coverage(al, n, sc) < cov0) lo = sc; else hi = sc; }
            }
            for (int i = 0; i < n * n; i++) {
                out.push_back(ToSrgb8(col[i * 4])); out.push_back(ToSrgb8(col[i * 4 + 1])); out.push_back(ToSrgb8(col[i * 4 + 2]));
                out.push_back((u8)(Clamp(col[i * 4 + 3] * sc, 0.0f, 1.0f) * 255 + 0.5f));
            }
            if (n == 1) break;
            int h = n / 2;
            std::vector<float> nx((size_t)h * h * 4);
            for (int y = 0; y < h; y++)
                for (int x = 0; x < h; x++) {
                    float s[4] = {}, wsum = 0;
                    for (int k = 0; k < 4; k++) {
                        const float* p = &col[((size_t)(y * 2 + (k >> 1)) * n + x * 2 + (k & 1)) * 4];
                        float w = p[3] + 0.02f;
                        for (int j = 0; j < 3; j++) s[j] += p[j] * w;
                        s[3] += p[3]; wsum += w;
                    }
                    float* q = &nx[((size_t)y * h + x) * 4];
                    for (int j = 0; j < 3; j++) q[j] = s[j] / wsum;
                    q[3] = s[3] * 0.25f;
                }
            col.swap(nx);
            n = h;
        }
    }
    foliageTex = g_gfx.CreateTexture2D(kFolN, kFolN, DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, out.data(), kFolN * 4, 4, mips, kFolLayers);
    g_gfx.tableTail[6] = foliageTex.srv;
    LogWrite("foliage: %d layers %dpx", kFolLayers, kFolN);
}
