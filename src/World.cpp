// Terrain generation, queries, collision and prop drawing.
#include "World.h"
#include "Interiors.h"
#include "Renderer.h"
#include <thread>

World g_world;

static float Terrace(float v, float steps) {
    float s = v * steps, f = s - floorf(s);
    return (floorf(s) + SmoothStep(0.78f, 1.0f, f)) / steps;
}

static float SegDist(Vec2 p, Vec2 a, Vec2 b, float* tOut = nullptr) {
    Vec2 ab = b - a; float l2 = Dot(ab, ab);
    float t = l2 > 0 ? Clamp(Dot(p - a, ab) / l2, 0, 1) : 0;
    if (tOut) *tOut = t;
    return Length(p - (a + ab * t));
}

template <class F> static void ParallelRows(int rows, F fn) {
#ifdef __EMSCRIPTEN__
    for (int r = 0; r < rows; r++) fn(r);   // no threads in the browser build
    return;
#endif
    unsigned n = std::max(1u, std::min(4u, std::thread::hardware_concurrency()));
    std::vector<std::thread> th;
    for (unsigned t = 0; t < n; t++)
        th.emplace_back([=]() { for (int r = (int)t; r < rows; r += (int)n) fn(r); });
    for (auto& t : th) t.join();
}

// ------------------------------------------------------------------ height
void World::GenerateHeight(Rng& rng) {
    height.assign((size_t)kHeightRes * kHeightRes, 0);
    u32 s = seed;
    // Lake and river layout
    Vec2 lakeC(880, 260);
    // River polyline: from the western hills, meandering east, into the lake.
    riverPath.clear();
    Vec2 p(-1900, 760);
    Vec2 target = lakeC + Vec2(-380, 60);
    int steps = 46;
    for (int i = 0; i <= steps; i++) {
        float t = (float)i / steps;
        Vec2 base = Vec2(Lerp(-1900, target.x, t), Lerp(760, target.y, t));
        float wig = sinf(t * 9.0f + 1.3f) * 130 * (1 - t * 0.5f) + Fbm2(t * 6, 3.3f, 3, s + 5) * 160;
        Vec2 perp = Normalize(Vec2(-(target.y - 760), target.x + 1900));
        riverPath.push_back(base + perp * wig);
    }
    riverPath.push_back(lakeC);
    (void)p; (void)rng;

    const float half = kWorldSize * 0.5f, texel = kWorldSize / kHeightRes;
    std::vector<float> erodeMask((size_t)kHeightRes * kHeightRes, 0.0f);
    ParallelRows(kHeightRes, [&](int zi) {
        for (int xi = 0; xi < kHeightRes; xi++) {
            float x = -half + (xi + 0.5f) * texel, z = -half + (zi + 0.5f) * texel;
            // rolling prairie
            float h = 105 + Fbm2(x / 1100, z / 1100, 4, s) * 55 + Fbm2(x / 260, z / 260, 3, s + 11) * 9 + Fbm2(x / 60, z / 60, 2, s + 12) * 1.5f;
            // northern mountains (Sawtooth Peaks)
            float mN = SmoothStep(450, 1500, z + Fbm2(x / 700, 0.5f, 3, s + 21) * 300);
            if (mN > 0) {
                float r = Ridged2(x / 820 + 3.1f, z / 820 + 7.7f, 7, s + 31);
                float big = Fbm2(x / 1600, z / 1600, 3, s + 33) * 0.5f + 0.5f;
                h += mN * (powf(r, 1.7f) * 720 * (0.55f + big * 0.7f) + 60);
            }
            // western foothills (aspen country)
            float mW = SmoothStep(-500, -1500, x + Fbm2(0.3f, z / 600, 3, s + 41) * 250) * (1 - mN * 0.6f);
            if (mW > 0) h += mW * (Fbm2(x / 420, z / 420, 5, s + 43) * 0.5f + 0.55f) * 210;
            // southern badlands: terraced mesas and buttes
            float mS = SmoothStep(-450, -1250, z + Fbm2(x / 500, 1.7f, 3, s + 51) * 250);
            if (mS > 0) {
                float m = Saturate((Fbm2(x / 520, z / 520, 4, s + 53) + 0.05f) * 2.6f);
                float buttes = Saturate((Fbm2(x / 180, z / 180, 3, s + 57) - 0.25f) * 4.0f) * Saturate(1 - m * 1.5f);
                h = Lerp(h, 92 + Fbm2(x / 300, z / 300, 3, s + 55) * 10, mS * 0.8f);
                h += mS * (Terrace(m, 3.0f) * 170 + Terrace(buttes, 2.0f) * 120);
            }
            // world rim: tall ranges outside the playable area
            float edge = std::max(fabsf(x), fabsf(z));
            float mE = SmoothStep(1650, 2500, edge + Fbm2(x / 500, z / 500, 3, s + 61) * 250);
            if (mE > 0) h += mE * (powf(Ridged2(x / 650, z / 650, 6, s + 63), 1.5f) * 650 + 250);
            erodeMask[(size_t)zi * kHeightRes + xi] = std::max(mN, std::max(mE, mW * 0.6f));

            // lake basin with a ragged shoreline
            Vec2 q(x, z);
            float ang = atan2f(z - lakeC.y, x - lakeC.x);
            float lakeR = 420 + Fbm2(cosf(ang) * 2 + 9, sinf(ang) * 2 + 9, 4, s + 71) * 260;
            float dl = Length(q - lakeC);
            float lk = SmoothStep(lakeR + 220, lakeR - 30, dl);
            if (lk > 0) {
                float bed = kWaterLevel - 3 - Saturate(1 - dl / lakeR) * 16;
                h = Lerp(h, std::min(h, bed + std::max(0.0f, dl - lakeR) * 0.06f), lk);
            }
            // river: wide valley + channel
            float dr = 1e9f, tr = 0;
            for (size_t i = 0; i + 1 < riverPath.size(); i++) {
                float t; float d = SegDist(q, riverPath[i], riverPath[i + 1], &t);
                if (d < dr) { dr = d; tr = (i + t) / (riverPath.size() - 1); }
            }
            float w = 12 + tr * 16;
            float valley = SmoothStep(w + 320, w + 10, dr);
            if (valley > 0) {
                float floorH = kWaterLevel + 2.5f + std::max(0.0f, dr - w) * 0.10f;
                h = Lerp(h, std::min(h, floorH + (h - floorH) * 0.25f), valley);
            }
            float ch = SmoothStep(w + 16, w - 4, dr);
            if (ch > 0) h = Lerp(h, kWaterLevel - 2.5f - Saturate(1 - dr / (w + 6)) * 1.5f, ch);
            height[(size_t)zi * kHeightRes + xi] = h;
        }
    });
    Erode(erodeMask);
}

// Hydraulic erosion by simulated rain droplets (after S. Lague's droplet model): each droplet runs
// downhill, picks up sediment where it speeds up and drops it where it slows, carving dendritic
// gullies and scree fans into the ranges. Heights are handled in texel units so slopes are O(1).
void World::Erode(const std::vector<float>& mask) {
    const int N = kHeightRes;
    const float texel = kWorldSize / kHeightRes, inv = 1.0f / texel;
    std::vector<float>& H = height;
    for (float& h : H) h *= inv;
    // erosion brush: radius 2 disc
    struct BW { int dx, dz; float w; };
    std::vector<BW> brush; float wsum = 0;
    const int R = 2;
    for (int dz = -R; dz <= R; dz++)
        for (int dx = -R; dx <= R; dx++) {
            float d = sqrtf((float)(dx * dx + dz * dz));
            if (d <= R) { float w = 1 - d / (R + 0.5f); brush.push_back({dx, dz, w}); wsum += w; }
        }
    for (auto& b : brush) b.w /= wsum;
    auto grad = [&](float x, float z, float& gx, float& gz) {
        int ix = (int)x, iz = (int)z; float fx = x - ix, fz = z - iz;
        size_t i = (size_t)iz * N + ix;
        float h00 = H[i], h10 = H[i + 1], h01 = H[i + N], h11 = H[i + N + 1];
        gx = (h10 - h00) * (1 - fz) + (h11 - h01) * fz;
        gz = (h01 - h00) * (1 - fx) + (h11 - h10) * fx;
        return h00 * (1 - fx) * (1 - fz) + h10 * fx * (1 - fz) + h01 * (1 - fx) * fz + h11 * fx * fz;
    };
    const float inertia = 0.06f, capacity = 5.0f, minSlope = 0.02f, depositK = 0.25f, erodeK = 0.35f, evap = 0.025f, gravity = 4.0f;
    const int life = 48;
    u32 st = 0x9E3779B9u ^ seed;
    auto rnd = [&]() { st ^= st << 13; st ^= st >> 17; st ^= st << 5; return (st & 0xFFFFFF) / 16777216.0f; };
    const int drops = N * N / 7;
    double t0 = GetTickCount();
    int done = 0;
    for (int d = 0; d < drops; d++) {
        float x = 3 + rnd() * (N - 7), z = 3 + rnd() * (N - 7);
        float m = mask[(size_t)z * N + (size_t)x];
        if (m < 0.08f || rnd() > m) continue;   // rain where the ranges are
        done++;
        float dx = 0, dz = 0, speed = 1, water = 1, sed = 0;
        for (int step = 0; step < life; step++) {
            int ix = (int)x, iz = (int)z;
            float fx = x - ix, fz = z - iz;
            float gx, gz; float h = grad(x, z, gx, gz);
            dx = dx * inertia - gx * (1 - inertia);
            dz = dz * inertia - gz * (1 - inertia);
            float l = sqrtf(dx * dx + dz * dz);
            if (l < 1e-6f) break;
            dx /= l; dz /= l;
            float nx = x + dx, nz = z + dz;
            if (nx < 3 || nz < 3 || nx >= N - 4 || nz >= N - 4) break;
            float ngx, ngz; float nh = grad(nx, nz, ngx, ngz);
            float dh = nh - h;
            float cap = std::max(-dh, minSlope) * speed * water * capacity;
            size_t i = (size_t)iz * N + ix;
            if (sed > cap || dh > 0) {
                // deposit (fill the pit when going uphill)
                float amt = dh > 0 ? std::min(dh, sed) : (sed - cap) * depositK;
                sed -= amt;
                H[i] += amt * (1 - fx) * (1 - fz); H[i + 1] += amt * fx * (1 - fz);
                H[i + N] += amt * (1 - fx) * fz; H[i + N + 1] += amt * fx * fz;
            } else {
                float amt = std::min((cap - sed) * erodeK, -dh) * m;
                for (const auto& b : brush) {
                    int bx = ix + b.dx, bz = iz + b.dz;
                    if (bx < 0 || bz < 0 || bx >= N || bz >= N) continue;
                    float& hh = H[(size_t)bz * N + bx];
                    float e = std::min(amt * b.w, hh);
                    hh -= e; sed += e;
                }
            }
            speed = sqrtf(std::max(0.0f, speed * speed - dh * gravity));
            speed = std::min(speed, 6.0f);
            water *= 1 - evap;
            x = nx; z = nz;
        }
    }
    for (float& h : H) h *= texel;
    LOG("Erosion: %d droplets in %.0f ms", done, GetTickCount() - t0);
}

float World::RoadDistance(float x, float z) const {
    float best = 1e9f;
    Vec2 p(x, z);
    for (auto& r : roads) best = std::min(best, SegDist(p, r.a, r.b));
    return best;
}

void World::FlattenArea(const Vec3& c, float r, float falloff, float h) {
    float texel = kWorldSize / kHeightRes, half = kWorldSize * 0.5f;
    int x0 = (int)((c.x - r - falloff + half) / texel), x1 = (int)((c.x + r + falloff + half) / texel);
    int z0 = (int)((c.z - r - falloff + half) / texel), z1 = (int)((c.z + r + falloff + half) / texel);
    for (int zi = std::max(0, z0); zi <= std::min(kHeightRes - 1, z1); zi++)
        for (int xi = std::max(0, x0); xi <= std::min(kHeightRes - 1, x1); xi++) {
            float x = -half + (xi + 0.5f) * texel, z = -half + (zi + 0.5f) * texel;
            float d = Length(Vec2(x - c.x, z - c.z));
            float t = SmoothStep(r + falloff, r, d);
            float& hh = height[(size_t)zi * kHeightRes + xi];
            hh = Lerp(hh, h, t);
        }
}

void World::CarveRiverAndRoads(Rng& rng) {
    // Roads: from town to the lake, the mountains, the badlands, the western hills.
    Vec2 town(townCenter.x, townCenter.z);
    Vec2 dests[] = {Vec2(560, 150), Vec2(-60, 1250), Vec2(40, -1350), Vec2(-1350, -120), Vec2(1150, -700), Vec2(-900, -900)};
    // three of the roads lead to the other towns
    for (size_t t = 1; t < towns.size() && t <= 3; t++) dests[t] = Vec2(towns[t].center.x, towns[t].center.z);
    roads.clear();
    // main street segments
    for (const Town& T : towns) {
        Vec2 c(T.center.x, T.center.z), dirS(cosf(T.yaw), -sinf(T.yaw));
        roads.push_back({c - dirS * T.halfLen, c + dirS * T.halfLen});
    }
    for (auto& d : dests) {
        Vec2 a = town;
        int n = 14;
        Vec2 prev = a;
        for (int i = 1; i <= n; i++) {
            float t = (float)i / n;
            Vec2 b(Lerp(a.x, d.x, t), Lerp(a.y, d.y, t));
            Vec2 perp = Normalize(Vec2(-(d.y - a.y), d.x - a.x));
            float wig = (i == n) ? 0 : Fbm2(t * 4 + d.x * 0.01f, d.y * 0.01f, 3, seed + 81) * 140 * sinf(t * PI);
            b += perp * wig;
            roads.push_back({prev, b});
            prev = b;
        }
    }
    (void)rng;
    // Smooth the terrain along roads: blend towards a low-pass height.
    const float half = kWorldSize * 0.5f, texel = kWorldSize / kHeightRes;
    std::vector<float> blurred(height.size());
    {
        std::vector<float> tmp(height.size());
        const int R = 7;
        ParallelRows(kHeightRes, [&](int z) {
            float acc = 0; int cnt = 0;
            for (int x = -R; x <= R; x++) { acc += RawHeight(x, z); cnt++; }
            for (int x = 0; x < kHeightRes; x++) {
                tmp[(size_t)z * kHeightRes + x] = acc / cnt;
                acc += RawHeight(x + R + 1, z) - RawHeight(x - R, z);
            }
        });
        ParallelRows(kHeightRes, [&](int x) {
            auto T = [&](int xx, int zz) { return tmp[(size_t)Clamp((float)zz, 0, kHeightRes - 1) * kHeightRes + xx]; };
            float acc = 0; int cnt = 0;
            for (int z = -R; z <= R; z++) { acc += T(x, z); cnt++; }
            for (int z = 0; z < kHeightRes; z++) {
                blurred[(size_t)z * kHeightRes + x] = acc / cnt;
                acc += T(x, z + R + 1) - T(x, z - R);
            }
        });
    }
    // only the playable area has roads
    int lo = (int)((-kPlayHalf - 100 + half) / texel), hi = (int)((kPlayHalf + 100 + half) / texel);
    ParallelRows(hi - lo, [&](int r) {
        int zi = lo + r;
        for (int xi = lo; xi < hi; xi++) {
            float x = -half + (xi + 0.5f) * texel, z = -half + (zi + 0.5f) * texel;
            float d = RoadDistance(x, z);
            if (d > 16) continue;
            float t = SmoothStep(16, 4, d);
            float& h = height[(size_t)zi * kHeightRes + xi];
            float b = blurred[(size_t)zi * kHeightRes + xi];
            if (b < kWaterLevel + 1.5f) b = std::max(b, kWaterLevel + 1.0f);   // fords
            h = Lerp(h, b, t * 0.85f);
        }
    });
}

// ------------------------------------------------------------------ biomes
void World::ComputeBiomes() {
    biome.assign((size_t)kBiomeRes * kBiomeRes, 0);
    const float half = kWorldSize * 0.5f, texel = kWorldSize / kBiomeRes;
    Vec2 lakeC(880, 260);
    ParallelRows(kBiomeRes, [&](int zi) {
        for (int xi = 0; xi < kBiomeRes; xi++) {
            float x = -half + (xi + 0.5f) * texel, z = -half + (zi + 0.5f) * texel;
            float h = Height(x, z);
            Vec3 n = Normal(x, z);
            float desert = SmoothStep(-400, -1100, z + Fbm2(x / 400, 2.2f, 3, seed + 51) * 260);
            // forests: mid-altitude slopes in the north and west, groves elsewhere
            float alt = SmoothStep(115, 165, h) * SmoothStep(445, 380, h);
            float patches = Fbm2(x / 380, z / 380, 4, seed + 91) * 0.5f + 0.5f;
            float forest = alt * Saturate(patches * 1.8f - 0.35f) * Saturate(n.y * 3 - 1.7f);
            forest = std::max(forest, Saturate(patches * 2.2f - 1.45f) * (1 - desert));   // scattered groves
            forest *= (1 - desert * 0.9f);
            // meadow lushness near water and in the hills
            float dr = 1e9f;
            for (size_t i = 0; i + 1 < riverPath.size(); i++) dr = std::min(dr, SegDist(Vec2(x, z), riverPath[i], riverPath[i + 1]));
            float dl = Length(Vec2(x, z) - lakeC) - 450;
            float wet = std::max(SmoothStep(220, 20, dr), SmoothStep(260, 0, dl));
            float hills = SmoothStep(-500, -1300, x) * 0.6f + SmoothStep(160, 260, h) * 0.5f;
            float meadow = Saturate(std::max(wet, hills) * (0.7f + Fbm2(x / 200, z / 200, 3, seed + 93) * 0.6f)) * (1 - desert);
            float road = SmoothStep(7.5f, 3.0f, RoadDistance(x, z));
            if (std::max(fabsf(x), fabsf(z)) > kPlayHalf + 120) road = 0;
            auto q = [](float v) { return (u32)(Saturate(v) * 255); };
            biome[(size_t)zi * kBiomeRes + xi] = q(desert) | (q(forest) << 8) | (q(meadow) << 16) | (q(road) << 24);
        }
    });
}

// ------------------------------------------------------------------ queries
float World::Height(float x, float z) const {
    const float half = kWorldSize * 0.5f, texel = kWorldSize / kHeightRes;
    float fx = (x + half) / texel - 0.5f, fz = (z + half) / texel - 0.5f;
    fx = Clamp(fx, 0, kHeightRes - 1.001f); fz = Clamp(fz, 0, kHeightRes - 1.001f);
    int ix = (int)fx, iz = (int)fz;
    float tx = fx - ix, tz = fz - iz;
    const float* r0 = &height[(size_t)iz * kHeightRes + ix];
    const float* r1 = r0 + kHeightRes;
    return Lerp(Lerp(r0[0], r0[1], tx), Lerp(r1[0], r1[1], tx), tz);
}

Vec3 World::Normal(float x, float z) const {
    float e = kWorldSize / kHeightRes;
    float hl = Height(x - e, z), hr = Height(x + e, z), hd = Height(x, z - e), hu = Height(x, z + e);
    return Normalize(Vec3(hl - hr, 2 * e, hd - hu));
}

Vec4 World::Biome(float x, float z) const {
    const float half = kWorldSize * 0.5f, texel = kWorldSize / kBiomeRes;
    int ix = (int)Clamp((x + half) / texel, 0, kBiomeRes - 1), iz = (int)Clamp((z + half) / texel, 0, kBiomeRes - 1);
    u32 b = biome.empty() ? 0 : biome[(size_t)iz * kBiomeRes + ix];
    return Vec4((b & 255) / 255.f, ((b >> 8) & 255) / 255.f, ((b >> 16) & 255) / 255.f, ((b >> 24) & 255) / 255.f);
}

bool World::Raycast(const Vec3& o, const Vec3& d, float maxT, float& t) const {
    float step = 1.5f, prev = 0;
    float prevDiff = o.y - Height(o.x, o.z);
    if (prevDiff < 0) { t = 0; return true; }
    for (float s = step; s <= maxT; s += step) {
        Vec3 p = o + d * s;
        float diff = p.y - Height(p.x, p.z);
        if (diff < 0) {
            t = prev + (s - prev) * (prevDiff / (prevDiff - diff));
            return true;
        }
        prev = s; prevDiff = diff;
        step = std::min(8.0f, 1.0f + s * 0.01f);
    }
    return false;
}

bool World::Collide(Vec3& pos, float radius) const {
    bool moved = false;
    int cx = (int)((pos.x + kWorldSize * 0.5f) / kCell), cz = (int)((pos.z + kWorldSize * 0.5f) / kCell);
    for (int gz = cz - 1; gz <= cz + 1; gz++)
        for (int gx = cx - 1; gx <= cx + 1; gx++) {
            if (gx < 0 || gz < 0 || gx >= kGrid || gz >= kGrid) continue;
            for (int i : grid[gz * kGrid + gx]) {
                const Prop& p = props[i];
                if (p.collide <= 0 && p.box.x <= 0) continue;
                if (pos.y > p.pos.y + p.height || pos.y < p.pos.y - 3) continue;
                if (p.box.x > 0) {
                    float c = cosf(p.yaw), s = sinf(p.yaw);
                    Vec2 d(pos.x - p.pos.x, pos.z - p.pos.z);
                    // local: x' = d.x*c - d.z*s ... matches RotationY(yaw)
                    float lx = d.x * c - d.y * s, lz = d.x * s + d.y * c;
                    float ex = p.box.x + radius, ez = p.box.y + radius;
                    if (fabsf(lx) < ex && fabsf(lz) < ez) {
                        float px = ex - fabsf(lx), pz = ez - fabsf(lz);
                        if (px < pz) lx = Sign(lx) * ex; else lz = Sign(lz) * ez;
                        // back to world
                        pos.x = p.pos.x + lx * c + lz * s;
                        pos.z = p.pos.z - lx * s + lz * c;
                        moved = true;
                    }
                } else {
                    Vec2 d(pos.x - p.pos.x, pos.z - p.pos.z);
                    float r = p.collide + radius, l = Length(d);
                    if (l < r && l > 1e-4f) { d = d * (r / l); pos.x = p.pos.x + d.x; pos.z = p.pos.z + d.y; moved = true; }
                }
            }
        }
    return moved;
}

float World::RaycastProps(const Vec3& o, const Vec3& d, float maxT, int* hitProp) const {
    float best = maxT;
    if (hitProp) *hitProp = -1;
    // walk cells along the ray
    float stepLen = kCell * 0.5f;
    int lastCx = -999, lastCz = -999;
    std::vector<int> seen;
    for (float s = 0; s <= maxT + kCell; s += stepLen) {
        Vec3 p = o + d * std::min(s, maxT);
        int cx = (int)((p.x + kWorldSize * 0.5f) / kCell), cz = (int)((p.z + kWorldSize * 0.5f) / kCell);
        if (cx == lastCx && cz == lastCz) continue;
        lastCx = cx; lastCz = cz;
        for (int gz = cz - 1; gz <= cz + 1; gz++)
            for (int gx = cx - 1; gx <= cx + 1; gx++) {
                if (gx < 0 || gz < 0 || gx >= kGrid || gz >= kGrid) continue;
                for (int i : grid[gz * kGrid + gx]) {
                    const Prop& p = props[i];
                    if (p.collide <= 0 && p.box.x <= 0) continue;
                    float t = -1;
                    if (p.box.x > 0) {
                        // ray vs oriented box (slab test in local space)
                        float c = cosf(p.yaw), sn = sinf(p.yaw);
                        Vec3 ro = o - p.pos;
                        Vec3 lo(ro.x * c - ro.z * sn, ro.y, ro.x * sn + ro.z * c);
                        Vec3 ld(d.x * c - d.z * sn, d.y, d.x * sn + d.z * c);
                        Vec3 mn(-p.box.x, -1, -p.box.y), mx(p.box.x, p.height, p.box.y);
                        float t0 = 0, t1 = best;
                        bool hit = true;
                        for (int a = 0; a < 3 && hit; a++) {
                            if (fabsf(ld[a]) < 1e-6f) { if (lo[a] < mn[a] || lo[a] > mx[a]) hit = false; continue; }
                            float ta = (mn[a] - lo[a]) / ld[a], tb = (mx[a] - lo[a]) / ld[a];
                            if (ta > tb) std::swap(ta, tb);
                            t0 = std::max(t0, ta); t1 = std::min(t1, tb);
                            if (t0 > t1) hit = false;
                        }
                        if (hit) t = t0;
                    } else {
                        // vertical cylinder
                        Vec2 oc(o.x - p.pos.x, o.z - p.pos.z), dd(d.x, d.z);
                        float a = Dot(dd, dd), b = Dot(oc, dd), cc = Dot(oc, oc) - p.collide * p.collide;
                        if (a > 1e-8f) {
                            float disc = b * b - a * cc;
                            if (disc >= 0) {
                                float tt = (-b - sqrtf(disc)) / a;
                                if (tt < 0 && cc < 0) tt = 0;
                                float y = o.y + d.y * tt;
                                if (tt >= 0 && y >= p.pos.y - 1 && y <= p.pos.y + p.height) t = tt;
                            }
                        }
                    }
                    if (t >= 0 && t < best) { best = t; if (hitProp) *hitProp = i; }
                }
            }
        if (s > best) break;
    }
    return best;
}

bool World::LineOfSight(const Vec3& a, const Vec3& b) const {
    Vec3 d = b - a; float len = Length(d);
    if (len < 1e-3f) return true;
    d = d / len;
    float t;
    if (Raycast(a, d, len, t)) return false;
    return RaycastProps(a, d, len, nullptr) >= len - 0.01f;
}

const Place* World::NearestPlace(const Vec3& p, int type, float maxDist) const {
    const Place* best = nullptr; float bd = maxDist;
    for (auto& pl : places) {
        if (type >= 0 && pl.type != type) continue;
        float d = DistanceXZ(p, pl.pos);
        if (d < bd) { bd = d; best = &pl; }
    }
    return best;
}

// ------------------------------------------------------------------ props
void World::AddProp(Prop p) {
    p.world = Mat4::Scale(Vec3(p.scale)) * Mat4::RotationY(p.yaw) * Mat4::Translation(p.pos);
    props.push_back(p);
}

void World::IndexProps() {
    grid.assign((size_t)kGrid * kGrid, {});
    for (size_t i = 0; i < props.size(); i++) {
        int cx = (int)((props[i].pos.x + kWorldSize * 0.5f) / kCell), cz = (int)((props[i].pos.z + kWorldSize * 0.5f) / kCell);
        if (cx < 0 || cz < 0 || cx >= kGrid || cz >= kGrid) continue;
        grid[cz * kGrid + cx].push_back((int)i);
    }
}

void World::DrawProps(Renderer& r, const Camera& cam, float treeDist) {
    float maxD = treeDist;
    int cx = (int)((cam.pos.x + kWorldSize * 0.5f) / kCell), cz = (int)((cam.pos.z + kWorldSize * 0.5f) / kCell);
    int R = (int)(maxD / kCell) + 1;
    float shadowD = r.settings.shadowDistance * 1.1f;
    for (int gz = std::max(0, cz - R); gz <= std::min(kGrid - 1, cz + R); gz++)
        for (int gx = std::max(0, cx - R); gx <= std::min(kGrid - 1, cx + R); gx++) {
            auto& cell = grid[gz * kGrid + gx];
            if (cell.empty()) continue;
            Vec3 cc(-kWorldSize * 0.5f + (gx + 0.5f) * kCell, cam.pos.y, -kWorldSize * 0.5f + (gz + 0.5f) * kCell);
            float cd = DistanceXZ(cc, cam.pos);
            if (cd > maxD + kCell) continue;
            cc.y = props[cell[0]].pos.y;
            if (!cam.SphereVisible(cc, kCell * 0.75f + 60)) {
                // still allow shadow casters close by
                if (cd > shadowD) continue;
            }
            for (int i : cell) {
                const Prop& p = props[i];
                float d = Distance(p.pos, cam.pos);
                if (d > p.drawDist) continue;
                bool vis = cam.SphereVisible(p.pos + Vec3(0, p.bound * 0.5f, 0), p.bound);
                bool caster = d < shadowD;
                if (!vis && !caster) continue;
                DrawOpts o;
                o.tint = p.tint; o.material = p.material; o.wind = p.wind; o.emissive = p.emissive;
                o.shadow = caster;
                o.reflect = d < 900 && (p.kind != PK_SMALL);
                // distance fade near the draw limit
                o.fade = Saturate((p.drawDist - d) / (p.drawDist * 0.12f));
                int mesh = p.mesh;
                if (p.lodMesh >= 0 && d > 160) mesh = p.lodMesh;
                if (!vis) { o.reflect = false; }
                if (!vis && caster) {
                    // shadow-only: draw with fade 1 but it is culled by the camera anyway
                }
                r.Draw(mesh, p.world, o);
            }
        }
}

// ------------------------------------------------------------------ interiors
Vec2 World::InteriorLocal(int i, const Vec3& p) const {
    const Interior& in = interiors[i];
    float c = cosf(in.yaw), s = sinf(in.yaw), dx = p.x - in.pos.x, dz = p.z - in.pos.z;
    return Vec2(dx * c - dz * s, dx * s + dz * c);
}

Vec3 World::InteriorPoint(int i, float lx, float lz) const {
    const Interior& in = interiors[i];
    float c = cosf(in.yaw), s = sinf(in.yaw);
    return Vec3(in.pos.x + lx * c + lz * s, in.pos.y + in.s.floor, in.pos.z - lx * s + lz * c);
}

int World::InteriorAt(const Vec3& p, float margin) const {
    for (size_t i = 0; i < interiors.size(); i++) {
        const Interior& in = interiors[i];
        if (fabsf(p.x - in.pos.x) > in.d + 4 || fabsf(p.z - in.pos.z) > in.d + 4) continue;
        if (p.y < in.pos.y - 1.0f || p.y > in.pos.y + in.ceil + 0.5f) continue;
        Vec2 l = InteriorLocal((int)i, p);
        if (fabsf(l.x) < in.w * 0.5f - in.s.wallT + margin && fabsf(l.y) < in.d * 0.5f - in.s.wallT + margin) return (int)i;
    }
    return -1;
}

float World::FloorHeight(float x, float z) const {
    float g = Height(x, z);
    for (size_t i = 0; i < interiors.size(); i++) {
        const Interior& in = interiors[i];
        if (fabsf(x - in.pos.x) > in.d + 5 || fabsf(z - in.pos.z) > in.d + 5) continue;
        Vec2 l = InteriorLocal((int)i, Vec3(x, 0, z));
        float hw = in.w * 0.5f, hd = in.d * 0.5f;
        const InteriorShape& S = in.s;
        if (fabsf(l.x) < hw && l.y > -hd && l.y < hd) return std::max(g, in.pos.y + S.floor);                                   // floor
        if (fabsf(l.x) < S.doorHalf + 0.25f && l.y > S.frontOuter - 0.05f && l.y <= -hd) return std::max(g, in.pos.y + S.floor);  // doorway
        if (S.porchDepth > 0 && fabsf(l.x) < S.porchHalf && l.y > S.frontOuter - S.porchDepth && l.y <= S.frontOuter)
            return std::max(g, in.pos.y + S.porchY);                                                                           // porch deck
    }
    return g;
}

// ------------------------------------------------------------------ towns
Vec3 World::TownAt(int t, float along, float side) const {
    const Town& T = towns[std::max(0, std::min(t, (int)towns.size() - 1))];
    Vec3 A(cosf(T.yaw), 0, -sinf(T.yaw)), N(sinf(T.yaw), 0, cosf(T.yaw));
    Vec3 p = T.center + A * along + N * side;
    p.y = Height(p.x, p.z);
    return p;
}
int World::TownOf(const Vec3& p, float extra) const {
    for (size_t i = 0; i < towns.size(); i++)
        if (Length(Vec2(p.x - towns[i].center.x, p.z - towns[i].center.z)) < towns[i].radius + extra) return (int)i;
    return -1;
}
int World::NearestTown(const Vec3& p) const {
    int best = 0; float bd = 1e18f;
    for (size_t i = 0; i < towns.size(); i++) {
        float d = Length(Vec2(p.x - towns[i].center.x, p.z - towns[i].center.z));
        if (d < bd) { bd = d; best = (int)i; }
    }
    return best;
}
