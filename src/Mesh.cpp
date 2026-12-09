#include "Mesh.h"
#include <map>

void MeshBuilder::Tri(const Mat4& m, Vec3 a, Vec3 b, Vec3 c, const Vec3& col) { Tri(m, a, b, c, col, col, col); }

void MeshBuilder::Tri(const Mat4& m, Vec3 a, Vec3 b, Vec3 c, const Vec3& ca, const Vec3& cb, const Vec3& cc) {
    a = m.TransformPoint(a); b = m.TransformPoint(b); c = m.TransformPoint(c);
    Vec3 n = Normalize(Cross(c - a, b - a));   // outward for our CCW-authored faces
    // Left-handed, clockwise front faces: our geometry is authored CCW when viewed
    // from outside, so flip the order on emit.
    u32 i0 = AddVertex(a, n, ca, sway), i1 = AddVertex(c, n, cc, sway), i2 = AddVertex(b, n, cb, sway);
    idx.push_back(i0); idx.push_back(i1); idx.push_back(i2);
}

void MeshBuilder::Quad(const Mat4& m, Vec3 a, Vec3 b, Vec3 c, Vec3 d, const Vec3& col) {
    Tri(m, a, b, c, col);
    Tri(m, a, c, d, col);
}

void MeshBuilder::BoxMinMax(const Mat4& m, const Vec3& mn, const Vec3& mx, const Vec3& col) {
    Vec3 p[8];
    for (int i = 0; i < 8; i++) p[i] = Vec3(i & 1 ? mx.x : mn.x, i & 2 ? mx.y : mn.y, i & 4 ? mx.z : mn.z);
    // faces CCW from outside
    Quad(m, p[0], p[1], p[3], p[2], col);  // -z
    Quad(m, p[5], p[4], p[6], p[7], col);  // +z
    Quad(m, p[4], p[0], p[2], p[6], col);  // -x
    Quad(m, p[1], p[5], p[7], p[3], col);  // +x
    Quad(m, p[2], p[3], p[7], p[6], col);  // +y
    Quad(m, p[4], p[5], p[1], p[0], col);  // -y
}

void MeshBuilder::Box(const Mat4& m, const Vec3& h, const Vec3& col) { BoxMinMax(m, -h, h, col); }

void MeshBuilder::TaperedBox(const Mat4& m, Vec3 hb, Vec3 ht, float h, const Vec3& col) {
    Vec3 p[8];
    for (int i = 0; i < 8; i++) {
        Vec3 s = (i & 2) ? ht : hb;
        p[i] = Vec3(i & 1 ? s.x : -s.x, i & 2 ? h : 0, i & 4 ? s.z : -s.z);
    }
    Quad(m, p[0], p[1], p[3], p[2], col);
    Quad(m, p[5], p[4], p[6], p[7], col);
    Quad(m, p[4], p[0], p[2], p[6], col);
    Quad(m, p[1], p[5], p[7], p[3], col);
    Quad(m, p[2], p[3], p[7], p[6], col);
    Quad(m, p[4], p[5], p[1], p[0], col);
}

void MeshBuilder::Cylinder(const Mat4& m, float rb, float rt, float h, int seg, const Vec3& col, bool caps, float jitter, Rng* rng) {
    std::vector<Vec3> bot(seg), top(seg);
    for (int i = 0; i < seg; i++) {
        float a = TAU * i / seg;
        float jb = 1, jt = 1;
        if (rng && jitter > 0) { jb = 1 + rng->Range(-jitter, jitter); jt = 1 + rng->Range(-jitter, jitter); }
        bot[i] = Vec3(cosf(a) * rb * jb, 0, sinf(a) * rb * jb);
        top[i] = Vec3(cosf(a) * rt * jt, h, sinf(a) * rt * jt);
    }
    for (int i = 0; i < seg; i++) {
        int j = (i + 1) % seg;
        // outward-facing CCW: bot[i], top[i], top[j], bot[j] (viewed from outside, angle increasing is CCW from top)
        Quad(m, bot[j], top[j], top[i], bot[i], col);
        if (caps) {
            if (rt > 0) Tri(m, Vec3(0, h, 0), top[i], top[j], col);
            if (rb > 0) Tri(m, Vec3(0, 0, 0), bot[j], bot[i], col);
        }
    }
}

void MeshBuilder::Cone(const Mat4& m, float r, float h, int seg, const Vec3& col, float jitter, Rng* rng) {
    std::vector<Vec3> bot(seg);
    for (int i = 0; i < seg; i++) {
        float a = TAU * i / seg, j = 1;
        if (rng && jitter > 0) j = 1 + rng->Range(-jitter, jitter);
        bot[i] = Vec3(cosf(a) * r * j, (rng && jitter > 0) ? rng->Range(-jitter, jitter) * h * 0.3f : 0, sinf(a) * r * j);
    }
    Vec3 apex(0, h, 0);
    for (int i = 0; i < seg; i++) {
        int j = (i + 1) % seg;
        Tri(m, bot[j], apex, bot[i], col);
        Tri(m, Vec3(0, bot[i].y * 0.5f, 0), bot[j], bot[i], col * 0.7f);
    }
}

void MeshBuilder::Sphere(const Mat4& m, float r, int seg, int rings, const Vec3& col, float jitter, Rng* rng) {
    std::vector<Vec3> pts((rings + 1) * seg);
    for (int y = 0; y <= rings; y++)
        for (int x = 0; x < seg; x++) {
            float th = PI * y / rings, ph = TAU * x / seg;
            float rr = r;
            if (rng && jitter > 0 && y > 0 && y < rings) rr *= 1 + rng->Range(-jitter, jitter);
            pts[y * seg + x] = Vec3(sinf(th) * cosf(ph) * rr, cosf(th) * r, sinf(th) * sinf(ph) * rr);
        }
    for (int y = 0; y < rings; y++)
        for (int x = 0; x < seg; x++) {
            int x1 = (x + 1) % seg;
            Vec3 a = pts[y * seg + x], b = pts[y * seg + x1], c = pts[(y + 1) * seg + x1], d = pts[(y + 1) * seg + x];
            if (y == 0) Tri(m, a, d, c, col);
            else if (y == rings - 1) Tri(m, a, d, b, col);
            else Quad(m, a, d, c, b, col);
        }
}

void MeshBuilder::Icosphere(const Mat4& m, float r, int subdiv, const Vec3& col, float jitter, Rng* rng, Vec3 squash) {
    const float t = (1.0f + sqrtf(5.0f)) / 2.0f;
    std::vector<Vec3> P = {Vec3(-1, t, 0), Vec3(1, t, 0), Vec3(-1, -t, 0), Vec3(1, -t, 0), Vec3(0, -1, t), Vec3(0, 1, t),
                           Vec3(0, -1, -t), Vec3(0, 1, -t), Vec3(t, 0, -1), Vec3(t, 0, 1), Vec3(-t, 0, -1), Vec3(-t, 0, 1)};
    for (auto& p : P) p = Normalize(p);
    std::vector<int> F = {0, 11, 5, 0, 5, 1, 0, 1, 7, 0, 7, 10, 0, 10, 11, 1, 5, 9, 5, 11, 4, 11, 10, 2, 10, 7, 6, 7, 1, 8,
                          3, 9, 4, 3, 4, 2, 3, 2, 6, 3, 6, 8, 3, 8, 9, 4, 9, 5, 2, 4, 11, 6, 2, 10, 8, 6, 7, 9, 8, 1};
    for (int s = 0; s < subdiv; s++) {
        std::map<u64, int> mid;
        auto midpoint = [&](int a, int b) {
            u64 key = a < b ? ((u64)a << 32) | (u32)b : ((u64)b << 32) | (u32)a;
            auto it = mid.find(key);
            if (it != mid.end()) return it->second;
            P.push_back(Normalize((P[a] + P[b]) * 0.5f));
            return mid[key] = (int)P.size() - 1;
        };
        std::vector<int> nf;
        for (size_t i = 0; i < F.size(); i += 3) {
            int a = F[i], b = F[i + 1], c = F[i + 2];
            int ab = midpoint(a, b), bc = midpoint(b, c), ca = midpoint(c, a);
            int add[] = {a, ab, ca, b, bc, ab, c, ca, bc, ab, bc, ca};
            nf.insert(nf.end(), add, add + 12);
        }
        F.swap(nf);
    }
    for (auto& p : P) {
        float j = (rng && jitter > 0) ? 1 + rng->Range(-jitter, jitter) : 1;
        p = Vec3(p.x * squash.x, p.y * squash.y, p.z * squash.z) * (r * j);
    }
    // icosahedron faces above are CCW viewed from outside in a right-handed sense;
    // emit as (a, c, b) to match our winding convention.
    for (size_t i = 0; i < F.size(); i += 3) Tri(m, P[F[i]], P[F[i + 2]], P[F[i + 1]], col);
}

void MeshBuilder::Prism(const Mat4& m, float w, float h, float d, const Vec3& col) {
    // Roof: ridge along z. Base rectangle at y=0 (width w along x, depth d along z).
    float hw = w * 0.5f, hd = d * 0.5f;
    Vec3 a(-hw, 0, -hd), b(hw, 0, -hd), c(0, h, -hd), a2(-hw, 0, hd), b2(hw, 0, hd), c2(0, h, hd);
    Tri(m, a, b, c, col);              // front gable (-z)
    Tri(m, b2, a2, c2, col);           // back gable
    Quad(m, b, b2, c2, c, col * 0.92f);  // +x slope
    Quad(m, a2, a, c, c2, col * 0.92f);  // -x slope
}

void MeshBuilder::Append(const MeshBuilder& o, const Mat4& m) {
    u32 base = (u32)v.size();
    for (auto vv : o.v) {
        vv.pos = m.TransformPoint(vv.pos);
        vv.nrm = Normalize(m.TransformDir(vv.nrm));
        v.push_back(vv);
    }
    for (u32 i : o.idx) idx.push_back(base + i);
}

void MeshBuilder::SmoothNormals() {
    std::map<std::tuple<int, int, int>, Vec3> acc;
    auto key = [](const Vec3& p) { return std::make_tuple((int)floorf(p.x * 1000), (int)floorf(p.y * 1000), (int)floorf(p.z * 1000)); };
    for (auto& vv : v) acc[key(vv.pos)] += vv.nrm;
    for (auto& vv : v) vv.nrm = Normalize(acc[key(vv.pos)]);
}

float MeshBuilder::Radius() const {
    float r = 0;
    for (auto& vv : v) r = std::max(r, Length(vv.pos));
    return r;
}

void MeshBuilder::Surface(const Mat4& m, int nu, int nv, bool wrapU, const std::vector<Vec3>& ptsIn, const std::vector<Vec3>& cols, bool flip, bool twoSided) {
    std::vector<Vec3> P(ptsIn.size());
    for (size_t i = 0; i < P.size(); i++) P[i] = m.TransformPoint(ptsIn[i]);
    std::vector<Vec3> N(P.size(), Vec3(0, 0, 0));
    int cu = wrapU ? nu : nu - 1;
    auto at = [&](int u, int v) { return (u % nu) + v * nu; };
    std::vector<u32> tris;
    for (int v = 0; v + 1 < nv; v++)
        for (int u = 0; u < cu; u++) {
            int a = at(u, v), b = at(u, v + 1), c = at(u + 1, v + 1), d = at(u + 1, v);
            int t[6] = {a, b, c, a, c, d};
            if (flip) { std::swap(t[1], t[2]); std::swap(t[4], t[5]); }
            for (int k = 0; k < 6; k += 3) {
                Vec3 fn = Cross(P[t[k + 1]] - P[t[k]], P[t[k + 2]] - P[t[k]]);   // outward, area weighted
                for (int j = 0; j < 3; j++) { N[t[k + j]] += fn; tris.push_back((u32)t[k + j]); }
            }
        }
    // collapsed rings (poles): share one averaged normal
    for (int v = 0; v < nv; v++) {
        bool collapsed = true;
        for (int u = 1; u < nu && collapsed; u++) if (LengthSq(P[at(u, v)] - P[at(0, v)]) > 1e-10f) collapsed = false;
        if (!collapsed) continue;
        Vec3 s(0, 0, 0);
        for (int u = 0; u < nu; u++) s += N[at(u, v)];
        for (int u = 0; u < nu; u++) N[at(u, v)] = s;
    }
    u32 base = (u32)v.size();
    for (size_t i = 0; i < P.size(); i++) AddVertex(P[i], LengthSq(N[i]) > 1e-20f ? Normalize(N[i]) : Vec3(0, 1, 0), cols[i], sway);
    for (u32 t : tris) idx.push_back(base + t);
    if (twoSided) {
        u32 b2 = (u32)v.size();
        for (size_t i = 0; i < P.size(); i++) AddVertex(P[i], LengthSq(N[i]) > 1e-20f ? -Normalize(N[i]) : Vec3(0, -1, 0), cols[i] * 0.8f, sway);
        for (size_t i = 0; i < tris.size(); i += 3) { idx.push_back(b2 + tris[i]); idx.push_back(b2 + tris[i + 2]); idx.push_back(b2 + tris[i + 1]); }
    }
}

void MeshBuilder::Loft(const Mat4& m, const std::vector<LoftRing>& R, int seg, Vec3 wRef, float a0, float a1, bool twoSided) {
    int nv = (int)R.size();
    if (nv < 2) return;
    bool wrap = fabsf(a1 - a0 - TAU) < 1e-3f;
    int nu = wrap ? seg : seg + 1;
    std::vector<Vec3> pts, cols;
    pts.reserve(nu * nv); cols.reserve(nu * nv);
    Vec3 prevW = wRef, prevT(0, 0, 0);
    for (int v = 0; v < nv; v++) {
        Vec3 t = R[std::min(v + 1, nv - 1)].c - R[std::max(v - 1, 0)].c;
        if (LengthSq(t) < 1e-12f) t = LengthSq(prevT) > 0 ? prevT : Vec3(0, 1, 0);
        t = Normalize(t);
        // folded profiles (hat creases) reverse the path: keep the ring frame from flipping
        if (LengthSq(prevT) > 0 && Dot(t, prevT) < 0) t = -t;
        prevT = t;
        Vec3 w = wRef - t * Dot(wRef, t);
        if (LengthSq(w) < 1e-8f) w = prevW - t * Dot(prevW, t);
        w = Normalize(w); prevW = w;
        Vec3 uax = Cross(t, w);
        const LoftRing& r = R[v];
        float e = 2.0f / std::max(r.sq, 0.5f);
        for (int u = 0; u < nu; u++) {
            float a = a0 + (a1 - a0) * u / (float)seg;
            float ca = cosf(a), sa = sinf(a);
            float cu = (ca < 0 ? -1.0f : 1.0f) * powf(fabsf(ca), e), su = (sa < 0 ? -1.0f : 1.0f) * powf(fabsf(sa), e);
            pts.push_back(r.c + uax * (cu * r.ru) + w * (su * (sa > 0 ? r.rwPos : r.rwNeg)));
            cols.push_back(r.col);
        }
    }
    Surface(m, nu, nv, wrap, pts, cols, false, twoSided);
}

void MeshBuilder::Ellipsoid(const Mat4& m, const Vec3& rad, int seg, int rings, const Vec3& col) {
    std::vector<LoftRing> R;
    for (int i = 0; i <= rings; i++) {
        float th = PI * i / rings;
        float s = sinf(th);
        R.push_back(LoftRing(Vec3(0, -cosf(th) * rad.y, 0), s * rad.x, s * rad.z, s * rad.z, 2.0f, col));
    }
    Loft(m, R, seg);
}

float MeshBuilder::SignedVolume() const {
    double s = 0;
    for (size_t i = 0; i + 2 < idx.size(); i += 3) {
        Vec3 a = v[idx[i]].pos, b = v[idx[i + 1]].pos, c = v[idx[i + 2]].pos;
        s += Dot(a, Cross(b, c));
    }
    return (float)(s / 6.0);
}
