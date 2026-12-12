// Skinned characters: loads data/chars/*.chr (tools/make_humans.py) and draws them with GPU skinning.
#include "Renderer.h"
#include <cstring>

namespace {
struct ChrHeader { char magic[4]; u32 version, bones, textures, materials, submeshes, vertices, indices; };
struct ChrBone { char name[32]; int parent; float head[3]; };
struct ChrMat { u32 kind; int texA, texB; float rough; u32 flags; };
struct SkinInstance { Vec4 mat, tint, extra; };
Vec3 Min3(const Vec3& a, const Vec3& b) { return Vec3(std::min(a.x, b.x), std::min(a.y, b.y), std::min(a.z, b.z)); }
Vec3 Max3(const Vec3& a, const Vec3& b) { return Vec3(std::max(a.x, b.x), std::max(a.y, b.y), std::max(a.z, b.z)); }

struct Reader {
    const u8* p; const u8* end; bool ok = true;
    template <class T> bool Get(T& v) { return Bytes(&v, sizeof v); }
    bool Bytes(void* dst, size_t n) { if ((size_t)(end - p) < n) { ok = false; return false; } memcpy(dst, p, n); p += n; return true; }
    const u8* Skip(size_t n) { if ((size_t)(end - p) < n) { ok = false; return nullptr; } const u8* r = p; p += n; return r; }
};
}

int Renderer::LoadSkinModel(const char* path) {
    FILE* f = fopen(path, "rb");
    if (!f) return -1;
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    std::vector<u8> file(n > 0 ? (size_t)n : 0);
    bool readOk = n > 0 && fread(file.data(), 1, file.size(), f) == file.size();
    fclose(f);
    if (!readOk) return -1;
    Reader rd{file.data(), file.data() + file.size()};
    ChrHeader h;
    if (!rd.Get(h) || memcmp(h.magic, "SRCH", 4) != 0 || (h.version < 1 || h.version > 3) || h.bones == 0 || h.bones > 255 ||
        h.textures > 64 || h.materials > 256 || h.submeshes > 256 || h.vertices == 0 || h.indices == 0) {
        LogWrite("chr %s: bad header", path); return -1;
    }
    SkinModel m;
    m.name = path;
    for (u32 i = 0; i < h.bones; i++) {
        ChrBone b; if (!rd.Get(b)) break;
        b.name[31] = 0;
        m.bones.push_back({b.name, b.parent < (int)i ? b.parent : -1, Vec3(b.head[0], b.head[1], b.head[2])});
    }
    std::vector<float> texLuma;
    for (u32 t = 0; t < h.textures && rd.ok; t++) {
        u32 hdr[4]; if (!rd.Bytes(hdr, sizeof hdr)) break;
        u32 w = hdr[0], hh = hdr[1], mips = hdr[2], kind = hdr[3];
        if (w == 0 || hh == 0 || w > 4096 || hh > 4096 || mips == 0 || mips > 13) { rd.ok = false; break; }
        size_t bytes = 0;
        for (u32 k = 0; k < mips; k++) bytes += (size_t)std::max(1u, w >> k) * std::max(1u, hh >> k) * 4;
        const u8* px = rd.Skip(bytes); if (!px) break;
        {   // mean luma of what shows: weighted by alpha over a small mip, so a card's (often bright) clear
            // background doesn't make its strands read darker than they are when re-dyed
            auto lin = [](u8 c) { float f = c / 255.0f; return f <= 0.04045f ? f / 12.92f : powf((f + 0.055f) / 1.055f, 2.4f); };
            size_t off = 0; u32 k = 0;
            while (k + 1 < mips && std::max(w >> k, hh >> k) > 32) { off += (size_t)std::max(1u, w >> k) * std::max(1u, hh >> k) * 4; k++; }
            u32 mw = std::max(1u, w >> k), mh = std::max(1u, hh >> k);
            double sl = 0, sa = 0;
            for (u32 t = 0; t < mw * mh; t++) {
                const u8* q = px + off + t * 4;
                double al = kind == 0 ? q[3] / 255.0 : 1.0;
                sl += al * (0.2126f * lin(q[0]) + 0.7152f * lin(q[1]) + 0.0722f * lin(q[2])); sa += al;
            }
            texLuma.push_back(sa > 1e-6 ? (float)(sl / sa) : 0.5f);
        }
        m.tex.push_back(g_gfx.CreateTexture2D(w, hh, kind == 0 ? DXGI_FORMAT_R8G8B8A8_UNORM_SRGB : DXGI_FORMAT_R8G8B8A8_UNORM, px, w * 4, 4, mips));
    }
    for (u32 i = 0; i < h.materials && rd.ok; i++) {
        ChrMat c; if (!rd.Get(c)) break;
        SkinMaterial sm{c.kind, c.texA < (int)m.tex.size() ? c.texA : -1, c.texB < (int)m.tex.size() ? c.texB : -1, c.rough, c.flags};
        if (sm.texA >= 0) sm.avgLuma = texLuma[sm.texA];
        if (sm.kind == SK_EYE) sm.flags |= 1;   // the cornea shell is transparent in the eye texture
        m.mats.push_back(sm);
    }
    for (u32 i = 0; i < h.submeshes && rd.ok; i++) {
        u32 s[3]; if (!rd.Bytes(s, sizeof s)) break;
        if (s[0] >= m.mats.size() || (u64)s[1] + s[2] > h.indices) { rd.ok = false; break; }
        m.subs.push_back({s[0], s[1], s[2]});
    }
    static_assert(sizeof(SkinVertex) == 56, "SkinVertex layout");
    const u8* vp = rd.Skip((size_t)h.vertices * sizeof(SkinVertex));
    const u8* ip = rd.Skip((size_t)h.indices * 4);
    if (!rd.ok || !vp || !ip) { LogWrite("chr %s: truncated", path); return -1; }
    if (h.version >= 2) {   // baked clips and markers
        u32 cm[2];
        if (rd.Bytes(cm, sizeof cm) && cm[0] <= 64 && cm[1] <= 64) {
            for (u32 c = 0; c < cm[0] && rd.ok; c++) {
                struct { char name[32]; u32 frames; float fps; u32 loop; } ch;
                if (!rd.Get(ch) || ch.frames == 0 || ch.frames > 2000 || !(ch.fps > 0)) { rd.ok = false; break; }
                ch.name[31] = 0;
                SkinClip clip; clip.name = ch.name; clip.frames = ch.frames; clip.fps = ch.fps; clip.loop = ch.loop != 0;
                clip.data.resize((size_t)ch.frames * h.bones * 7);
                if (!rd.Bytes(clip.data.data(), clip.data.size() * sizeof(float))) break;
                m.clips.push_back(std::move(clip));
            }
            for (u32 k = 0; k < cm[1] && rd.ok; k++) {
                struct { char name[32]; int bone; float pos[3]; } mk;
                if (!rd.Get(mk)) break;
                mk.name[31] = 0;
                if (mk.bone >= 0 && mk.bone < (int)h.bones) m.markers.push_back({mk.name, mk.bone, Vec3(mk.pos[0], mk.pos[1], mk.pos[2])});
            }
        }
    }
    // version 3: hair strands, stored compactly (a polyline per hair) and built into camera-facing ribbons below
    struct StrandGroup { u32 material, first, count; };
    std::vector<StrandGroup> sGroups;
    const u8* sData = nullptr; u32 sCount = 0, sPts = 0; bool sQuant = false;
    if (h.version >= 3 && rd.ok) {
        u32 sh[3];
        if (rd.Bytes(sh, sizeof sh)) { sQuant = (sh[1] & 0x100) != 0; sh[1] &= 0xFF; }   // 0x100: the browser's quantized records
        if (rd.ok && sh[1] >= 2 && sh[1] <= 16 && sh[2] <= 16 && sh[0] <= 400000) {
            sCount = sh[0]; sPts = sh[1];
            for (u32 g = 0; g < sh[2] && rd.ok; g++) {
                StrandGroup sg; if (!rd.Get(sg)) break;
                if (sg.material < m.mats.size() && (u64)sg.first + sg.count <= sCount) sGroups.push_back(sg);
            }
            sData = rd.Skip((size_t)sCount * (sQuant ? 12 + (sPts - 1) * 6 + 16 : sPts * 12 + 28));
            if (!sData) { sCount = 0; sGroups.clear(); }
        }
        if (!rd.ok) { LogWrite("chr %s: bad clip data", path); m.clips.clear(); m.markers.clear(); }
    }
    std::vector<SkinVertex> verts(h.vertices);
    memcpy(verts.data(), vp, verts.size() * sizeof(SkinVertex));
    std::vector<u32> idx(h.indices);
    memcpy(idx.data(), ip, idx.size() * 4);
    // Blender winds counter-clockwise; the pipelines treat clockwise as front-facing
    for (size_t i = 0; i + 2 < idx.size(); i += 3) std::swap(idx[i + 1], idx[i + 2]);
    for (u32& i : idx) if (i >= h.vertices) i = 0;
    // strands -> ribbons: two vertices per point, both on the hair's centre line; the vertex shader spreads them apart
    // across the view. pos = point, nrm = the scalp normal scaled by 1 + a per-hair random (the shader reads it back
    // from its length), uv = (side, root..tip), tan = (direction along the hair, half width), weights from the root.
    if (sCount) {
        size_t stride = sQuant ? 12 + (sPts - 1) * 6 + 16 : sPts * 12 + 28;
        std::vector<float> ptq(sPts * 3);
        for (const StrandGroup& sg : sGroups) {
            u32 first = (u32)idx.size();
            u32 use = sg.count;   // (the browser's files carry 60% of the hairs: tools/web/pack_data.py)
            for (u32 s = sg.first; s < sg.first + use; s++) {
                const u8* q = sData + s * stride;
                float nr[3], wid, rnd; u8 jw[8];
                const float* pt;
                if (sQuant) {
                    memcpy(ptq.data(), q, 12);
                    const u8* o = q + 12;
                    for (u32 k = 1; k < sPts; k++) for (int c = 0; c < 3; c++) {
                        short v; memcpy(&v, o + ((k - 1) * 3 + c) * 2, 2); ptq[k * 3 + c] = ptq[c] + v * 0.00005f;
                    }
                    const u8* t = o + (sPts - 1) * 6;
                    for (int c = 0; c < 3; c++) nr[c] = (signed char)t[c] / 127.0f;
                    memcpy(jw, t + 3, 8);
                    unsigned short hw; memcpy(&hw, t + 11, 2); wid = hw * 1e-6f;
                    rnd = t[13] / 255.0f;
                    pt = ptq.data();
                } else {
                    pt = (const float*)q;
                    memcpy(nr, q + sPts * 12, 12); memcpy(jw, q + sPts * 12 + 12, 8); memcpy(&wid, q + sPts * 12 + 20, 4); memcpy(&rnd, q + sPts * 12 + 24, 4);
                }
                u32 base = (u32)verts.size();
                for (u32 k = 0; k < sPts; k++) {
                    Vec3 P(pt[k * 3], pt[k * 3 + 1], pt[k * 3 + 2]);
                    u32 a = k > 0 ? k - 1 : 0, b = k + 1 < sPts ? k + 1 : sPts - 1;
                    Vec3 D = Vec3(pt[b * 3], pt[b * 3 + 1], pt[b * 3 + 2]) - Vec3(pt[a * 3], pt[a * 3 + 1], pt[a * 3 + 2]);
                    float dl = Length(D); D = dl > 1e-7f ? D * (1.0f / dl) : Vec3(0, -1, 0);
                    float t = (float)k / (sPts - 1);
                    for (int side = 0; side < 2; side++) {
                        SkinVertex v{};
                        v.pos = P; v.nrm = Vec3(nr[0], nr[1], nr[2]) * (1.0f + Clamp(rnd, 0.0f, 0.999f));
                        v.uv = Vec2((float)side, t); v.tan = Vec4(D.x, D.y, D.z, wid);
                        memcpy(v.j, jw, 4); memcpy(v.w, jw + 4, 4);
                        for (int c = 0; c < 4; c++) if (v.j[c] >= m.bones.size()) { v.j[c] = 0; v.w[c] = 0; }
                        verts.push_back(v);
                    }
                }
                for (u32 k = 0; k + 1 < sPts; k++) {
                    u32 a = base + k * 2;
                    idx.push_back(a); idx.push_back(a + 2); idx.push_back(a + 1);
                    idx.push_back(a + 1); idx.push_back(a + 2); idx.push_back(a + 3);
                }
            }
            m.subs.push_back({sg.material, first, (u32)idx.size() - first});
            m.hasStrands[(m.mats[sg.material].flags >> 8) & 7] = true;
        }
        LogWrite("chr %s: %u hair strands, %u points each", path, sCount, sPts);
    }
    int headBone = m.Bone("head");
    m.bmin = Vec3(1e9f); m.bmax = Vec3(-1e9f);
    float top = 0;
    for (auto& v : verts) {
        for (int k = 0; k < 4; k++) if (v.j[k] >= m.bones.size()) { v.j[k] = 0; v.w[k] = 0; }
        m.bmin = Min3(m.bmin, v.pos); m.bmax = Max3(m.bmax, v.pos);
        if (headBone >= 0 && v.j[0] == headBone && v.w[0] > 200) top = std::max(top, v.pos.y);
    }
    // skull top: highest head-weighted vertex of the body mesh is hair; use the body submesh vertices instead
    for (const auto& s : m.subs) {
        if (m.mats[s.material].kind != SK_SKIN) continue;
        float t2 = 0;
        for (u32 i = s.first; i < s.first + s.count; i++) t2 = std::max(t2, verts[idx[i]].pos.y);
        if (t2 > 0) top = t2;
    }
    m.headTop = top > 0 ? top : m.bmax.y;
    {   // hat seat and belt fit measured from the mesh
        Vec3 cs(0); int cn = 0; float hw = 0;
        Vec3 hc(0); int hn = 0; float hx = 0, hz0 = 1e9f, hz1 = -1e9f;
        int tl = m.Bone("thigh_l"), tr = m.Bone("thigh_r");
        int hipBones[4] = {m.Bone("pelvis"), tl, tr, m.Bone("spine_01")};
        float beltY = (tl >= 0 && tr >= 0) ? (m.bones[tl].head.y + m.bones[tr].head.y) * 0.5f + 0.06f : m.headTop * 0.56f;
        for (const auto& s : m.subs) {
            u32 kind = m.mats[s.material].kind;
            for (u32 i = s.first; i < s.first + s.count; i++) {
                const Vec3& p = verts[idx[i]].pos;
                if (kind == SK_SKIN && p.y > m.headTop - 0.03f) { cs += p; cn++; }
                if (kind == SK_SKIN && p.y > m.headTop - 0.13f && p.y < m.headTop - 0.07f) hw = std::max(hw, fabsf(p.x));
                const SkinVertex& sv = verts[idx[i]];
                bool hipV = sv.j[0] == hipBones[0] || sv.j[0] == hipBones[1] || sv.j[0] == hipBones[2] || sv.j[0] == hipBones[3];
                if ((kind == SK_CLOTH || kind == SK_SKIN) && hipV && fabsf(p.y - beltY) < 0.03f) {
                    hc += p; hn++; hx = std::max(hx, fabsf(p.x)); hz0 = std::min(hz0, p.z); hz1 = std::max(hz1, p.z);
                }
            }
        }
        m.crown = cn ? cs * (1.0f / cn) : Vec3(0, m.headTop, 0);
        m.crown.y = m.headTop;
        m.headWidth = hw > 0 ? hw * 2 : 0.16f;
        m.hipCenter = hn ? Vec3(0, beltY, (hz0 + hz1) * 0.5f) : Vec3(0, beltY, 0);
        if (hn) { m.hipHalfW = hx; m.hipHalfD = (hz1 - hz0) * 0.5f; }
    }
    m.vb = g_gfx.CreateStaticBuffer(verts.data(), (u32)(verts.size() * sizeof(SkinVertex)));
    m.ib = g_gfx.CreateStaticBuffer(idx.data(), (u32)(idx.size() * 4));
    LogWrite("chr %s: %u bones, %u verts, %u tris, %zu textures, %zu clips, head top %.3f", path, h.bones, h.vertices, h.indices / 3, m.tex.size(), m.clips.size(), m.headTop);
    skinModels.push_back(std::move(m));
    return (int)skinModels.size() - 1;
}

// ---- clip blending
void SkinPose::Add(const SkinClip& c, float time, float w) {
    if (w <= 0 || c.frames == 0) return;
    size_t nb = q.size();
    if (c.data.size() < (size_t)c.frames * nb * 7) return;
    float f = time * c.fps;
    int f0, f1; float a;
    if (c.loop) {
        f = fmodf(f, (float)c.frames); if (f < 0) f += c.frames;
        f0 = (int)f; a = f - f0; f0 %= c.frames; f1 = (f0 + 1) % c.frames;
    } else {
        f = Clamp(f, 0.0f, (float)(c.frames - 1));
        f0 = (int)f; a = f - f0; f1 = std::min(f0 + 1, (int)c.frames - 1);
    }
    const float* A = &c.data[(size_t)f0 * nb * 7];
    const float* B = &c.data[(size_t)f1 * nb * 7];
    for (size_t b = 0; b < nb; b++, A += 7, B += 7) {
        Vec4 qa(A[0], A[1], A[2], A[3]), qb(B[0], B[1], B[2], B[3]);
        if (qa.x * qb.x + qa.y * qb.y + qa.z * qb.z + qa.w * qb.w < 0) qb = qb * -1.0f;   // loop seam
        Vec4 qq = qa * (1 - a) + qb * a;
        Vec4& acc = q[b];
        if (acc.x * qq.x + acc.y * qq.y + acc.z * qq.z + acc.w * qq.w < 0) qq = qq * -1.0f;
        acc = acc + qq * w;
        t[b] += (Vec3(A[4], A[5], A[6]) * (1 - a) + Vec3(B[4], B[5], B[6]) * a) * w;
    }
    wsum += w;
}

Mat4 SkinPose::Bone(size_t b) const {
    Vec4 v = q[b];
    float l = sqrtf(v.x * v.x + v.y * v.y + v.z * v.z + v.w * v.w);
    if (l < 1e-6f || wsum <= 0) return Mat4::Identity();
    float x = v.x / l, y = v.y / l, z = v.z / l, w = v.w / l;
    Mat4 m = Mat4::Identity();   // row-vector form: the transpose of the column-vector rotation
    m.m[0][0] = 1 - 2 * (y * y + z * z); m.m[1][0] = 2 * (x * y - z * w);     m.m[2][0] = 2 * (x * z + y * w);
    m.m[0][1] = 2 * (x * y + z * w);     m.m[1][1] = 1 - 2 * (x * x + z * z); m.m[2][1] = 2 * (y * z - x * w);
    m.m[0][2] = 2 * (x * z - y * w);     m.m[1][2] = 2 * (y * z + x * w);     m.m[2][2] = 1 - 2 * (x * x + y * y);
    Vec3 tt = t[b] * (1.0f / wsum);
    m.m[3][0] = tt.x; m.m[3][1] = tt.y; m.m[3][2] = tt.z;
    return m;
}

void Renderer::DrawSkinned(int model, const Mat4* palette, const SkinDrawOpts& o) {
    if (model < 0 || model >= (int)skinModels.size()) return;
    const SkinModel& m = skinModels[model];
    SkinDraw d;
    d.model = model; d.o = o; d.palette = (u32)skinPalettes.size();
    for (size_t b = 0; b < m.bones.size(); b++) {
        const Mat4& w = palette[b];
        skinPalettes.push_back(Vec4(w.m[0][0], w.m[1][0], w.m[2][0], w.m[3][0]));
        skinPalettes.push_back(Vec4(w.m[0][1], w.m[1][1], w.m[2][1], w.m[3][1]));
        skinPalettes.push_back(Vec4(w.m[0][2], w.m[1][2], w.m[2][2], w.m[3][2]));
    }
    int pelvis = m.Bone("pelvis");
    if (o.radius > 0) d.center = o.center;
    else d.center = palette[pelvis >= 0 ? pelvis : 0].TransformPoint(pelvis >= 0 ? m.bones[pelvis].head : Vec3(0, 1, 0));
    skinDraws.push_back(d);
    stats_instances++;
}

// All palettes go up once per frame as one typed buffer (t13). Indexing a constant buffer per vertex
// is very slow under D3DMetal; a buffer load is not.
void Renderer::UploadSkinPalettes() {
    if (paletteSrv == kInvalid) paletteSrv = g_gfx.AllocSrvSlot();
    std::vector<Vec4> one(1, Vec4(0, 0, 0, 0));
    const std::vector<Vec4>& src = skinPalettes.empty() ? one : skinPalettes;
    UploadAlloc a = g_gfx.Upload(src.size() * sizeof(Vec4), 256);
    memcpy(a.cpu, src.data(), src.size() * sizeof(Vec4));
    g_gfx.WriteUploadBufferSrv(paletteSrv, a, (u32)src.size());
    g_gfx.tableTail[4] = paletteSrv;
}

// pass 0 main, 1 shadow cascade, 2 reflection
void Renderer::DrawSkinnedPass(int pass, int cascade) {
    if (skinDraws.empty()) return;
    if (skinDebug >= 2 || (skinDebug == 1 && pass != 0)) return;
    Gfx& g = g_gfx;
    auto* cl = g.cl;
    cl->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ID3D12PipelineState* current = nullptr;
    for (const SkinDraw& d : skinDraws) {
        if (pass == 1 && !d.o.shadow) continue;
        if (pass == 2 && !d.o.reflect) continue;
        const SkinModel& m = skinModels[d.model];
        if (pass == 1) {
            Vec4 c = cascadeVP[cascade].Transform(Vec4(d.center, 1));
            float mg = 1 + (d.o.radius > 0 ? d.o.radius : 1.2f) / cascadeRadius[cascade];
            if (fabsf(c.x) > mg || fabsf(c.y) > mg) continue;
        } else if (!cam.SphereVisible(d.center, d.o.radius > 0 ? d.o.radius : 1.3f) && pass == 0) continue;
        float camDist = Length(d.center - cam.pos);
        // hair detail: the quality preset times the automatic thinning; a slow GPU draws fewer, wider hairs and
        // hands over to the shells sooner, so the head reads the same while the strand cost falls
        float hq = Clamp(settings.hairDetail * hairAuto, 0.15f, 1.0f);
        bool nearStrands = pass == 0 && camDist < 3.0f + 11.0f * hq;
        // strand LOD: every hair within 2.5 m; past that a share falling with distance (hairs are stored in random
        // order, so any prefix is an even thinning) and each drawn hair counts for more coverage (mat.y), so the
        // head of hair stays as full while its cost falls with its size on screen
        float strandShare = Clamp(2.5f * hq / std::max(camDist, 0.1f), 0.1f, hq);
        D3D12_INDEX_BUFFER_VIEW ibv{m.ib.va, m.ib.size, DXGI_FORMAT_R32_UINT};
        cl->IASetIndexBuffer(&ibv);
        for (const SkinSubmesh& s : m.subs) {
            const SkinMaterial& mt = m.mats[s.material];
            if (pass != 0 && mt.kind == SK_EYE) continue;
            if (pass == 1 && (mt.kind == SK_HAIR && ((mt.flags >> 8) & 0xFF) == SS_BROWS)) continue;
            if (pass != 0 && (mt.flags & 0xB0)) continue;   // hair shells and strands: main view only
            {   // strands up close; past that the shells stand in for them. The beard's hairs (slot 0) only with a full beard
                u32 sl = (mt.flags >> 8) & 0xFF;
                bool beardOn = d.o.tint[SS_BODY].w < -1.05f;   // stubble alone reaches -1
                if (mt.flags & 0x80) { if (!nearStrands || (sl == SS_BODY && !beardOn)) continue; }
                else if (nearStrands && m.hasStrands[sl & 7] && (mt.flags & 0x30) && (sl != SS_BODY || beardOn)) continue;
            }
            if (d.o.hatOn && mt.kind == SK_HAIR && (mt.flags & 0x30)) continue;   // and none under a hat
            u32 variantBits = (mt.flags >> 16) & 7;
            if (variantBits && !(variantBits & (1u << d.o.variant))) continue;
            if (d.o.hideSlots & (1u << ((mt.flags >> 8) & 0xFF))) continue;
            bool twoSided = (mt.flags & 2) != 0;
            ID3D12PipelineState* pso = pass == 1 ? psoSkinShadow : (pass == 2 ? (twoSided ? psoSkinRefl2 : psoSkinRefl) : (twoSided ? psoSkin2 : psoSkin));
            if (pso != current) { cl->SetPipelineState(pso); current = pso; }
            u32 slot = (mt.flags >> 8) & 0xFF;
            SkinInstance inst;
            float flags = (float)((mt.flags & 1) | (mt.texB >= 0 ? 4 : 0) | (mt.flags & 8) | (mt.flags & 0xF0));   // 0x30: shell level, 0x40: roughness in albedo alpha, 0x80: strands
            inst.mat = Vec4((float)mt.kind, (mt.flags & 0x80) ? 1.0f / strandShare : mt.rough, d.o.flash, flags);
            inst.tint = slot < SS_COUNT ? d.o.tint[slot] : Vec4(1, 1, 1, 0);
            inst.extra = Vec4((float)d.palette, slot < SS_COUNT ? d.o.fabric[slot] : 0.0f, (float)(mt.flags >> 24) / 40.0f, d.o.hatOn ? m.crown.y - 0.05f : 0.0f);   // y fabric, z metres per uv, w hat band height (strands tuck under it)
            float il = 1.0f / std::max(mt.avgLuma, mt.kind == SK_HAIR ? 0.006f : 0.04f);   // shader re-dyes as tint * texel luma (hair: down to near-black brow strands)
            if (inst.tint.w > 0) { inst.tint.x *= il; inst.tint.y *= il; inst.tint.z *= il; }   // (skin: tint is hair colour + stubble)
            if (nearStrands && !(mt.flags & 0xB0) && slot == SS_HAIR && m.hasStrands[SS_HAIR] && mt.kind == SK_HAIR) inst.extra.w = -1;   // the cap under strands: deep under-hair
            UploadAlloc ia = g.Upload(sizeof inst, 16); memcpy(ia.cpu, &inst, sizeof inst);
            D3D12_VERTEX_BUFFER_VIEW vbv[2] = {{m.vb.va, m.vb.size, sizeof(SkinVertex)}, {ia.gpu, (UINT)sizeof inst, (UINT)sizeof inst}};
            cl->IASetVertexBuffers(0, 2, vbv);
            // per-draw maps go in t11/t12; the rest of the table is the pass's usual scene set
            u32 tA = mt.texA >= 0 ? m.tex[mt.texA].srv : whiteTex.srv;
            u32 tB = mt.texB >= 0 ? m.tex[mt.texB].srv : flatNrmTex.srv;
            u32 slots[13] = {heightTex.srv, biomeTex.srv, pass == 1 ? kInvalid : shadowMap.srv, noiseTex.srv, skyLut.srv,
                             kInvalid, kInvalid, kInvalid, g.tableTail[0], g.tableTail[1], tA, tB, paletteSrv};
            cl->SetGraphicsRootDescriptorTable(2, g.BindTable(slots, 13));
            u32 drawCount = s.count;
            if (mt.flags & 0x80) {
                drawCount = std::max(6u, (u32)(s.count / 6 * strandShare) * 6);
                // (instance already uploaded: the share goes in through mat.y, read by the strand vertex shader)
            }
            cl->DrawIndexedInstanced(drawCount, 1, s.first, 0, 0);
            stats_draws++;
        }
    }
    // restore the pass's normal table for whatever draws next
    if (pass == 0) cl->SetGraphicsRootDescriptorTable(2, sceneTable);
}
