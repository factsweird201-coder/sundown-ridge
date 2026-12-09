// Procedural low-poly mesh construction.
#pragma once
#include "Common.h"

struct Vertex {
    Vec3 pos;
    Vec3 nrm;
    u32 color;   // RGBA8: rgb albedo, a = wind sway weight
};

inline u32 PackColor(const Vec3& c, float a = 0) {
    auto b = [](float v) { return (u32)(Saturate(v) * 255.0f + 0.5f); };
    return b(c.x) | (b(c.y) << 8) | (b(c.z) << 16) | (b(a) << 24);
}

// One cross-section of a lofted (generalised cylinder) surface.  The ring lies in the
// plane through c perpendicular to the path; u is the side axis, w the "front" axis.
struct LoftRing {
    Vec3 c;
    float ru = 0.1f;          // half-width along u (side)
    float rwPos = 0.1f;       // reach along +w (front / top)
    float rwNeg = 0.1f;       // reach along -w (back / bottom)
    float sq = 2.0f;          // superellipse exponent: 2 ellipse, >2 boxier
    Vec3 col{1, 1, 1};
    LoftRing() {}
    LoftRing(const Vec3& c_, float ru_, float rf, float rb, float sq_ = 2.0f, Vec3 col_ = Vec3(1)) : c(c_), ru(ru_), rwPos(rf), rwNeg(rb), sq(sq_), col(col_) {}
};

struct MeshBuilder {
    std::vector<Vertex> v;
    std::vector<u32> idx;
    float sway = 0;            // default sway weight written to vertex alpha
    bool flat = true;          // faceted normals

    void Clear() { v.clear(); idx.clear(); }
    u32 AddVertex(const Vec3& p, const Vec3& n, const Vec3& c, float a) { v.push_back({p, n, PackColor(c, a)}); return (u32)v.size() - 1; }
    void Tri(const Mat4& m, Vec3 a, Vec3 b, Vec3 c, const Vec3& col);
    void Tri(const Mat4& m, Vec3 a, Vec3 b, Vec3 c, const Vec3& ca, const Vec3& cb, const Vec3& cc);
    void Quad(const Mat4& m, Vec3 a, Vec3 b, Vec3 c, Vec3 d, const Vec3& col);
    void Box(const Mat4& m, const Vec3& half, const Vec3& col);                        // centred at origin of m
    void BoxMinMax(const Mat4& m, const Vec3& mn, const Vec3& mx, const Vec3& col);
    void TaperedBox(const Mat4& m, Vec3 halfBottom, Vec3 halfTop, float h, const Vec3& col);  // from y=0 to y=h
    void Cylinder(const Mat4& m, float rBottom, float rTop, float h, int seg, const Vec3& col, bool caps = true, float jitter = 0, Rng* rng = nullptr);
    void Cone(const Mat4& m, float r, float h, int seg, const Vec3& col, float jitter = 0, Rng* rng = nullptr);
    void Sphere(const Mat4& m, float r, int seg, int rings, const Vec3& col, float jitter = 0, Rng* rng = nullptr);
    void Icosphere(const Mat4& m, float r, int subdiv, const Vec3& col, float jitter = 0, Rng* rng = nullptr, Vec3 squash = Vec3(1));
    void Prism(const Mat4& m, float w, float h, float d, const Vec3& col);   // triangular roof prism, base at y=0
    void Append(const MeshBuilder& o, const Mat4& m);
    // Smooth indexed surface from a grid of points. Outward side follows the
    // convention: u around (from +x toward +z), v along +y.  wrapU closes the seam.
    void Surface(const Mat4& m, int nu, int nv, bool wrapU, const std::vector<Vec3>& pts, const std::vector<Vec3>& cols, bool flip = false, bool twoSided = false);
    // Lofts smooth rings along a path. wRef picks the ring's front axis. a0..a1 limits the
    // sweep (open surfaces should be twoSided). Zero-radius end rings make rounded caps.
    void Loft(const Mat4& m, const std::vector<LoftRing>& rings, int seg, Vec3 wRef = Vec3(0, 0, 1), float a0 = 0, float a1 = 6.2831853f, bool twoSided = false);
    // Ellipsoid with smooth normals, cheap helper for joints and blobs.
    void Ellipsoid(const Mat4& m, const Vec3& radii, int seg, int rings, const Vec3& col);
    float SignedVolume() const;
    void SmoothNormals();      // averaged normals per shared position (used for blobs)
    float Radius() const;
};

struct GpuMesh {
    u32 vbOffset = 0, ibOffset = 0;   // offsets into the renderer's big buffers (in elements)
    u32 indexCount = 0;
    float radius = 1;
    std::string name;
};
