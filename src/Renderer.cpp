#include "Renderer.h"
#include "World.h"
#include "ShaderSources.inc"

Renderer g_renderer;

struct FrameConstants {
    Mat4 viewProj, invViewProj, view, shadow0, shadow1, shadow2;
    Vec4 cascadeSplits, camPos, sunDir, sunColor, skyAmbient, groundAmbient, fogParams, screen, worldInfo, moonDir, windInfo, misc, camFwd;
    Vec4 lightPos[16], lightCol[16];
    Vec4 lightInfo;
    Vec4 indoorA, indoorB;   // walk-in building around the camera/player: centre xz, cos/sin yaw | half extents, floor y, ceiling y
    Vec4 indoorC, indoorD;   // doorway half width/top, side window count/spacing | window half width, y0, y1
};

// ------------------------------------------------------------------ camera
void Camera::Update(float aspect) {
    fwd = YawPitchToDir(yaw, pitch);
    Vec3 worldUp(sinf(roll) * cosf(yaw), cosf(roll), -sinf(roll) * sinf(yaw));
    right = Normalize(Cross(worldUp, fwd));
    up = Cross(fwd, right);
    view = Mat4::LookAt(pos, pos + fwd, up);
    proj = Mat4::Perspective(fov, aspect, zNear, zFar);
    viewProj = view * proj;
    invViewProj = viewProj.Inverse();
    // Frustum planes (Gribb/Hartmann) for row-vector matrices: use columns.
    const Mat4& m = viewProj;
    auto col = [&](int c) { return Vec4(m.m[0][c], m.m[1][c], m.m[2][c], m.m[3][c]); };
    Vec4 c0 = col(0), c1 = col(1), c2 = col(2), c3 = col(3);
    planes[0] = c3 + c0; planes[1] = c3 + c0 * -1; planes[2] = c3 + c1; planes[3] = c3 + c1 * -1; planes[4] = c2; planes[5] = c3 + c2 * -1;
    for (auto& p : planes) { float l = Length(p.xyz()); p = p * (1.0f / l); }
}

void Camera::LookAt(const Vec3& eye, const Vec3& target) {
    pos = eye;
    Vec3 d = Normalize(target - eye);
    yaw = atan2f(d.x, d.z);
    pitch = -asinf(Clamp(d.y, -1, 1));
}

bool Camera::SphereVisible(const Vec3& c, float r) const {
    for (int i = 0; i < 6; i++)
        if (Dot(planes[i].xyz(), c) + planes[i].w < -r) return false;
    return true;
}

bool Camera::Project(const Vec3& p, float w, float h, Vec2& out) const {
    Vec4 c = viewProj.Transform(Vec4(p, 1));
    if (c.w <= 0.05f) return false;
    out = Vec2((c.x / c.w * 0.5f + 0.5f) * w, (0.5f - c.y / c.w * 0.5f) * h);
    return true;
}

// ------------------------------------------------------------------ init
static D3D12_INPUT_ELEMENT_DESC IE(const char* sem, UINT idx, DXGI_FORMAT f, UINT slot, UINT off, bool inst) {
    D3D12_INPUT_ELEMENT_DESC e{};
    e.SemanticName = sem; e.SemanticIndex = idx; e.Format = f; e.InputSlot = slot; e.AlignedByteOffset = off;
    e.InputSlotClass = inst ? D3D12_INPUT_CLASSIFICATION_PER_INSTANCE_DATA : D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA;
    e.InstanceDataStepRate = inst ? 1 : 0;
    return e;
}

// Photoscanned material arrays written by tools/convert_textures.py (data/buildings.tex next to the exe).
// Without the file the building shader falls back to its procedural materials (lightInfo.y = 0).
void Renderer::LoadMaterialTextures() {
    u32 white = 0xFFFFFFFFu, flat = 0xFFFF8080u;   // RGBA8: flat normal (0.5,0.5), rough 1
    whiteTex = g_gfx.CreateTexture2D(1, 1, DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, &white, 4, 4);
    flatNrmTex = g_gfx.CreateTexture2D(1, 1, DXGI_FORMAT_R8G8B8A8_UNORM, &flat, 4, 4);
    g_gfx.tableTail[2] = whiteTex.srv; g_gfx.tableTail[3] = flatNrmTex.srv;
    std::vector<u8> file;
    const char* paths[] = {"data/buildings.tex", "../data/buildings.tex"};
    for (const char* path : paths) {
        FILE* f = fopen(path, "rb");
        if (!f) continue;
        fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
        file.resize(n > 0 ? (size_t)n : 0);
        if (n <= 0 || fread(file.data(), 1, file.size(), f) != file.size()) file.clear();
        fclose(f);
        if (!file.empty()) { LogWrite("materials: %s (%.1f MB)", path, file.size() / 1048576.0); break; }
    }
    struct Hdr { char magic[4]; u32 version, layers, size, mips; } h{};
    if (file.size() < sizeof h) { LogWrite("materials: data/buildings.tex not found, using procedural buildings"); goto fallback; }
    memcpy(&h, file.data(), sizeof h);
    {
        size_t per = 0;
        for (u32 m = 0; m < h.mips; m++) { size_t d = std::max(1u, h.size >> m); per += d * d * 4; }
        if (memcmp(h.magic, "SRTA", 4) != 0 || h.version != 1 || h.layers < 2 || h.mips == 0 || h.mips > 16 ||
            file.size() < sizeof h + per * h.layers * 2) { LogWrite("materials: bad buildings.tex header"); goto fallback; }
        const u8* a = file.data() + sizeof h;
        matTexA = g_gfx.CreateTexture2D(h.size, h.size, DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, a, h.size * 4, 4, h.mips, h.layers);
        matTexB = g_gfx.CreateTexture2D(h.size, h.size, DXGI_FORMAT_R8G8B8A8_UNORM, a + per * h.layers, h.size * 4, 4, h.mips, h.layers);
        g_gfx.tableTail[0] = matTexA.srv; g_gfx.tableTail[1] = matTexB.srv;
        LogWrite("materials: %u layers %upx", h.layers, h.size);
        return;
    }
fallback:
    {   // 2-layer 1x1 arrays so t9/t10 still hold array views
        u32 two[2] = {white, white}, twoN[2] = {flat, flat};
        Texture fa = g_gfx.CreateTexture2D(1, 1, DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, two, 4, 4, 1, 2);
        Texture fb = g_gfx.CreateTexture2D(1, 1, DXGI_FORMAT_R8G8B8A8_UNORM, twoN, 4, 4, 1, 2);
        g_gfx.tableTail[0] = fa.srv; g_gfx.tableTail[1] = fb.srv;
    }
}

// ---- tiling 3D cloud noise (64^3): r = Perlin-Worley, g/b/a = Worley fbm at 4, 8, 16 cells per tile
namespace {
struct CloudNoiseGen {
    static constexpr int N = 64;
    u32 seed = 1337;
    float Hash(int x, int y, int z, int c) {
        u32 h = (u32)x * 73856093u ^ (u32)y * 19349663u ^ (u32)z * 83492791u ^ (u32)c * 2654435761u ^ seed;
        h ^= h >> 13; h *= 0x5bd1e995u; h ^= h >> 15;
        return (h & 0xFFFFFF) / 16777216.0f;
    }
    float Worley(float x, float y, float z, int cells) {   // x,y,z in 0..1, periodic
        float px = x * cells, py = y * cells, pz = z * cells;
        int cx = (int)floorf(px), cy = (int)floorf(py), cz = (int)floorf(pz);
        float best = 9;
        for (int dz = -1; dz <= 1; dz++) for (int dy = -1; dy <= 1; dy++) for (int dx = -1; dx <= 1; dx++) {
            int ix = cx + dx, iy = cy + dy, iz = cz + dz;
            int wx = ((ix % cells) + cells) % cells, wy = ((iy % cells) + cells) % cells, wz = ((iz % cells) + cells) % cells;
            float fx = ix + Hash(wx, wy, wz, cells) - px, fy = iy + Hash(wx, wy, wz, cells + 101) - py, fz = iz + Hash(wx, wy, wz, cells + 211) - pz;
            best = std::min(best, fx * fx + fy * fy + fz * fz);
        }
        return 1.0f - std::min(1.0f, sqrtf(best));   // inverted: 1 at feature points
    }
    float Grad(int x, int y, int z, int period, float fx, float fy, float fz) {
        x = ((x % period) + period) % period; y = ((y % period) + period) % period; z = ((z % period) + period) % period;
        float a = Hash(x, y, z, 7) * 6.2831853f, b = Hash(x, y, z, 9) * 2 - 1;
        float r = sqrtf(1 - b * b);
        return (cosf(a) * r) * fx + (sinf(a) * r) * fy + b * fz;
    }
    float Perlin(float x, float y, float z, int period) {
        float px = x * period, py = y * period, pz = z * period;
        int ix = (int)floorf(px), iy = (int)floorf(py), iz = (int)floorf(pz);
        float fx = px - ix, fy = py - iy, fz = pz - iz;
        auto fade = [](float t) { return t * t * t * (t * (t * 6 - 15) + 10); };
        float u = fade(fx), v = fade(fy), w = fade(fz);
        float r[2][2][2];
        for (int k = 0; k < 2; k++) for (int j = 0; j < 2; j++) for (int i = 0; i < 2; i++)
            r[k][j][i] = Grad(ix + i, iy + j, iz + k, period, fx - i, fy - j, fz - k);
        auto L = [](float a, float b, float t) { return a + (b - a) * t; };
        return L(L(L(r[0][0][0], r[0][0][1], u), L(r[0][1][0], r[0][1][1], u), v), L(L(r[1][0][0], r[1][0][1], u), L(r[1][1][0], r[1][1][1], u), v), w);
    }
};
}

void Renderer::BuildCloudNoise() {
    CloudNoiseGen G;
    const int N = CloudNoiseGen::N;
    std::vector<u8> px((size_t)N * N * N * 4);
    for (int z = 0; z < N; z++) for (int y = 0; y < N; y++) for (int x = 0; x < N; x++) {
        float fx = (x + 0.5f) / N, fy = (y + 0.5f) / N, fz = (z + 0.5f) / N;
        float pf = 0, amp = 1, norm = 0;
        for (int o = 0; o < 4; o++) { pf += G.Perlin(fx, fy, fz, 4 << o) * amp; norm += amp; amp *= 0.5f; }
        pf = Clamp(pf / norm * 0.9f + 0.5f, 0.0f, 1.0f);
        float w1 = G.Worley(fx, fy, fz, 4), w2 = G.Worley(fx, fy, fz, 8), w3 = G.Worley(fx, fy, fz, 16);
        float wf = w1 * 0.625f + w2 * 0.25f + w3 * 0.125f;
        float pw = Clamp((pf - (1 - wf)) / (1 - (1 - wf) + 1e-4f), 0.0f, 1.0f);   // Perlin remapped by Worley
        pw = Clamp(pw * 0.6f + wf * 0.4f, 0.0f, 1.0f);
        float w4 = G.Worley(fx, fy, fz, 32);
        u8* o = &px[(((size_t)z * N + y) * N + x) * 4];
        o[0] = (u8)(pw * 255 + 0.5f);
        o[1] = (u8)(w2 * 255 + 0.5f); o[2] = (u8)(w3 * 255 + 0.5f); o[3] = (u8)(w4 * 255 + 0.5f);
    }
    cloudNoise = g_gfx.CreateTexture3D(N, N, N, DXGI_FORMAT_R8G8B8A8_UNORM, px.data(), 4);
    g_gfx.tableTail[5] = cloudNoise.srv;
}

void Renderer::Init() {
#ifndef __EMSCRIPTEN__
    // Root signature: b0 frame CBV, b1 draw CBV, table t1..t8, static samplers.
    D3D12_DESCRIPTOR_RANGE range{};
    range.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV; range.NumDescriptors = Gfx::kTableSize; range.BaseShaderRegister = 1;
    range.OffsetInDescriptorsFromTableStart = 0;
    D3D12_ROOT_PARAMETER rp[4]{};
    rp[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV; rp[0].Descriptor.ShaderRegister = 0; rp[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
    rp[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV; rp[1].Descriptor.ShaderRegister = 1; rp[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
    rp[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE; rp[2].DescriptorTable.NumDescriptorRanges = 1;
    rp[2].DescriptorTable.pDescriptorRanges = &range; rp[2].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
    rp[3].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV; rp[3].Descriptor.ShaderRegister = 2; rp[3].ShaderVisibility = D3D12_SHADER_VISIBILITY_VERTEX;  // bone palette
    D3D12_STATIC_SAMPLER_DESC ss[4]{};
    for (int i = 0; i < 4; i++) {
        ss[i].ShaderRegister = i; ss[i].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL; ss[i].MaxLOD = D3D12_FLOAT32_MAX;
        ss[i].MaxAnisotropy = 1; ss[i].ComparisonFunc = D3D12_COMPARISON_FUNC_NEVER;
    }
    ss[0].Filter = D3D12_FILTER_ANISOTROPIC; ss[0].MaxAnisotropy = 8; ss[0].AddressU = ss[0].AddressV = ss[0].AddressW = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
    ss[1].Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR; ss[1].AddressU = ss[1].AddressV = ss[1].AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
    ss[2].Filter = D3D12_FILTER_COMPARISON_MIN_MAG_LINEAR_MIP_POINT; ss[2].AddressU = ss[2].AddressV = ss[2].AddressW = D3D12_TEXTURE_ADDRESS_MODE_BORDER;
    ss[2].ComparisonFunc = D3D12_COMPARISON_FUNC_LESS_EQUAL; ss[2].BorderColor = D3D12_STATIC_BORDER_COLOR_OPAQUE_WHITE;
    ss[3].Filter = D3D12_FILTER_MIN_MAG_MIP_POINT; ss[3].AddressU = ss[3].AddressV = ss[3].AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
    D3D12_ROOT_SIGNATURE_DESC rsd{};
    rsd.NumParameters = 4; rsd.pParameters = rp; rsd.NumStaticSamplers = 4; rsd.pStaticSamplers = ss;
    rsd.Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;
    ID3DBlob *blob = nullptr, *err = nullptr;
    if (FAILED(D3D12SerializeRootSignature(&rsd, D3D_ROOT_SIGNATURE_VERSION_1, &blob, &err)))
        Fatal("Root signature: %s", err ? (char*)err->GetBufferPointer() : "?");
    HRCHECK(g_gfx.dev->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(), IID_PPV_ARGS(&rootSig)));
    blob->Release();
#endif

    BuildPipelines();

    // --- noise texture (tileable value noise; rgba = different frequencies)
    {
        const int N = 256;
        std::vector<u32> px(N * N);
        auto tileNoise = [](float x, float y, int period, u32 seed) {
            int xi = (int)floorf(x), yi = (int)floorf(y);
            float fx = x - xi, fy = y - yi;
            float u = fx * fx * (3 - 2 * fx), v = fy * fy * (3 - 2 * fy);
            auto h = [&](int a, int b) { return Hash2(((a % period) + period) % period, ((b % period) + period) % period, seed); };
            return Lerp(Lerp(h(xi, yi), h(xi + 1, yi), u), Lerp(h(xi, yi + 1), h(xi + 1, yi + 1), u), v);
        };
        auto fbm = [&](float x, float y, int base, u32 seed, int oct) {
            float s = 0, a = 0.5f, n = 0; int p = base;
            for (int o = 0; o < oct; o++) { s += tileNoise(x * p / N, y * p / N, p, seed + o) * a; n += a; a *= 0.5f; p *= 2; }
            return s / n;
        };
        for (int y = 0; y < N; y++)
            for (int x = 0; x < N; x++) {
                float r = fbm((float)x, (float)y, 8, 11, 5);
                float g = fbm((float)x, (float)y, 16, 37, 4);
                float b = 1 - fabsf(fbm((float)x, (float)y, 12, 71, 4) * 2 - 1);
                float a = Hash2(x, y, 99);
                auto q = [](float v) { return (u32)(Saturate(v) * 255); };
                // stretch contrast a little
                r = Saturate((r - 0.5f) * 1.6f + 0.5f); g = Saturate((g - 0.5f) * 1.6f + 0.5f);
                px[y * N + x] = q(r) | (q(g) << 8) | (q(b) << 16) | (q(a) << 24);
            }
        // box-filtered mip chain (wrapping), so distant noise detail averages instead of shimmering
        std::vector<u32> chain(px.begin(), px.begin() + N * N);
        int levels = 1;
        {
            std::vector<u32> cur(px.begin(), px.begin() + N * N);
            int n = N;
            while (n > 1) {
                int h = n / 2;
                std::vector<u32> nx(h * h);
                for (int y = 0; y < h; y++)
                    for (int x = 0; x < h; x++) {
                        u32 acc[4] = {0, 0, 0, 0};
                        for (int k = 0; k < 4; k++) {
                            u32 c = cur[(y * 2 + (k >> 1)) * n + x * 2 + (k & 1)];
                            for (int ch = 0; ch < 4; ch++) acc[ch] += (c >> (ch * 8)) & 255;
                        }
                        nx[y * h + x] = ((acc[0] + 2) / 4) | (((acc[1] + 2) / 4) << 8) | (((acc[2] + 2) / 4) << 16) | (((acc[3] + 2) / 4) << 24);
                    }
                chain.insert(chain.end(), nx.begin(), nx.end());
                cur.swap(nx); n = h; levels++;
            }
        }
        noiseTex = g_gfx.CreateTexture2D(N, N, DXGI_FORMAT_R8G8B8A8_UNORM, chain.data(), N * 4, 4, levels);
        BuildCloudNoise();
    }

    LoadMaterialTextures();
    BuildFoliageTexture();

    // --- terrain patch grid (33x33) with skirts
    {
        const int G = 32;
        std::vector<Vertex> vs; std::vector<u32> is;
        auto vert = [&](float x, float z, float skirt) { vs.push_back({Vec3(x, skirt, z), Vec3(0, 1, 0), 0xFFFFFFFF}); return (u32)vs.size() - 1; };
        for (int z = 0; z <= G; z++)
            for (int x = 0; x <= G; x++) vert((float)x / G, (float)z / G, 0);
        auto at = [&](int x, int z) { return (u32)(z * (G + 1) + x); };
        for (int z = 0; z < G; z++)
            for (int x = 0; x < G; x++) {
                u32 bl = at(x, z), br = at(x + 1, z), tl = at(x, z + 1), tr = at(x + 1, z + 1);
                is.insert(is.end(), {bl, tl, tr, bl, tr, br});
            }
        // skirts: duplicate each edge vertex lowered; double-sided strips
        auto skirtEdge = [&](int x0, int z0, int dx, int dz) {
            for (int i = 0; i < G; i++) {
                int ax = x0 + dx * i, az = z0 + dz * i, bx = ax + dx, bz = az + dz;
                u32 a = at(ax, az), b = at(bx, bz);
                u32 a2 = vert((float)ax / G, (float)az / G, 1), b2 = vert((float)bx / G, (float)bz / G, 1);
                is.insert(is.end(), {a, b, b2, a, b2, a2, a, b2, b, a, a2, b2});
            }
        };
        skirtEdge(0, 0, 1, 0); skirtEdge(0, G, 1, 0); skirtEdge(0, 0, 0, 1); skirtEdge(G, 0, 0, 1);
        patchVB = g_gfx.CreateStaticBuffer(vs.data(), (u32)(vs.size() * sizeof(Vertex)));
        patchIB = g_gfx.CreateStaticBuffer(is.data(), (u32)(is.size() * 4));
        patchIndexCount = (u32)is.size();
    }

    // --- grass clump and flower meshes.  Vertex alpha = height along the blade (0 base .. 1 tip);
    // colour r = per-blade random phase, g = stiffness, b = blade index / 16 (for distance thinning).
    auto buildGrass = [&](bool flower, GpuBuffer& vb, GpuBuffer& ib, u32& count) {
        Rng rng(flower ? 77 : 33);
        std::vector<Vertex> vs; std::vector<u32> is;
        int blades = flower ? 3 : 11;
        for (int b = 0; b < blades; b++) {
            float ang = rng.Range(0, TAU), r = rng.Range(0.0f, 0.24f) * (b < 3 ? 0.4f : 1.0f);
            Vec3 base(cosf(ang) * r, 0, sinf(ang) * r);
            float h = flower ? rng.Range(0.70f, 0.76f) : rng.Range(0.3f, 0.9f) * (b < 3 ? 1.1f : 1.0f);
            float w = flower ? 0.016f : rng.Range(0.014f, 0.026f);
            float face = rng.Range(0, TAU);
            Vec3 side(cosf(face) * w, 0, sinf(face) * w);
            // blades arc outward from the clump centre, some droop at the tip
            Vec3 out = r > 0.02f ? Normalize(base) : Vec3(cosf(face + 1.3f), 0, sinf(face + 1.3f));
            Vec3 lean = out * rng.Range(0.06f, 0.26f) * h + Vec3(rng.Range(-0.05f, 0.05f), 0, rng.Range(-0.05f, 0.05f));
            float droop = flower ? 0.0f : rng.Range(0.0f, 0.18f);
            Vec3 bc(rng.Range(0.0f, 1.0f), rng.Range(0.0f, 1.0f), (b + 0.5f) / 16.0f);
            const int S = 3;
            u32 start = (u32)vs.size();
            for (int s = 0; s <= S; s++) {
                float t = (float)s / S;
                Vec3 c = base + lean * (t * t) + Vec3(0, h * t - droop * h * t * t * t, 0);
                float ww = s == S ? 0.08f : (1 - t * 0.6f);
                Vec3 n = Normalize(Cross(side, Vec3(0, 1, 0)) + out * 0.3f);
                vs.push_back({c - side * ww, n, PackColor(bc, t)});
                vs.push_back({c + side * ww, n, PackColor(bc, t)});
            }
            for (int s = 0; s < S; s++) {
                u32 a = start + s * 2, bb = a + 1, c = a + 2, d = a + 3;
                is.insert(is.end(), {a, c, d, a, d, bb});
            }
            if (flower) {
                // little blossom: a star of petals facing up and tilted toward the light, plus a small
                // upright petal pair so it still reads from the side (y >= 0.7 => coloured)
                Vec3 top = base + lean + Vec3(0, std::max(h, 0.7f) + 0.02f, 0);
                float tilt = rng.Range(-0.35f, 0.35f);
                Vec3 nUp = Normalize(Vec3(sinf(tilt) * cosf(face), 1, sinf(tilt) * sinf(face)));
                Vec3 tA = Normalize(Cross(nUp, Vec3(0, 0, 1))), tB = Cross(nUp, tA);
                u32 c0 = (u32)vs.size();
                vs.push_back({top + nUp * 0.012f, nUp, PackColor(bc, 1)});
                const int P = 5;
                float pr = rng.Range(0.032f, 0.05f);
                for (int k = 0; k < P * 2; k++) {
                    float a = face + k * PI / P;
                    float rr = (k & 1) ? pr * 0.35f : pr;
                    vs.push_back({top + (tA * cosf(a) + tB * sinf(a)) * rr, nUp, PackColor(bc, 1)});
                }
                for (int k = 0; k < P * 2; k++) {
                    u32 a = c0 + 1 + k, b2 = c0 + 1 + (k + 1) % (P * 2);
                    is.insert(is.end(), {c0, a, b2, c0, b2, a});
                }
                for (int q = 0; q < 2; q++) {
                    float fa = face + q * PI * 0.5f;
                    Vec3 sd(cosf(fa) * pr * 0.7f, 0, sinf(fa) * pr * 0.7f);
                    u32 s0 = (u32)vs.size();
                    Vec3 n = Normalize(Cross(sd, Vec3(0, 1, 0)));
                    vs.push_back({top + Vec3(0, -0.015f, 0), n, PackColor(bc, 1)});
                    vs.push_back({top + sd + Vec3(0, 0.012f, 0), n, PackColor(bc, 1)});
                    vs.push_back({top + Vec3(0, 0.03f, 0), n, PackColor(bc, 1)});
                    vs.push_back({top - sd + Vec3(0, 0.012f, 0), n, PackColor(bc, 1)});
                    is.insert(is.end(), {s0, s0 + 1, s0 + 2, s0, s0 + 2, s0 + 3, s0, s0 + 2, s0 + 1, s0, s0 + 3, s0 + 2});
                }
            }
        }
        vb = g_gfx.CreateStaticBuffer(vs.data(), (u32)(vs.size() * sizeof(Vertex)));
        ib = g_gfx.CreateStaticBuffer(is.data(), (u32)(is.size() * 4));
        count = (u32)is.size();
    };
    buildGrass(false, grassVB, grassIB, grassIndexCount);
    buildGrass(true, flowerVB, flowerIB, flowerIndexCount);

    // --- water grid: concentric-ish rings around the camera (pos.xz offsets)
    {
        std::vector<Vertex> vs; std::vector<u32> is;
        const int G = 48;
        for (int z = 0; z <= G; z++)
            for (int x = 0; x <= G; x++) {
                float u = (float)x / G * 2 - 1, v = (float)z / G * 2 - 1;
                // denser near the centre
                float su = Sign(u) * u * u, sv = Sign(v) * v * v;
                vs.push_back({Vec3(su * 7000.0f, 0, sv * 7000.0f), Vec3(0, 1, 0), 0xFFFFFFFF});
            }
        for (int z = 0; z < G; z++)
            for (int x = 0; x < G; x++) {
                u32 bl = z * (G + 1) + x, br = bl + 1, tl = bl + G + 1, tr = tl + 1;
                is.insert(is.end(), {bl, tl, tr, bl, tr, br});
            }
        waterVB = g_gfx.CreateStaticBuffer(vs.data(), (u32)(vs.size() * sizeof(Vertex)));
        waterIB = g_gfx.CreateStaticBuffer(is.data(), (u32)(is.size() * 4));
        waterIndexCount = (u32)is.size();
    }

    CreateTargets();
}

void Renderer::BuildPipelines() {
    auto src = [](const char* body) { return std::string(kShader_common) + "\n" + body; };
    std::string sky = src(kShader_sky), terr = src(kShader_terrain), mesh = src(kShader_mesh), grass = src(kShader_grass);
    std::string skin = src(kShader_skin);
    std::string water = src(kShader_water), part = src(kShader_particles), post = src(kShader_post), ui = src(kShader_ui);
    std::string clouds = src(kShader_clouds);
    Gfx& g = g_gfx;
    ID3DBlob* fsVS = g.Compile(sky.c_str(), "sky", "FullscreenVS", "vs_5_0");
    ID3DBlob* skyLutPS = g.Compile(sky.c_str(), "sky", "SkyLutPS", "ps_5_0");
    ID3DBlob* skyPS = g.Compile(sky.c_str(), "sky", "SkyPS", "ps_5_0");
    ID3DBlob* terrVS = g.Compile(terr.c_str(), "terrain", "TerrainVS", "vs_5_0");
    ID3DBlob* terrSVS = g.Compile(terr.c_str(), "terrain", "TerrainShadowVS", "vs_5_0");
    ID3DBlob* terrPS = g.Compile(terr.c_str(), "terrain", "TerrainPS", "ps_5_0");
    ID3DBlob* meshVS = g.Compile(mesh.c_str(), "mesh", "MeshVS", "vs_5_0");
    ID3DBlob* meshSVS = g.Compile(mesh.c_str(), "mesh", "MeshShadowVS", "vs_5_0");
    ID3DBlob* meshSPS = g.Compile(mesh.c_str(), "mesh", "MeshShadowPS", "ps_5_0");
    ID3DBlob* meshPS = g.Compile(mesh.c_str(), "mesh", "MeshPS", "ps_5_0");
    ID3DBlob* skinVS = g.Compile(skin.c_str(), "skin", "SkinVS", "vs_5_0");
    ID3DBlob* skinPS = g.Compile(skin.c_str(), "skin", "SkinPS", "ps_5_0");
    ID3DBlob* skinSVS = g.Compile(skin.c_str(), "skin", "SkinShadowVS", "vs_5_0");
    ID3DBlob* skinSPS = g.Compile(skin.c_str(), "skin", "SkinShadowPS", "ps_5_0");
    ID3DBlob* grassVS = g.Compile(grass.c_str(), "grass", "GrassVS", "vs_5_0");
    ID3DBlob* grassPS = g.Compile(grass.c_str(), "grass", "GrassPS", "ps_5_0");
    ID3DBlob* waterVS = g.Compile(water.c_str(), "water", "WaterVS", "vs_5_0");
    ID3DBlob* waterPS = g.Compile(water.c_str(), "water", "WaterPS", "ps_5_0");
    ID3DBlob* partVS = g.Compile(part.c_str(), "particles", "ParticleVS", "vs_5_0");
    ID3DBlob* partPS = g.Compile(part.c_str(), "particles", "ParticlePS", "ps_5_0");
    ID3DBlob* bloomDownPS = g.Compile(post.c_str(), "post", "BloomDownPS", "ps_5_0");
    ID3DBlob* bloomUpPS = g.Compile(post.c_str(), "post", "BloomUpPS", "ps_5_0");
    ID3DBlob* godPS = g.Compile(post.c_str(), "post", "GodRaysPS", "ps_5_0");
    ID3DBlob* cloudPS = g.Compile(clouds.c_str(), "clouds", "CloudsPS", "ps_5_0");
    ID3DBlob* cloudCompPS = g.Compile(clouds.c_str(), "clouds", "CloudCompositePS", "ps_5_0");
    ID3DBlob* cloudResPS = g.Compile(clouds.c_str(), "clouds", "CloudResolvePS", "ps_5_0");
    ID3DBlob* compPS = g.Compile(post.c_str(), "post", "CompositePS", "ps_5_0");
    ID3DBlob* taaPS = g.Compile(post.c_str(), "post", "TaaPS", "ps_5_0");
    ID3DBlob* aoPS = g.Compile(post.c_str(), "post", "AoPS", "ps_5_0");
    ID3DBlob* aoApplyPS = g.Compile(post.c_str(), "post", "AoApplyPS", "ps_5_0");
    ID3DBlob* fxaaPS = g.Compile(post.c_str(), "post", "FxaaPS", "ps_5_0");
    ID3DBlob* copyPS = g.Compile(post.c_str(), "post", "CopyPS", "ps_5_0");
    ID3DBlob* uiVS = g.Compile(ui.c_str(), "ui", "UiVS", "vs_5_0");
    ID3DBlob* uiPS = g.Compile(ui.c_str(), "ui", "UiPS", "ps_5_0");

    const DXGI_FORMAT HDR = DXGI_FORMAT_R16G16B16A16_FLOAT, D = DXGI_FORMAT_D32_FLOAT, LDR = DXGI_FORMAT_R8G8B8A8_UNORM;
    D3D12_INPUT_ELEMENT_DESC meshIL[] = {
        IE("POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, false), IE("NORMAL", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 12, false),
        IE("COLOR", 0, DXGI_FORMAT_R8G8B8A8_UNORM, 0, 24, false),
        IE("INST", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 0, true), IE("INST", 1, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 16, true),
        IE("INST", 2, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 32, true), IE("INST", 3, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 48, true),
        IE("INST", 4, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 64, true)};
    D3D12_INPUT_ELEMENT_DESC terrIL[] = {
        IE("POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, false), IE("NORMAL", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 12, false),
        IE("COLOR", 0, DXGI_FORMAT_R8G8B8A8_UNORM, 0, 24, false), IE("PATCH", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 0, true)};
    D3D12_INPUT_ELEMENT_DESC vertIL[] = {
        IE("POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, false), IE("NORMAL", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 12, false),
        IE("COLOR", 0, DXGI_FORMAT_R8G8B8A8_UNORM, 0, 24, false)};
    D3D12_INPUT_ELEMENT_DESC partIL[] = {
        IE("PART", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 0, true), IE("PART", 1, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 16, true),
        IE("PART", 2, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 32, true), IE("PART", 3, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 48, true)};
    D3D12_INPUT_ELEMENT_DESC uiIL[] = {
        IE("POSITION", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 0, false), IE("TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 8, false),
        IE("COLOR", 0, DXGI_FORMAT_R8G8B8A8_UNORM, 0, 16, false), IE("TEXCOORD", 1, DXGI_FORMAT_R32_FLOAT, 0, 20, false)};

    auto fs = [&](ID3DBlob* ps, DXGI_FORMAT fmt, PipelineDesc::Blend blend) {
        PipelineDesc d; d.vs = fsVS; d.ps = ps; d.rtFormats[0] = fmt; d.cull = D3D12_CULL_MODE_NONE; d.depthTest = false; d.depthWrite = false; d.blend = blend;
        return g.CreatePipeline(d, rootSig);
    };
    psoSkyLut = fs(skyLutPS, HDR, PipelineDesc::Opaque);
    {
        PipelineDesc d; d.vs = fsVS; d.ps = skyPS; d.rtFormats[0] = HDR; d.dsFormat = D; d.cull = D3D12_CULL_MODE_NONE; d.depthTest = false; d.depthWrite = false;
        psoSky = g.CreatePipeline(d, rootSig);
        psoSkyRefl = psoSky;
    }
    {
        PipelineDesc d; d.vs = terrVS; d.ps = terrPS; d.layout = terrIL; d.layoutCount = 4; d.rtFormats[0] = HDR; d.dsFormat = D;
        d.cull = D3D12_CULL_MODE_BACK;
        psoTerrain = g.CreatePipeline(d, rootSig);
        d.cull = D3D12_CULL_MODE_FRONT;
        psoTerrainRefl = g.CreatePipeline(d, rootSig);
        PipelineDesc s; s.vs = terrSVS; s.ps = nullptr; s.layout = terrIL; s.layoutCount = 4; s.numRT = 0; s.rtFormats[0] = DXGI_FORMAT_UNKNOWN;
        s.dsFormat = D; s.cull = D3D12_CULL_MODE_NONE; s.depthBias = 2000; s.slopeBias = 2.5f;
        psoTerrainShadow = g.CreatePipeline(s, rootSig);
    }
    {
        PipelineDesc d; d.vs = meshVS; d.ps = meshPS; d.layout = meshIL; d.layoutCount = 8; d.rtFormats[0] = HDR; d.dsFormat = D;
        d.cull = D3D12_CULL_MODE_BACK;
        psoMesh = g.CreatePipeline(d, rootSig);
        d.cull = D3D12_CULL_MODE_FRONT;
        psoMeshRefl = g.CreatePipeline(d, rootSig);
        PipelineDesc s; s.vs = meshSVS; s.ps = meshSPS; s.layout = meshIL; s.layoutCount = 8; s.numRT = 0; s.rtFormats[0] = DXGI_FORMAT_UNKNOWN;
        s.dsFormat = D; s.cull = D3D12_CULL_MODE_NONE; s.depthBias = 1500; s.slopeBias = 2.0f;
        psoMeshShadow = g.CreatePipeline(s, rootSig);
    }
    {
        D3D12_INPUT_ELEMENT_DESC skinIL[] = {
            IE("POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, false), IE("NORMAL", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 12, false),
            IE("TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 24, false), IE("TANGENT", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 32, false),
            IE("BLENDINDICES", 0, DXGI_FORMAT_R8G8B8A8_UINT, 0, 48, false), IE("BLENDWEIGHT", 0, DXGI_FORMAT_R8G8B8A8_UNORM, 0, 52, false),
            IE("TEXCOORD", 1, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 0, true), IE("TEXCOORD", 2, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 16, true),
            IE("TEXCOORD", 3, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 32, true)};
        PipelineDesc d; d.vs = skinVS; d.ps = skinPS; d.layout = skinIL; d.layoutCount = 9; d.rtFormats[0] = HDR; d.dsFormat = D;
        d.cull = D3D12_CULL_MODE_BACK;  psoSkin = g.CreatePipeline(d, rootSig);
        d.cull = D3D12_CULL_MODE_NONE;  psoSkin2 = g.CreatePipeline(d, rootSig);
        d.cull = D3D12_CULL_MODE_FRONT; psoSkinRefl = g.CreatePipeline(d, rootSig);
        d.cull = D3D12_CULL_MODE_NONE;  psoSkinRefl2 = psoSkin2;
        PipelineDesc s; s.vs = skinSVS; s.ps = skinSPS; s.layout = skinIL; s.layoutCount = 9; s.numRT = 0; s.rtFormats[0] = DXGI_FORMAT_UNKNOWN;
        s.dsFormat = D; s.cull = D3D12_CULL_MODE_NONE; s.depthBias = 1500; s.slopeBias = 2.0f;
        psoSkinShadow = g.CreatePipeline(s, rootSig);
    }
    {
        PipelineDesc d; d.vs = grassVS; d.ps = grassPS; d.layout = vertIL; d.layoutCount = 3; d.rtFormats[0] = HDR; d.dsFormat = D;
        d.cull = D3D12_CULL_MODE_NONE;
        psoGrass = g.CreatePipeline(d, rootSig);
    }
    {
        PipelineDesc d; d.vs = waterVS; d.ps = waterPS; d.layout = vertIL; d.layoutCount = 3; d.rtFormats[0] = HDR; d.dsFormat = D;
        d.cull = D3D12_CULL_MODE_NONE; d.blend = PipelineDesc::Alpha; d.depthWrite = false;
        psoWater = g.CreatePipeline(d, rootSig);
    }
    {
        PipelineDesc d; d.vs = partVS; d.ps = partPS; d.layout = partIL; d.layoutCount = 4; d.rtFormats[0] = HDR; d.dsFormat = D;
        d.cull = D3D12_CULL_MODE_NONE; d.depthWrite = false; d.blend = PipelineDesc::Additive;
        psoPartAdd = g.CreatePipeline(d, rootSig);
        d.blend = PipelineDesc::Alpha;
        psoPartAlpha = g.CreatePipeline(d, rootSig);
    }
    psoBloomDown = fs(bloomDownPS, HDR, PipelineDesc::Opaque);
    psoBloomUp = fs(bloomUpPS, HDR, PipelineDesc::Additive);
    psoGodRays = fs(godPS, HDR, PipelineDesc::Opaque);
    {
        PipelineDesc d; d.vs = fsVS; d.ps = cloudPS; d.numRT = 2; d.rtFormats[0] = HDR; d.rtFormats[1] = DXGI_FORMAT_R16G16_FLOAT;
        d.cull = D3D12_CULL_MODE_NONE; d.depthTest = false; d.depthWrite = false;
        psoClouds = g.CreatePipeline(d, rootSig);
    }
    psoCloudComp = fs(cloudCompPS, HDR, PipelineDesc::Premultiplied);
    psoCloudResolve = fs(cloudResPS, HDR, PipelineDesc::Opaque);
    psoTaa = fs(taaPS, HDR, PipelineDesc::Opaque);
    psoAo = fs(aoPS, DXGI_FORMAT_R16G16_FLOAT, PipelineDesc::Opaque);
    psoAoApply = fs(aoApplyPS, HDR, PipelineDesc::Premultiplied);
    psoComposite = fs(compPS, LDR, PipelineDesc::Opaque);
    psoFxaa = fs(fxaaPS, g.backFormat, PipelineDesc::Opaque);
    psoCopy = fs(copyPS, g.backFormat, PipelineDesc::Opaque);
    {
        PipelineDesc d; d.vs = uiVS; d.ps = uiPS; d.layout = uiIL; d.layoutCount = 4; d.rtFormats[0] = g.backFormat;
        d.cull = D3D12_CULL_MODE_NONE; d.depthTest = false; d.depthWrite = false; d.blend = PipelineDesc::Alpha;
        psoUi = g.CreatePipeline(d, rootSig);
    }
    ID3DBlob* all[] = {fsVS, skyLutPS, skyPS, terrVS, terrSVS, terrPS, meshVS, meshSVS, meshSPS, meshPS, grassVS, grassPS, waterVS, waterPS,
                       partVS, partPS, bloomDownPS, bloomUpPS, godPS, cloudPS, cloudCompPS, cloudResPS, taaPS, aoPS, aoApplyPS, compPS, fxaaPS, copyPS, uiVS, uiPS};
    for (auto* b : all) b->Release();
    LOG("Pipelines built");
}

void Renderer::CreateTargets() {
    Gfx& g = g_gfx;
    sceneW = std::max(64u, (u32)(g.width * settings.renderScale * dynScale));
    sceneH = std::max(64u, (u32)(g.height * settings.renderScale * dynScale));
    float black[4] = {0, 0, 0, 1};
    hdr = g.CreateRenderTarget(sceneW, sceneH, DXGI_FORMAT_R16G16B16A16_FLOAT, black);
    depth = g.CreateDepth(sceneW, sceneH, DXGI_FORMAT_D32_FLOAT, true);
    u32 rw = std::max(32u, sceneW / 2), rh = std::max(32u, sceneH / 2);
    reflColor = g.CreateRenderTarget(rw, rh, DXGI_FORMAT_R16G16B16A16_FLOAT, black);
    reflDepth = g.CreateDepth(rw, rh, DXGI_FORMAT_D32_FLOAT, false);
    skyLut = g.CreateRenderTarget(192, 108, DXGI_FORMAT_R16G16B16A16_FLOAT, black);
    ldr = g.CreateRenderTarget(g.width, g.height, DXGI_FORMAT_R8G8B8A8_UNORM, black);
    godRays = g.CreateRenderTarget(std::max(32u, sceneW / 2), std::max(32u, sceneH / 2), DXGI_FORMAT_R16G16B16A16_FLOAT, black);
    {
        float clr[4] = {0, 0, 0, 1};
        u32 cw = std::max(32u, (sceneW + 1) / 2), ch = std::max(32u, (sceneH + 1) / 2);
        for (int k = 0; k < 2; k++) {
            cloudA[k] = g.CreateRenderTarget(cw, ch, DXGI_FORMAT_R16G16B16A16_FLOAT, clr);
            cloudD[k] = g.CreateRenderTarget(cw, ch, DXGI_FORMAT_R16G16_FLOAT, black);
        }
        cloudRaw = g.CreateRenderTarget(cw, ch, DXGI_FORMAT_R16G16B16A16_FLOAT, clr);
        float one[4] = {1, 9000, 0, 0};
        aoRaw = g.CreateRenderTarget(cw, ch, DXGI_FORMAT_R16G16_FLOAT, one);
        for (int k = 0; k < 2; k++) taaHist[k] = g.CreateRenderTarget(g.width, g.height, DXGI_FORMAT_R16G16B16A16_FLOAT, black);
        taaValid = false;
        cloudHistory = false;
    }
    u32 bw = sceneW / 2, bh = sceneH / 2;
    bloomLevels = 0;
    for (int i = 0; i < 6 && bw >= 8 && bh >= 8; i++) {
        bloom[i] = g.CreateRenderTarget(bw, bh, DXGI_FORMAT_R16G16B16A16_FLOAT, black);
        bloomLevels++; bw /= 2; bh /= 2;
    }
    shadowSize = settings.shadowQuality >= 2 ? 2048 : 1024;
    shadowMap = g.CreateDepth(shadowSize * 3, shadowSize, DXGI_FORMAT_D32_FLOAT, true);
    LOG("Render targets: scene %ux%u, shadow %u", sceneW, sceneH, shadowSize);
}

void Renderer::DestroyTargets() {
    Gfx& g = g_gfx;
    g.Destroy(hdr); g.Destroy(depth); g.Destroy(reflColor); g.Destroy(reflDepth); g.Destroy(skyLut);
    g.Destroy(ldr); g.Destroy(godRays); g.Destroy(shadowMap);
    for (int k = 0; k < 2; k++) { g.Destroy(cloudA[k]); g.Destroy(cloudD[k]); }
    g.Destroy(cloudRaw); g.Destroy(aoRaw); g.Destroy(taaHist[0]); g.Destroy(taaHist[1]);
    for (int i = 0; i < bloomLevels; i++) g.Destroy(bloom[i]);
    bloomLevels = 0;
}

void Renderer::OnResize() {
    g_gfx.WaitIdle();
    DestroyTargets();
    g_gfx.WaitIdle();
    CreateTargets();
}

void Renderer::Shutdown() {
    g_gfx.WaitIdle();
    DestroyTargets();
    SafeRelease(shotReadback);
}

// ------------------------------------------------------------------ meshes
int Renderer::AddMesh(const MeshBuilder& mb, const char* name) {
    GpuMesh m;
    m.name = name;
    m.vbOffset = (u32)cpuVerts.size();
    m.ibOffset = (u32)cpuIdx.size();
    m.indexCount = (u32)mb.idx.size();
    m.radius = std::max(0.1f, mb.Radius());
    cpuVerts.insert(cpuVerts.end(), mb.v.begin(), mb.v.end());
    cpuIdx.insert(cpuIdx.end(), mb.idx.begin(), mb.idx.end());
    meshes.push_back(m);
    buckets.resize(meshes.size());
    return (int)meshes.size() - 1;
}

void Renderer::FinalizeMeshes() {
    g_gfx.WaitIdle();
    g_gfx.Destroy(vbAll); g_gfx.Destroy(ibAll);
    g_gfx.WaitIdle();
    if (cpuVerts.empty()) return;
    vbAll = g_gfx.CreateStaticBuffer(cpuVerts.data(), (u32)(cpuVerts.size() * sizeof(Vertex)));
    ibAll = g_gfx.CreateStaticBuffer(cpuIdx.data(), (u32)(cpuIdx.size() * 4));
    LOG("Meshes: %zu, %zu verts, %zu tris", meshes.size(), cpuVerts.size(), cpuIdx.size() / 3);
}

void Renderer::SetWorld(World* w) {
    world = w;
    heightTex = g_gfx.CreateTexture2D(kHeightRes, kHeightRes, DXGI_FORMAT_R32_FLOAT, w->height.data(), kHeightRes * 4, 4);
    biomeTex = g_gfx.CreateTexture2D(kBiomeRes, kBiomeRes, DXGI_FORMAT_R8G8B8A8_UNORM, w->biome.data(), kBiomeRes * 4, 4);
    if (!w->mapPixels.empty()) mapTex = g_gfx.CreateTexture2D(kMapRes, kMapRes, DXGI_FORMAT_R8G8B8A8_UNORM, w->mapPixels.data(), kMapRes * 4, 4);
}

// ------------------------------------------------------------------ frame submission
void Renderer::BeginFrame(const Camera& c, const Environment& e) {
    cam = c; env = e;
    for (auto& b : buckets) { b.all.clear(); b.casters.clear(); b.reflect.clear(); b.casterRadius.clear(); }
    lights.clear(); partAdd.clear(); partAlpha.clear(); uiVerts.clear();
    skinDraws.clear(); skinPalettes.clear();
    stats_instances = 0;
}

void Renderer::Draw(int mesh, const Mat4& w, const DrawOpts& o) {
    if (mesh < 0 || mesh >= (int)meshes.size()) return;
    InstanceData d;
    d.r0 = Vec4(w.m[0][0], w.m[1][0], w.m[2][0], w.m[3][0]);
    d.r1 = Vec4(w.m[0][1], w.m[1][1], w.m[2][1], w.m[3][1]);
    d.r2 = Vec4(w.m[0][2], w.m[1][2], w.m[2][2], w.m[3][2]);
    d.color = Vec4(o.tint, o.emissive);
    d.params = Vec4(o.wind, o.flash, o.fade, o.material);
    MeshBucket& b = buckets[mesh];
    b.all.push_back(d);
    if (o.shadow) {
        b.casters.push_back(d);
        float sx = Length(Vec3(w.m[0][0], w.m[0][1], w.m[0][2]));
        float sy = Length(Vec3(w.m[1][0], w.m[1][1], w.m[1][2]));
        b.casterRadius.push_back(meshes[mesh].radius * std::max(sx, sy));
    }
    if (o.reflect && settings.reflections) b.reflect.push_back(d);
    stats_instances++;
}

void Renderer::AddLight(const Vec3& pos, float radius, const Vec3& color, int zone) {
    lights.push_back(Vec4(pos, radius));
    lights.push_back(Vec4(color, (float)zone));
}

void Renderer::AddParticle(const ParticleGPU& p, bool additive) { (additive ? partAdd : partAlpha).push_back(p); }

void Renderer::UiQuad(float x, float y, float w, float h, float u0, float v0, float u1, float v1, u32 color, float mode) {
    UiVertex a{{x, y}, {u0, v0}, color, mode}, b{{x + w, y}, {u1, v0}, color, mode};
    UiVertex c{{x + w, y + h}, {u1, v1}, color, mode}, d{{x, y + h}, {u0, v1}, color, mode};
    uiVerts.insert(uiVerts.end(), {a, b, c, a, c, d});
}

void Renderer::UiQuadRotated(float cx, float cy, float w, float h, float ang, float u0, float v0, float u1, float v1, u32 color, float mode) {
    float c = cosf(ang), s = sinf(ang);
    auto P = [&](float x, float y) { return Vec2(cx + x * c - y * s, cy + x * s + y * c); };
    float hw = w * 0.5f, hh = h * 0.5f;
    UiVertex a{P(-hw, -hh), {u0, v0}, color, mode}, b{P(hw, -hh), {u1, v0}, color, mode};
    UiVertex cc{P(hw, hh), {u1, v1}, color, mode}, d{P(-hw, hh), {u0, v1}, color, mode};
    uiVerts.insert(uiVerts.end(), {a, b, cc, a, cc, d});
}

// ------------------------------------------------------------------ terrain quadtree
void Renderer::BuildTerrainPatches(const Vec3& eye, bool frustum, std::vector<Vec4>& out, float lodScale, float maxDist) {
    out.clear();
    if (!world) return;
    const float minSize = 48.0f;
    struct Node { float x, z, size; };
    Node stack[256]; int sp = 0;
    float half = kWorldSize * 0.5f;
    stack[sp++] = {-half, -half, kWorldSize};
    while (sp > 0) {
        Node n = stack[--sp];
        float cx = n.x + n.size * 0.5f, cz = n.z + n.size * 0.5f;
        // approximate height bounds from a few samples
        float hmin = 1e9f, hmax = -1e9f;
        for (int i = 0; i < 9; i++) {
            float h = world->Height(n.x + n.size * (i % 3) * 0.5f, n.z + n.size * (i / 3) * 0.5f);
            hmin = std::min(hmin, h); hmax = std::max(hmax, h);
        }
        hmin -= n.size * 0.08f + 10; hmax += n.size * 0.08f + 10;
        float dx = std::max(0.0f, fabsf(eye.x - cx) - n.size * 0.5f);
        float dz = std::max(0.0f, fabsf(eye.z - cz) - n.size * 0.5f);
        float dy = std::max(0.0f, std::max(hmin - eye.y, eye.y - hmax));
        float dist = sqrtf(dx * dx + dz * dz + dy * dy);
        if (dist > maxDist) continue;
        if (frustum) {
            Vec3 c(cx, (hmin + hmax) * 0.5f, cz);
            float r = sqrtf(n.size * n.size * 0.5f + (hmax - hmin) * (hmax - hmin) * 0.25f);
            if (!cam.SphereVisible(c, r)) continue;
        }
        if (n.size > minSize && dist < n.size * lodScale && sp + 4 <= 256) {
            float h2 = n.size * 0.5f;
            stack[sp++] = {n.x, n.z, h2}; stack[sp++] = {n.x + h2, n.z, h2};
            stack[sp++] = {n.x, n.z + h2, h2}; stack[sp++] = {n.x + h2, n.z + h2, h2};
        } else out.push_back(Vec4(n.x, n.z, n.size, 0));
    }
}

void Renderer::ComputeCascades() {
    float far2 = settings.shadowDistance;
    cascadeFar[0] = far2 * 0.075f; cascadeFar[1] = far2 * 0.28f; cascadeFar[2] = far2;
    float aspect = (float)sceneW / sceneH;
    float ty = tanf(cam.fov * 0.5f), tx = ty * aspect;
    Vec3 L = env.sunDir.y > 0.02f ? env.sunDir : (env.moonDir.y > 0 ? env.moonDir : Vec3(0, 1, 0));
    float nearD = 0;
    for (int i = 0; i < 3; i++) {
        float f = cascadeFar[i];
        float mid = (nearD + f) * 0.5f;
        Vec3 center = cam.pos + cam.fwd * mid;
        Vec3 farCorner = cam.pos + (cam.fwd + cam.right * tx + cam.up * ty) * f;
        Vec3 nearCorner = cam.pos + (cam.fwd + cam.right * tx + cam.up * ty) * nearD;
        float r = std::max(Distance(center, farCorner), Distance(center, nearCorner));
        r = ceilf(r * 1.05f);
        Vec3 up = fabsf(L.y) > 0.95f ? Vec3(0, 0, 1) : Vec3(0, 1, 0);
        Mat4 v = Mat4::LookAt(center + L * 2500.0f, center, up);
        Mat4 p = Mat4::Ortho(2 * r, 2 * r, 1.0f, 5000.0f);
        Mat4 vp = v * p;
        // texel snapping to stop shimmering
        Vec4 o = vp.Transform(Vec4(0, 0, 0, 1));
        float S = (float)shadowSize;
        float ox = o.x * S * 0.5f, oy = o.y * S * 0.5f;
        vp.m[3][0] += (roundf(ox) - ox) * 2.0f / S;
        vp.m[3][1] += (roundf(oy) - oy) * 2.0f / S;
        cascadeVP[i] = vp; cascadeCenter[i] = center; cascadeRadius[i] = r;
        nearD = f * 0.9f;
    }
}

void Renderer::WriteFrameCB(void* dst, const Mat4& vp, const Mat4& ivp, const Vec3& cp, float reflectFlag) {
    FrameConstants& f = *(FrameConstants*)dst;
    f.viewProj = vp; f.invViewProj = ivp; f.view = cam.view;
    f.shadow0 = cascadeVP[0]; f.shadow1 = cascadeVP[1]; f.shadow2 = cascadeVP[2];
    f.cascadeSplits = Vec4(cascadeFar[0], cascadeFar[1], cascadeFar[2], 1.0f / (shadowSize * 3));
    if (settings.shadowQuality == 0) f.cascadeSplits = Vec4(-1, -1, -1, 1);
    f.camPos = Vec4(cp, (float)fmod(g_gfx.frameCount / 60.0, 10000.0));
    f.sunDir = Vec4(env.sunDir, env.sunIntensity);
    f.sunColor = Vec4(env.sunColor, env.night);
    f.skyAmbient = Vec4(env.skyAmbient, env.cloudCover);
    f.groundAmbient = Vec4(env.groundAmbient, env.wind);
    f.fogParams = Vec4(env.fogDensity * (1 + env.rain * 3 + env.snow * 28), 0.0065f, kWaterLevel, 1.0f);
    f.screen = Vec4((float)sceneW, (float)sceneH, 1.0f / sceneW, 1.0f / sceneH);
    f.worldInfo = Vec4(g_world.snowLift, 1.0f / kWorldSize, kWaterLevel, kWorldSize / kHeightRes);
    f.moonDir = Vec4(env.moonDir, env.moonIntensity);
    f.windInfo = Vec4(env.windDir.x, env.windDir.y, env.windPhase, env.gust);
    f.misc = Vec4(env.exposure * exposureMul, env.cloudScroll, env.rain, reflectFlag);
    f.camFwd = Vec4(cam.fwd, tanf(cam.fov * 0.5f));
    // nearest lights
    int n = (int)lights.size() / 2;
    std::vector<std::pair<float, int>> order;
    for (int i = 0; i < n; i++) order.push_back({LengthSq(lights[i * 2].xyz() - cam.pos) - lights[i * 2].w * lights[i * 2].w, i});
    std::sort(order.begin(), order.end());
    int cnt = std::min(n, 16);
    for (int i = 0; i < cnt; i++) { f.lightPos[i] = lights[order[i].second * 2]; f.lightCol[i] = lights[order[i].second * 2 + 1]; }
    f.lightInfo = Vec4((float)cnt, matTexA.srv != kInvalid ? 1.0f : 0.0f, settings.volumetricClouds ? 1.0f : 0.0f, cloudHistory ? 1.0f : 0.0f);
    f.indoorA = indoorA; f.indoorB = indoorB; f.indoorC = indoorC; f.indoorD = indoorD;
}

void Renderer::DrawTerrain(const std::vector<Vec4>& patches, bool shadow) {
    if (patches.empty()) return;
    (void)shadow;
    auto* cl = g_gfx.cl;
    UploadAlloc a = g_gfx.Upload(patches.size() * sizeof(Vec4), 16);
    memcpy(a.cpu, patches.data(), patches.size() * sizeof(Vec4));
    D3D12_VERTEX_BUFFER_VIEW vbv[2] = {{patchVB.va, patchVB.size, sizeof(Vertex)}, {a.gpu, (UINT)(patches.size() * sizeof(Vec4)), sizeof(Vec4)}};
    D3D12_INDEX_BUFFER_VIEW ibv{patchIB.va, patchIB.size, DXGI_FORMAT_R32_UINT};
    cl->IASetVertexBuffers(0, 2, vbv);
    cl->IASetIndexBuffer(&ibv);
    cl->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    cl->DrawIndexedInstanced(patchIndexCount, (UINT)patches.size(), 0, 0, 0);
    stats_draws++;
}

// SR_SKIP=bits (native debugging): 1 water, 2 particles, 4 grass
static int DebugSkip() {
#ifdef __EMSCRIPTEN__
    return 0;
#else
    static int v = -1;
    if (v < 0) { const char* e = getenv("SR_SKIP"); v = e ? atoi(e) : 0; }
    return v;
#endif
}

void Renderer::DrawMeshes(int pass, int cascade) {
    if (!vbAll.size) return;
    auto* cl = g_gfx.cl;
    D3D12_INDEX_BUFFER_VIEW ibv{ibAll.va, ibAll.size, DXGI_FORMAT_R32_UINT};
    cl->IASetIndexBuffer(&ibv);
    cl->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    std::vector<InstanceData> tmp;
    for (size_t m = 0; m < meshes.size(); m++) {
        MeshBucket& b = buckets[m];
        const std::vector<InstanceData>* list = pass == 0 ? &b.all : (pass == 2 ? &b.reflect : &b.casters);
        if (pass == 1) {
            // keep only instances overlapping this cascade
            tmp.clear();
            const Mat4& vp = cascadeVP[cascade];
            float inv = 1.0f / cascadeRadius[cascade];
            for (size_t i = 0; i < b.casters.size(); i++) {
                const InstanceData& d = b.casters[i];
                Vec3 p(d.r0.w, d.r1.w, d.r2.w);
                Vec4 c = vp.Transform(Vec4(p, 1));
                float m2 = 1 + b.casterRadius[i] * inv;
                if (fabsf(c.x) < m2 && fabsf(c.y) < m2) tmp.push_back(d);
            }
            list = &tmp;
        }
        if (list->empty()) continue;
        size_t bytes = list->size() * sizeof(InstanceData);
        UploadAlloc a = g_gfx.Upload(bytes, 16);
        memcpy(a.cpu, list->data(), bytes);
        D3D12_VERTEX_BUFFER_VIEW vbv[2] = {{vbAll.va, vbAll.size, sizeof(Vertex)}, {a.gpu, (UINT)bytes, sizeof(InstanceData)}};
        cl->IASetVertexBuffers(0, 2, vbv);
        const GpuMesh& gm = meshes[m];
        cl->DrawIndexedInstanced(gm.indexCount, (UINT)list->size(), gm.ibOffset, (INT)gm.vbOffset, 0);
        stats_draws++;
    }
}

void Renderer::DrawFullscreen(ID3D12PipelineState* pso, const u32* srvs, u32 n, const Vec4* dp, u32 ndp) {
    auto* cl = g_gfx.cl;
    cl->SetPipelineState(pso);
    u32 slots[8];
    for (u32 i = 0; i < 8; i++) slots[i] = kInvalid;
    // post shaders read tA..tC (t6..t8) but keep the scene textures in t1..t5
    slots[0] = heightTex.srv; slots[1] = biomeTex.srv; slots[2] = shadowMap.srv; slots[3] = noiseTex.srv; slots[4] = skyLut.srv;
    for (u32 i = 0; i < n && i < 3; i++) slots[5 + i] = srvs[i];
    cl->SetGraphicsRootDescriptorTable(2, g_gfx.BindTable(slots, 8));
    Vec4 d[5] = {};
    for (u32 i = 0; i < ndp && i < 5; i++) d[i] = dp[i];
    UploadAlloc a = g_gfx.Upload(sizeof d, 256); memcpy(a.cpu, d, sizeof d);
    cl->SetGraphicsRootConstantBufferView(1, a.gpu);
    cl->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    cl->DrawInstanced(3, 1, 0, 0);
    stats_draws++;
}

// ------------------------------------------------------------------ render
void Renderer::Render() {
    Gfx& g = g_gfx;
    auto* cl = g.cl;
    stats_draws = 0;
    cl->SetGraphicsRootSignature(rootSig);
    float aspect = (float)sceneW / sceneH;
    cam.Update(aspect);
    // temporal AA: sub-pixel Halton(2,3) jitter on the projection; the unjittered matrix drives reprojection
    const Mat4 viewProjU = cam.viewProj;
    const bool taaOn = settings.fxaa;
    frameIdx++;
    if (taaOn) {
        auto halton = [](u32 i, u32 b) { float f = 1, r = 0; while (i > 0) { f /= b; r += f * (i % b); i /= b; } return r; };
        u32 k = (frameIdx & 15) + 1;
        Mat4 J = Mat4::Identity();
        taaJitter = Vec2(halton(k, 2) - 0.5f, halton(k, 3) - 0.5f);
        J.m[3][0] = taaJitter.x * 2.0f / sceneW;
        J.m[3][1] = taaJitter.y * 2.0f / sceneH;
        cam.viewProj = cam.viewProj * J;
        cam.invViewProj = cam.viewProj.Inverse();
    }

    // --- terrain patch lists
    BuildTerrainPatches(cam.pos, true, patchesMain, 2.4f, 1e9f);
    stats_patches = (int)patchesMain.size();
    bool shadowsOn = settings.shadowQuality > 0 && (env.sunDir.y > 0.02f || env.moonIntensity > 0.05f);
    if (shadowsOn) { ComputeCascades(); BuildTerrainPatches(cam.pos, false, patchesShadow, 1.2f, settings.shadowDistance * 1.6f); }

    // --- frame constants
    {
        UploadAlloc a = g.Upload(sizeof(FrameConstants), 256);
        WriteFrameCB(a.cpu, cam.viewProj, cam.invViewProj, cam.pos, 0);
        frameCB = a.gpu;
    }
    bool doRefl = settings.reflections && world && fabsf(cam.pos.y - kWaterLevel) < 900;
    if (doRefl) {
        Mat4 R = Mat4::Identity(); R.m[1][1] = -1; R.m[3][1] = 2 * kWaterLevel;
        reflViewProj = R * cam.viewProj;
        UploadAlloc a = g.Upload(sizeof(FrameConstants), 256);
        Vec3 rp(cam.pos.x, 2 * kWaterLevel - cam.pos.y, cam.pos.z);
        WriteFrameCB(a.cpu, reflViewProj, reflViewProj.Inverse(), rp, 1);
        reflFrameCB = a.gpu;
    }
    Vec4 zero[4] = {};
    UploadAlloc zcb = g.Upload(sizeof zero, 256); memcpy(zcb.cpu, zero, sizeof zero);
    { UploadAlloc zb = g.Upload(256, 256); memset(zb.cpu, 0, 256); cl->SetGraphicsRootConstantBufferView(3, zb.gpu); }
    UploadSkinPalettes();

    auto sceneSlots = [&](u32 a, u32 b, u32 c) {
        u32 s[8] = {heightTex.srv, biomeTex.srv, shadowMap.srv, noiseTex.srv, skyLut.srv, a, b, c};
        return g.BindTable(s, 8);
    };

    // --- sky LUT
    cl->SetGraphicsRootConstantBufferView(0, frameCB);
    {
        Texture* rt[] = {&skyLut};
        g.Transition(shadowMap, D3D12_RESOURCE_STATE_DEPTH_WRITE);
        g.SetRenderTargets(rt, 1, nullptr);
        u32 none[1] = {kInvalid};
        // the LUT pass must not read itself: bind null in t5
        u32 s[8] = {heightTex.srv, biomeTex.srv, kInvalid, noiseTex.srv, kInvalid, kInvalid, kInvalid, kInvalid};
        (void)none;
        cl->SetPipelineState(psoSkyLut);
        cl->SetGraphicsRootDescriptorTable(2, g.BindTable(s, 8));
        cl->SetGraphicsRootConstantBufferView(1, zcb.gpu);
        cl->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        cl->DrawInstanced(3, 1, 0, 0);
        g.Transition(skyLut, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    }
    g.Timestamp("skyLut");

    // --- shadow cascades
    if (shadowsOn) {
        g.Transition(shadowMap, D3D12_RESOURCE_STATE_DEPTH_WRITE);
        g.FlushBarriers();
        D3D12_CPU_DESCRIPTOR_HANDLE dsv = g.DsvCpu(shadowMap.dsv);
        cl->OMSetRenderTargets(0, nullptr, FALSE, &dsv);
        cl->ClearDepthStencilView(dsv, D3D12_CLEAR_FLAG_DEPTH, 1.0f, 0, 0, nullptr);
        u32 s[8] = {heightTex.srv, biomeTex.srv, kInvalid, noiseTex.srv, skyLut.srv, kInvalid, kInvalid, kInvalid};
        cl->SetGraphicsRootDescriptorTable(2, g.BindTable(s, 8));
        for (int c = 0; c < 3; c++) {
            D3D12_VIEWPORT vp{(float)(c * shadowSize), 0, (float)shadowSize, (float)shadowSize, 0, 1};
            D3D12_RECT sr{(LONG)(c * shadowSize), 0, (LONG)((c + 1) * shadowSize), (LONG)shadowSize};
            cl->RSSetViewports(1, &vp); cl->RSSetScissorRects(1, &sr);
            UploadAlloc a = g.Upload(sizeof(Mat4), 256); memcpy(a.cpu, &cascadeVP[c], sizeof(Mat4));
            cl->SetGraphicsRootConstantBufferView(1, a.gpu);
            if (c >= 1) { cl->SetPipelineState(psoTerrainShadow); DrawTerrain(patchesShadow, true); }
            cl->SetPipelineState(psoMeshShadow);
            DrawMeshes(1, c);
            DrawSkinnedPass(1, c);
        }
    }
    g.Timestamp("shadows");
    g.Transition(shadowMap, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);

    // --- planar reflection
    if (doRefl) {
        Texture* rt[] = {&reflColor};
        g.SetRenderTargets(rt, 1, &reflDepth);
        cl->ClearDepthStencilView(g.DsvCpu(reflDepth.dsv), D3D12_CLEAR_FLAG_DEPTH, 1.0f, 0, 0, nullptr);
        cl->SetGraphicsRootConstantBufferView(0, reflFrameCB);
        cl->SetGraphicsRootConstantBufferView(1, zcb.gpu);
        cl->SetGraphicsRootDescriptorTable(2, sceneSlots(kInvalid, kInvalid, kInvalid));
        cl->SetPipelineState(psoSkyRefl);
        cl->DrawInstanced(3, 1, 0, 0);
        cl->SetPipelineState(psoTerrainRefl);
        DrawTerrain(patchesMain, false);
        cl->SetPipelineState(psoMeshRefl);
        DrawMeshes(2, 0);
        DrawSkinnedPass(2, 0);
        g.Transition(reflColor, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    }
    g.Timestamp("reflection");

    // --- main scene
    {
        Texture* rt[] = {&hdr};
        g.SetRenderTargets(rt, 1, &depth);
        cl->ClearDepthStencilView(g.DsvCpu(depth.dsv), D3D12_CLEAR_FLAG_DEPTH, 1.0f, 0, 0, nullptr);
        cl->SetGraphicsRootConstantBufferView(0, frameCB);
        cl->SetGraphicsRootConstantBufferView(1, zcb.gpu);
        sceneTable = sceneSlots(doRefl ? reflColor.srv : kInvalid, kInvalid, kInvalid);
        cl->SetGraphicsRootDescriptorTable(2, sceneTable);
        cl->SetPipelineState(psoSky);
        cl->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        cl->DrawInstanced(3, 1, 0, 0);
        cl->SetPipelineState(psoTerrain);
        DrawTerrain(patchesMain, false);
        g.Timestamp("sky+terrain");
        cl->SetPipelineState(psoMesh);
        DrawMeshes(0, 0);
        DrawSkinnedPass(0, 0);
        g.Timestamp("meshes");

        // grass + flowers
        if (settings.grassDensity > 0 && world && !(DebugSkip() & 4)) {
            int N = settings.grassDensity == 1 ? 110 : (settings.grassDensity == 2 ? 150 : 200);
            float cell = 0.62f;
            float fadeEnd = N * cell * 0.5f, fadeStart = fadeEnd * 0.6f;
            float ox = floorf(cam.pos.x / cell) * cell, oz = floorf(cam.pos.z / cell) * cell;
            Vec4 dp[2] = {Vec4(ox, oz, cell, (float)N), Vec4(fadeStart, fadeEnd, 1.0f, 0)};
            UploadAlloc a = g.Upload(64, 256); memcpy(a.cpu, dp, sizeof dp);
            cl->SetGraphicsRootConstantBufferView(1, a.gpu);
            cl->SetPipelineState(psoGrass);
            D3D12_VERTEX_BUFFER_VIEW vbv{grassVB.va, grassVB.size, sizeof(Vertex)};
            D3D12_INDEX_BUFFER_VIEW ibv{grassIB.va, grassIB.size, DXGI_FORMAT_R32_UINT};
            cl->IASetVertexBuffers(0, 1, &vbv); cl->IASetIndexBuffer(&ibv);
            cl->DrawIndexedInstanced(grassIndexCount, N * N, 0, 0, 0);
            // flowers: coarser grid, farther
            int FN = N * 2 / 3; float fcell = 1.1f;
            float fox = floorf(cam.pos.x / fcell) * fcell, foz = floorf(cam.pos.z / fcell) * fcell;
            Vec4 fp[2] = {Vec4(fox, foz, fcell, (float)FN), Vec4(FN * fcell * 0.3f, FN * fcell * 0.5f, 1.0f, 1.0f)};
            UploadAlloc b = g.Upload(64, 256); memcpy(b.cpu, fp, sizeof fp);
            cl->SetGraphicsRootConstantBufferView(1, b.gpu);
            D3D12_VERTEX_BUFFER_VIEW fvb{flowerVB.va, flowerVB.size, sizeof(Vertex)};
            D3D12_INDEX_BUFFER_VIEW fib{flowerIB.va, flowerIB.size, DXGI_FORMAT_R32_UINT};
            cl->IASetVertexBuffers(0, 1, &fvb); cl->IASetIndexBuffer(&fib);
            cl->DrawIndexedInstanced(flowerIndexCount, FN * FN, 0, 0, 0);
            stats_draws += 2;
        }
        g.Timestamp("grass");

        // ambient occlusion from the depth buffer (half res), multiplied into the lit scene before the
        // translucent passes; its per-frame noise is smoothed by the temporal AA
        if (settings.ao) {
            g.Transition(depth, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
            Texture* rt[] = {&aoRaw};
            g.SetRenderTargets(rt, 1, nullptr);
            u32 s[3] = {depth.srv, kInvalid, kInvalid};
            Vec4 dp[1] = {Vec4((float)(frameIdx & 63), 0, 0, 0)};
            DrawFullscreen(psoAo, s, 3, dp, 1);
            g.Transition(aoRaw, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
            Texture* hr[] = {&hdr};
            g.SetRenderTargets(hr, 1, nullptr);
            u32 a[3] = {depth.srv, aoRaw.srv, kInvalid};
            Vec4 da[1] = {Vec4(0.9f, 0, 0, 0)};
            DrawFullscreen(psoAoApply, a, 3, da, 1);
            g.SetRenderTargets(hr, 1, &depth);
            cl->SetGraphicsRootConstantBufferView(0, frameCB);
            cl->SetGraphicsRootDescriptorTable(2, sceneTable);
        }

        // volumetric clouds: half-res raymarch with temporal history, then a depth-aware composite
        if (settings.volumetricClouds) {
            g.Transition(depth, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
            int cur = cloudCur, prev = cloudCur ^ 1;
            Texture* rt[] = {&cloudRaw, &cloudD[0]};
            g.SetRenderTargets(rt, 2, nullptr);
            u32 s[3] = {depth.srv, kInvalid, kInvalid};
            DrawFullscreen(psoClouds, s, 3, nullptr, 0);
            g.Transition(cloudRaw, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
            g.Transition(cloudD[0], D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
            // temporal resolve: reproject last frame and clip it to this frame's neighbourhood
            Texture* rr[] = {&cloudA[cur]};
            g.SetRenderTargets(rr, 1, nullptr);
            u32 r[3] = {cloudRaw.srv, cloudD[0].srv, cloudA[prev].srv};
            DrawFullscreen(psoCloudResolve, r, 3, (const Vec4*)&prevViewProj, 4);
            g.Transition(cloudA[cur], D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
            Texture* hr[] = {&hdr};
            g.SetRenderTargets(hr, 1, nullptr);
            u32 c[3] = {depth.srv, cloudA[cur].srv, cloudD[0].srv};
            DrawFullscreen(psoCloudComp, c, 3, nullptr, 0);
            g.SetRenderTargets(hr, 1, &depth);
            cl->SetGraphicsRootConstantBufferView(0, frameCB);
            cl->SetGraphicsRootDescriptorTable(2, sceneTable);
            cloudCur = prev;
            cloudHistory = true;
        }
        prevViewProj = cam.viewProj;
        g.Timestamp("clouds");

        // water
        if (world && !(DebugSkip() & 1)) {
            Vec4 dp[1] = {Vec4(doRefl ? 1.0f : 0.0f, 0, 0, 0)};
            UploadAlloc a = g.Upload(64, 256); memcpy(a.cpu, dp, sizeof dp);
            cl->SetGraphicsRootConstantBufferView(1, a.gpu);
            cl->SetPipelineState(psoWater);
            D3D12_VERTEX_BUFFER_VIEW vbv{waterVB.va, waterVB.size, sizeof(Vertex)};
            D3D12_INDEX_BUFFER_VIEW ibv{waterIB.va, waterIB.size, DXGI_FORMAT_R32_UINT};
            cl->IASetVertexBuffers(0, 1, &vbv); cl->IASetIndexBuffer(&ibv);
            cl->DrawIndexedInstanced(waterIndexCount, 1, 0, 0, 0);
            stats_draws++;
        }
        g.Timestamp("water");

        // particles: alpha (sorted back to front), then additive
        auto drawParts = [&](std::vector<ParticleGPU>& list, ID3D12PipelineState* pso) {
            if (list.empty()) return;
            size_t bytes = list.size() * sizeof(ParticleGPU);
            UploadAlloc a = g.Upload(bytes, 16); memcpy(a.cpu, list.data(), bytes);
            D3D12_VERTEX_BUFFER_VIEW vbv{a.gpu, (UINT)bytes, sizeof(ParticleGPU)};
            cl->SetPipelineState(pso);
            cl->IASetVertexBuffers(0, 1, &vbv);
            cl->DrawInstanced(6, (UINT)list.size(), 0, 0);
            stats_draws++;
        };
        cl->SetGraphicsRootConstantBufferView(1, zcb.gpu);
        Vec3 cp = cam.pos;
        std::sort(partAlpha.begin(), partAlpha.end(), [&](const ParticleGPU& a, const ParticleGPU& b) {
            return LengthSq(a.posSize.xyz() - cp) > LengthSq(b.posSize.xyz() - cp);
        });
        if (!(DebugSkip() & 2)) { drawParts(partAlpha, psoPartAlpha); drawParts(partAdd, psoPartAdd); }
    }
    g.Timestamp("particles");
    g.Transition(hdr, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    g.Transition(depth, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);

    // --- temporal AA resolve
    Texture* scene = &hdr;
    if (taaOn) {
        if (LengthSq(cam.pos - taaPrevPos) > 64.0f) taaValid = false;   // camera cut
        int cur = taaCur, prev = taaCur ^ 1;
        // reprojection: current NDC+depth -> previous clip, both unjittered
        Mat4 M = taaValid ? viewProjU.Inverse() * taaPrevVP : Mat4{};
        if (!taaValid) memset(&M, 0, sizeof M);
        Texture* rt[] = {&taaHist[cur]};
        g.SetRenderTargets(rt, 1, nullptr);
        u32 s[3] = {hdr.srv, depth.srv, taaHist[prev].srv};
        Vec4 dpT[5]; memcpy(dpT, &M, sizeof M); dpT[4] = Vec4(taaJitter.x, taaJitter.y, 0, 0);
        DrawFullscreen(psoTaa, s, 3, dpT, 5);
        g.Transition(taaHist[cur], D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        scene = &taaHist[cur];
        taaCur = prev;
        taaValid = true;
    }
    taaPrevVP = viewProjU;
    taaPrevPos = cam.pos;
    g.Timestamp("taa");

    // --- god rays
    float rayStrength = 0;
    if (settings.godRays) {
        Vec2 sp;
        Vec3 L = env.sunDir;
        float facing = Dot(cam.fwd, L);
        if (L.y > -0.05f && facing > 0.1f && cam.Project(cam.pos + L * 5000.0f, 1, 1, sp)) {
            rayStrength = Saturate((facing - 0.1f) * 2.0f) * (1 - env.night) * Saturate(L.y * 6 + 0.6f);
            Texture* rt[] = {&godRays};
            g.SetRenderTargets(rt, 1, nullptr);
            bool vc = settings.volumetricClouds && cloudHistory;
            u32 s[3] = {scene->srv, depth.srv, vc ? cloudA[cloudCur ^ 1].srv : kInvalid};
            Vec4 dp[1] = {Vec4(sp.x, sp.y, 1.0f, vc ? 1.0f : 0.0f)};
            DrawFullscreen(psoGodRays, s, 3, dp, 1);
            g.Transition(godRays, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        }
    }
    g.Timestamp("godrays");

    // --- bloom
    if (settings.bloom && bloomLevels > 0) {
        Texture* src = scene;
        for (int i = 0; i < bloomLevels; i++) {
            Texture* rt[] = {&bloom[i]};
            g.SetRenderTargets(rt, 1, nullptr);
            u32 s[1] = {src->srv};
            Vec4 dp[1] = {Vec4(1.0f / src->w, 1.0f / src->h, i == 0 ? 1.0f : 0.0f, 0)};
            DrawFullscreen(psoBloomDown, s, 1, dp, 1);
            g.Transition(bloom[i], D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
            src = &bloom[i];
        }
        for (int i = bloomLevels - 1; i > 0; i--) {
            Texture* rt[] = {&bloom[i - 1]};
            g.SetRenderTargets(rt, 1, nullptr);
            u32 s[1] = {bloom[i].srv};
            Vec4 dp[1] = {Vec4(1.0f / bloom[i].w, 1.0f / bloom[i].h, 1.0f, 0)};
            DrawFullscreen(psoBloomUp, s, 1, dp, 1);
            g.Transition(bloom[i - 1], D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        }
    }
    g.Timestamp("bloom");

    // --- composite to LDR
    {
        Texture* rt[] = {&ldr};
        g.SetRenderTargets(rt, 1, nullptr);
        u32 s[3] = {scene->srv, (settings.bloom && bloomLevels) ? bloom[0].srv : kInvalid, rayStrength > 0 ? godRays.srv : kInvalid};
        Vec4 dp[4] = {Vec4(settings.bloom ? post.bloom : 0, post.vignette, post.grain, post.letterbox),
                      Vec4(post.saturation, post.contrast, post.warmth, post.godRays * rayStrength),
                      Vec4(post.damage, post.steady, post.fade, post.exposureOffset),
                      Vec4(taaOn ? 0.45f : 0.0f, 0, 0, 0)};
        DrawFullscreen(psoComposite, s, 3, dp, 4);
        g.Transition(ldr, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    }
    g.Timestamp("composite");

    // --- FXAA to back buffer, then UI
    g.SetBackBufferTarget();
    {
        u32 s[1] = {ldr.srv};
        Vec4 dp[1] = {Vec4(1.0f / ldr.w, 1.0f / ldr.h, 0, 0)};
        DrawFullscreen(psoCopy, s, 1, dp, 1);   // TAA handles anti-aliasing
    }
    g.Timestamp("fxaa");
    if (drawUi) DrawUi();
    g.Timestamp("ui");

    // --- screenshot copy
#ifndef __EMSCRIPTEN__
    if (screenshotRequested) {
        screenshotRequested = false;
        D3D12_RESOURCE_DESC bd{};
        bd.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D; bd.Width = g.width; bd.Height = g.height; bd.DepthOrArraySize = 1;
        bd.MipLevels = 1; bd.Format = g.backFormat; bd.SampleDesc.Count = 1;
        D3D12_PLACED_SUBRESOURCE_FOOTPRINT fp; UINT rows; UINT64 rowSize, total;
        g.dev->GetCopyableFootprints(&bd, 0, 1, 0, &fp, &rows, &rowSize, &total);
        SafeRelease(shotReadback);
        D3D12_HEAP_PROPERTIES hp{}; hp.Type = D3D12_HEAP_TYPE_READBACK;
        D3D12_RESOURCE_DESC rd{}; rd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER; rd.Width = total; rd.Height = 1;
        rd.DepthOrArraySize = 1; rd.MipLevels = 1; rd.SampleDesc.Count = 1; rd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        if (SUCCEEDED(g.dev->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &rd, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&shotReadback)))) {
            g.TransitionBackBuffer(D3D12_RESOURCE_STATE_COPY_SOURCE);
            g.FlushBarriers();
            D3D12_TEXTURE_COPY_LOCATION dst{}, src{};
            dst.pResource = shotReadback; dst.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT; dst.PlacedFootprint = fp;
            src.pResource = g.BackBufferResource(); src.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX; src.SubresourceIndex = 0;
            cl->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
            shotW = g.width; shotH = g.height; shotPitch = fp.Footprint.RowPitch; shotPending = 1;
        }
    }
#endif
}


void Renderer::DrawUi() {
    Gfx& g = g_gfx;
    auto* cl = g.cl;
    if (uiVerts.empty()) return;
    {
        size_t bytes = uiVerts.size() * sizeof(UiVertex);
        UploadAlloc a = g.Upload(bytes, 16); memcpy(a.cpu, uiVerts.data(), bytes);
        cl->SetPipelineState(psoUi);
        u32 s[8] = {kInvalid, kInvalid, kInvalid, kInvalid, kInvalid, fontTex.srv, mapTex.srv, kInvalid};
        cl->SetGraphicsRootDescriptorTable(2, g.BindTable(s, 8));
        Vec4 dp[2] = {Vec4((float)g.width, (float)g.height, 0, 0), uiMask};
        UploadAlloc c = g.Upload(64, 256); memcpy(c.cpu, dp, sizeof dp);
        cl->SetGraphicsRootConstantBufferView(1, c.gpu);
        D3D12_VERTEX_BUFFER_VIEW vbv{a.gpu, (UINT)bytes, sizeof(UiVertex)};
        cl->IASetVertexBuffers(0, 1, &vbv);
        cl->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        cl->DrawInstanced((UINT)uiVerts.size(), 1, 0, 0);
        stats_draws++;
    }

}

void Renderer::RenderUiOnly(const Vec3& clear) {
    Gfx& g = g_gfx;
    g.cl->SetGraphicsRootSignature(rootSig);
    g.SetBackBufferTarget();
    float c[4] = {clear.x, clear.y, clear.z, 1};
    g.cl->ClearRenderTargetView(g.BackRtv(), c, 0, nullptr);
    DrawUi();
    uiVerts.clear();
}

#ifdef __EMSCRIPTEN__
extern "C" void sr_screenshot();
#endif
void Renderer::AfterPresent() {
#ifdef __EMSCRIPTEN__
    if (screenshotRequested) { screenshotRequested = false; sr_screenshot(); }
    return;
#endif
    if (!shotPending) return;
    shotPending = 0;
    g_gfx.WaitIdle();
    SaveScreenshot();
}

#ifdef __EMSCRIPTEN__
void Renderer::SaveScreenshot() {}
#else
void Renderer::SaveScreenshot() {
    if (!shotReadback) return;
    u8* p = nullptr;
    D3D12_RANGE r{0, (SIZE_T)shotPitch * shotH};
    if (FAILED(shotReadback->Map(0, &r, (void**)&p))) return;
    CreateDirectoryA("Screenshots", nullptr);
    SYSTEMTIME st; GetLocalTime(&st);
    char name[128];
    static int counter = 0;
    snprintf(name, sizeof name, "Screenshots\\SundownRidge_%04d%02d%02d_%02d%02d%02d_%d.bmp", st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond, counter++);
    FILE* f = fopen(name, "wb");
    if (f) {
        u32 rowBytes = shotW * 3, pad = (4 - rowBytes % 4) % 4, img = (rowBytes + pad) * shotH;
        BITMAPFILEHEADER fh{}; BITMAPINFOHEADER ih{};
        fh.bfType = 0x4D42; fh.bfOffBits = sizeof fh + sizeof ih; fh.bfSize = fh.bfOffBits + img;
        ih.biSize = sizeof ih; ih.biWidth = shotW; ih.biHeight = -(LONG)shotH; ih.biPlanes = 1; ih.biBitCount = 24; ih.biSizeImage = img;
        fwrite(&fh, sizeof fh, 1, f); fwrite(&ih, sizeof ih, 1, f);
        std::vector<u8> row(rowBytes + pad, 0);
        for (u32 y = 0; y < shotH; y++) {
            const u8* s = p + (size_t)y * shotPitch;
            for (u32 x = 0; x < shotW; x++) { row[x * 3] = s[x * 4 + 2]; row[x * 3 + 1] = s[x * 4 + 1]; row[x * 3 + 2] = s[x * 4]; }
            fwrite(row.data(), 1, row.size(), f);
        }
        fclose(f);
        lastScreenshot = name;
        LOG("Saved %s", name);
    }
    D3D12_RANGE none{0, 0};
    shotReadback->Unmap(0, &none);
}
#endif
