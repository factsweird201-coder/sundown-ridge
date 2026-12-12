// Procedurally modelled and animated people, horses and wildlife.
// Every body part is a smooth lofted or sculpted mesh authored at real size and
// hung on a rigid joint hierarchy (no skinning): overlapping rounded ends hide
// the joints.  Vertex colours hold baked detail (lips, brows, countershading),
// multiplied by the per-draw tint (skin, cloth or coat colour).
#include "Characters.h"
#include <functional>

Characters g_chars;

namespace {
Mat4 T(const Vec3& v) { return Mat4::Translation(v); }
Mat4 S(const Vec3& v) { return Mat4::Scale(v); }
Mat4 RX(float a) { return Mat4::RotationX(a); }
Mat4 RY(float a) { return Mat4::RotationY(a); }
Mat4 RZ(float a) { return Mat4::RotationZ(a); }
// child joint frame: rotate locally, then offset within the parent
Mat4 Joint(const Mat4& parent, const Vec3& offset, float rx, float ry = 0, float rz = 0) { return RZ(rz) * RX(rx) * RY(ry) * T(offset) * parent; }

const Mat4 I4 = Mat4::Identity();
using Rings = std::vector<LoftRing>;

float Sign(float x) { return x < 0 ? -1.0f : 1.0f; }
float Sm(float e0, float e1, float x) { float t = Saturate((x - e0) / (e1 - e0)); return t * t * (3 - 2 * t); }
float G(float x, float w) { return expf(-(x * x) / (w * w)); }

LoftRing Rg(float x, float y, float z, float ru, float rf, float rb, float sq = 2.0f, Vec3 col = Vec3(1)) { return LoftRing(Vec3(x, y, z), ru, rf, rb, sq, col); }
LoftRing Rg(const Vec3& c, float ru, float rf, float rb, float sq = 2.0f, Vec3 col = Vec3(1)) { return LoftRing(c, ru, rf, rb, sq, col); }

// Rounded caps: quarter-circle profile from the end ring to a point.
void CapStart(Rings& R, float depth, int n = 3) {
    LoftRing e = R.front();
    Vec3 d = Normalize(R[0].c - R[1].c);
    Rings pre;
    for (int k = n; k >= 1; k--) {
        float a = (float)k / n * PI * 0.5f, s = k == n ? 0.0f : cosf(a);
        LoftRing q = e; q.ru *= s; q.rwPos *= s; q.rwNeg *= s; q.c = e.c + d * (depth * sinf(a));
        pre.push_back(q);
    }
    R.insert(R.begin(), pre.begin(), pre.end());
}
void CapEnd(Rings& R, float depth, int n = 3) {
    size_t m = R.size();
    LoftRing e = R[m - 1];
    Vec3 d = Normalize(R[m - 1].c - R[m - 2].c);
    for (int k = 1; k <= n; k++) {
        float a = (float)k / n * PI * 0.5f, s = k == n ? 0.0f : cosf(a);
        LoftRing q = e; q.ru *= s; q.rwPos *= s; q.rwNeg *= s; q.c = e.c + d * (depth * sinf(a));
        R.push_back(q);
    }
}

Vec3 Unpack(u32 c) { return Vec3((c & 255) / 255.0f, ((c >> 8) & 255) / 255.0f, ((c >> 16) & 255) / 255.0f); }
// Multiplies vertex colours from index `from` on by f(position, normal).
void Recolor(MeshBuilder& mb, size_t from, const std::function<Vec3(const Vec3&, const Vec3&)>& f) {
    for (size_t i = from; i < mb.v.size(); i++) {
        Vertex& v = mb.v[i];
        float a = ((v.color >> 24) & 255) / 255.0f;
        v.color = PackColor(Unpack(v.color) * f(v.pos, v.nrm), a);
    }
}

// Sets vertex alpha from index `from` on (hair coverage: 0.62 + 0.3 * coverage).
void SetAlpha(MeshBuilder& mb, size_t from, const std::function<float(const Vec3&)>& f) {
    for (size_t i = from; i < mb.v.size(); i++) {
        Vertex& v = mb.v[i];
        v.color = PackColor(Unpack(v.color), f(v.pos));
    }
}

int Add(Renderer& r, MeshBuilder& mb, const char* name) {
    float vol = mb.SignedVolume();
    if (vol < -1e-6f) LOG("warning: mesh %s is inside out (volume %.5f)", name, vol);
    int id = r.AddMesh(mb, name);
    mb.Clear();
    return id;
}

// ------------------------------------------------------------------ head sculpt
// Unit direction d on the head ellipsoid -> sculpted surface point (head joint frame).
const Vec3 kHeadC(0, 0.155f, 0.006f), kHeadA(0.091f, 0.117f, 0.103f);
Vec3 HeadPoint(const Vec3& d, float extra) {
    Vec3 q(d.x * kHeadA.x, d.y * kHeadA.y, d.z * kHeadA.z);
    float jaw = Sm(0.05f, -0.85f, d.y);
    q.x *= (1 - 0.19f * jaw) * (1 + 0.05f * Sm(0.0f, 0.7f, d.y));
    q.x += Sign(d.x) * 0.006f * G(d.y + 0.58f, 0.2f) * G(d.z + 0.15f, 0.45f);    // mandible angle: square jaw
    if (d.z > 0) q.z *= 1 - 0.07f * d.z * d.z * d.z;                        // flatter face
    q.z += 0.016f * G(d.y + 0.74f, 0.22f) * G(d.x, 0.42f) * Saturate(d.z * 2);   // chin
    q.z -= 0.012f * Saturate(-d.z) * G(d.y - 0.15f, 0.55f);               // occiput
    q.y -= 0.008f * jaw * Saturate(-d.z * 2);                               // jaw under-line
    float front = Saturate((d.z - 0.55f) * 3);
    float disp = 0.009f * G(d.y - 0.27f, 0.08f) * G(d.x, 0.55f) * front;    // brow ridge
    disp -= 0.003f * G(d.y - 0.2f, 0.05f) * G(d.x, 0.08f) * front;           // brow furrow between the eyes
    for (int s = -1; s <= 1; s += 2) {
        disp -= 0.006f * G(sqrtf((d.x - s * 0.34f) * (d.x - s * 0.34f) + (d.y - 0.13f) * (d.y - 0.13f)), 0.2f) * front;   // eye sockets
        disp += 0.006f * G(d.x - s * 0.56f, 0.18f) * G(d.y + 0.02f, 0.15f) * Saturate(d.z * 1.5f);                         // cheekbones
        float fl = s * d.x - (0.2f + (-0.25f - d.y) * 0.25f);                                                         // nasolabial fold
        disp -= 0.0022f * G(fl, 0.035f) * G(d.y + 0.37f, 0.14f) * front;
        disp += 0.0018f * G(fl - 0.07f, 0.06f) * G(d.y + 0.33f, 0.12f) * front;
    }
    disp += 0.005f * G(d.y + 0.47f, 0.07f) * G(d.x, 0.22f) * front;         // lips
    disp -= 0.004f * G(d.y + 0.455f, 0.022f) * G(d.x, 0.2f) * front;        // mouth line
    Vec3 n = Normalize(Vec3(d.x / kHeadA.x, d.y / kHeadA.y, d.z / kHeadA.z));
    return kHeadC + q + n * (disp + extra);
}
Vec3 HeadDir(int u, int v, int nu, int nv) {
    float lat = -PI * 0.5f + PI * v / (nv - 1), ph = TAU * u / nu;
    return Vec3(cosf(lat) * cosf(ph), sinf(lat), cosf(lat) * sinf(ph));
}
// Builds a head-shaped shell. offset(d) returns the extra radius at a direction.
void HeadShell(MeshBuilder& mb, int nu, int nv, const std::function<float(const Vec3&)>& offset, const std::function<Vec3(const Vec3&)>& color) {
    std::vector<Vec3> pts, cols;
    for (int v = 0; v < nv; v++)
        for (int u = 0; u < nu; u++) {
            Vec3 d = HeadDir(u, v, nu, nv);
            pts.push_back(HeadPoint(d, offset(d)));
            cols.push_back(color(d));
        }
    mb.Surface(I4, nu, nv, true, pts, cols);
}

// A finger: three segments curling toward the palm (-s x).
void Finger(MeshBuilder& mb, Vec3 p, float len, float rad, float curl, float s, float spread) {
    Rings R;
    float ang = 0.1f;
    R.push_back(Rg(p, rad, rad, rad));
    for (int k = 1; k <= 3; k++) {
        ang += curl;
        Vec3 dir = Normalize(Vec3(-s * sinf(ang), -cosf(ang), spread));
        p = p + dir * (len / 3);
        float rr = rad * (1 - 0.1f * k);
        R.push_back(Rg(p, rr, rr, rr));
    }
    CapStart(R, rad * 0.6f, 2);
    CapEnd(R, rad * 0.9f, 2);
    mb.Loft(I4, R, 6, Vec3(0, 0, 1));
}
}  // namespace

// ===================================================================== people
void Characters::BuildHuman(Renderer& r) {
    MeshBuilder mb;
    {   // thigh: hip joint at origin, hangs to the knee (-0.45)
        Rings R = {Rg(0, 0.03f, 0, 0.074f, 0.078f, 0.074f), Rg(0, -0.02f, 0.004f, 0.087f, 0.09f, 0.085f), Rg(0, -0.12f, 0.008f, 0.084f, 0.088f, 0.08f),
                   Rg(0, -0.26f, 0.005f, 0.071f, 0.075f, 0.068f), Rg(0, -0.40f, 0, 0.06f, 0.062f, 0.058f), Rg(0, -0.47f, 0, 0.056f, 0.06f, 0.055f)};
        CapStart(R, 0.06f); CapEnd(R, 0.04f);
        mb.Loft(I4, R, 12);
        H.thigh = Add(r, mb, "h_thigh");
    }
    {   // shin with calf
        Rings R = {Rg(0, 0.02f, 0, 0.056f, 0.06f, 0.055f), Rg(0, -0.04f, 0, 0.055f, 0.058f, 0.06f), Rg(0, -0.13f, 0, 0.054f, 0.05f, 0.07f),
                   Rg(0, -0.24f, 0, 0.048f, 0.045f, 0.06f), Rg(0, -0.36f, 0, 0.04f, 0.04f, 0.045f), Rg(0, -0.43f, 0, 0.037f, 0.038f, 0.04f)};
        CapStart(R, 0.05f); CapEnd(R, 0.03f);
        mb.Loft(I4, R, 12);
        H.shin = Add(r, mb, "h_shin");
    }
    {   // cowboy boot: shaft (authored upward, folding into an inner lip), pointed foot, heel and sole
        Rings shaft = {Rg(0, -0.02f, 0, 0.045f, 0.05f, 0.05f), Rg(0, 0.04f, 0, 0.047f, 0.05f, 0.052f), Rg(0, 0.12f, 0, 0.05f, 0.052f, 0.054f),
                       Rg(0, 0.2f, 0, 0.053f, 0.057f, 0.057f), Rg(0, 0.212f, 0, 0.05f, 0.054f, 0.054f), Rg(0, 0.19f, 0, 0.043f, 0.046f, 0.046f, 2, Vec3(0.5f))};
        CapStart(shaft, 0.02f, 2);
        mb.Loft(I4, shaft, 12);
        Rings foot = {Rg(0, -0.03f, -0.06f, 0.04f, 0.035f, 0.03f, 2.6f), Rg(0, -0.03f, -0.02f, 0.045f, 0.045f, 0.035f, 2.6f), Rg(0, -0.035f, 0.04f, 0.046f, 0.04f, 0.03f, 2.6f),
                      Rg(0, -0.04f, 0.10f, 0.044f, 0.03f, 0.025f, 2.6f), Rg(0, -0.045f, 0.16f, 0.036f, 0.022f, 0.02f, 2.5f), Rg(0, -0.048f, 0.20f, 0.022f, 0.015f, 0.015f, 2.2f)};
        CapStart(foot, 0.018f); CapEnd(foot, 0.018f);
        mb.Loft(I4, foot, 12, Vec3(0, 1, 0));
        mb.BoxMinMax(I4, Vec3(-0.032f, -0.078f, -0.075f), Vec3(0.032f, -0.055f, -0.02f), Vec3(0.45f));   // heel
        mb.BoxMinMax(I4, Vec3(-0.038f, -0.07f, -0.02f), Vec3(0.038f, -0.06f, 0.19f), Vec3(0.45f));       // sole
        mb.Cylinder(RZ(PI / 2) * T(Vec3(0.012f, -0.04f, -0.085f)), 0.012f, 0.012f, 0.024f, 8, Vec3(0.9f)); // spur rowel
        H.boot = Add(r, mb, "h_boot");
    }
    {   // pelvis (hips frame)
        Rings R = {Rg(0, -0.12f, 0, 0.12f, 0.08f, 0.09f, 2.3f), Rg(0, -0.06f, 0, 0.165f, 0.10f, 0.115f, 2.3f), Rg(0, 0.02f, 0, 0.17f, 0.10f, 0.12f, 2.3f),
                   Rg(0, 0.10f, 0, 0.162f, 0.10f, 0.105f, 2.3f), Rg(0, 0.16f, 0, 0.155f, 0.10f, 0.10f, 2.3f)};
        CapStart(R, 0.035f); CapEnd(R, 0.02f);
        mb.Loft(I4, R, 16);
        H.pelvis = Add(r, mb, "h_pelvis");
    }
    {   // torso (spine frame): waist, chest, squared shoulders, neck base
        Rings R = {Rg(0, 0.04f, 0, 0.15f, 0.098f, 0.098f, 2.4f), Rg(0, 0.16f, 0, 0.152f, 0.10f, 0.095f, 2.4f), Rg(0, 0.28f, 0, 0.163f, 0.115f, 0.098f, 2.5f),
                   Rg(0, 0.40f, 0, 0.182f, 0.122f, 0.104f, 2.6f), Rg(0, 0.50f, 0, 0.198f, 0.112f, 0.102f, 2.9f), Rg(0, 0.555f, 0, 0.192f, 0.097f, 0.094f, 3.1f),
                   Rg(0, 0.592f, 0, 0.145f, 0.08f, 0.078f, 2.6f), Rg(0, 0.625f, 0, 0.08f, 0.06f, 0.058f), Rg(0, 0.64f, 0, 0.066f, 0.055f, 0.055f)};
        CapStart(R, 0.03f); CapEnd(R, 0.015f, 2);
        mb.Loft(I4, R, 18);
        // shirt placket and buttons
        const float bz[5] = {0.106f, 0.116f, 0.121f, 0.118f, 0.101f};
        for (int k = 0; k < 5; k++) mb.Ellipsoid(T(Vec3(0, 0.2f + k * 0.085f, bz[k])), Vec3(0.006f, 0.006f, 0.004f), 6, 4, Vec3(0.75f));
        Rings Co = {Rg(0, 0.6f, -0.004f, 0.083f, 0.085f, 0.08f), Rg(0, 0.64f, -0.004f, 0.076f, 0.077f, 0.074f), Rg(0, 0.69f, -0.008f, 0.075f, 0.074f, 0.074f, 2, Vec3(0.92f))};
        mb.Loft(I4, Co, 18, Vec3(0, 0, 1), PI / 2 + 0.22f, PI / 2 - 0.22f + TAU, true);
        H.torso = Add(r, mb, "h_torso");
    }
    {   // open-front coat body with a stand collar (spine frame)
        float gap = 0.30f;
        Rings R = {Rg(0, -0.02f, 0, 0.172f, 0.122f, 0.125f, 2.4f), Rg(0, 0.10f, 0, 0.17f, 0.12f, 0.12f, 2.4f), Rg(0, 0.24f, 0, 0.178f, 0.13f, 0.118f, 2.5f),
                   Rg(0, 0.38f, 0, 0.198f, 0.138f, 0.124f, 2.6f), Rg(0, 0.50f, 0, 0.222f, 0.13f, 0.124f, 3.0f), Rg(0, 0.56f, 0, 0.218f, 0.114f, 0.114f, 3.3f),
                   Rg(0, 0.60f, 0, 0.165f, 0.094f, 0.094f, 2.6f), Rg(0, 0.635f, 0, 0.10f, 0.085f, 0.085f), Rg(0, 0.675f, 0, 0.108f, 0.098f, 0.098f)};
        mb.Loft(I4, R, 20, Vec3(0, 0, 1), PI / 2 + gap, PI / 2 - gap + TAU, true);
        H.coat = Add(r, mb, "h_coat");
        // duster tails, hanging from the waist (pivot frame at spine origin), split at front and back
        auto tail = [&](float a0, float a1) {
            Rings T2 = {Rg(0, -0.80f, 0, 0.27f, 0.20f, 0.24f, 2.2f, Vec3(0.92f)), Rg(0, -0.55f, 0, 0.235f, 0.17f, 0.20f, 2.2f), Rg(0, -0.30f, 0, 0.20f, 0.145f, 0.165f, 2.2f),
                        Rg(0, -0.10f, 0, 0.178f, 0.128f, 0.135f, 2.3f), Rg(0, 0.02f, 0, 0.172f, 0.122f, 0.125f, 2.4f)};
            mb.Loft(I4, T2, 10, Vec3(0, 0, 1), a0, a1, true);
        };
        tail(-PI / 2 + 0.03f, PI / 2 - gap);  H.tailR = Add(r, mb, "h_tailR");
        tail(PI / 2 + gap, PI * 1.5f - 0.03f); H.tailL = Add(r, mb, "h_tailL");
        // sheepskin collar and lapels: a thick flattened tube following the coat opening round the neck
        std::vector<Vec3> ctrl = {Vec3(-0.064f, 0.30f, 0.13f), Vec3(-0.07f, 0.42f, 0.137f), Vec3(-0.085f, 0.53f, 0.125f), Vec3(-0.108f, 0.61f, 0.075f),
                                  Vec3(-0.118f, 0.655f, -0.005f), Vec3(-0.085f, 0.675f, -0.078f), Vec3(0, 0.682f, -0.1f)};
        for (int k = (int)ctrl.size() - 2; k >= 0; k--) ctrl.push_back(Vec3(-ctrl[k].x, ctrl[k].y, ctrl[k].z));
        auto cr = [&](float t) {   // Catmull-Rom through the control points
            float f = t * (ctrl.size() - 1); int i = std::min((int)f, (int)ctrl.size() - 2); float x = f - i;
            Vec3 p0 = ctrl[std::max(i - 1, 0)], p1 = ctrl[i], p2 = ctrl[i + 1], p3 = ctrl[std::min(i + 2, (int)ctrl.size() - 1)];
            return ((p1 * 2.0f) + (p2 - p0) * x + (p0 * 2.0f - p1 * 5.0f + p2 * 4.0f - p3) * (x * x) + (p1 * 3.0f - p0 - p2 * 3.0f + p3) * (x * x * x)) * 0.5f;
        };
        const int cv = 40, cu = 10;
        std::vector<Vec3> pts, cols;
        for (int v = 0; v < cv; v++) {
            float t = (float)v / (cv - 1);
            Vec3 p = cr(t), tg = Normalize(cr(std::min(t + 0.01f, 1.0f)) - cr(std::max(t - 0.01f, 0.0f)));
            Vec3 o = Normalize(Vec3(p.x, 0, p.z) + Vec3(0, 0.0001f, 0));
            Vec3 b = Normalize(Cross(tg, o)); o = Normalize(Cross(b, tg));
            float back = G(t - 0.5f, 0.22f);
            float endS = Sm(0.0f, 0.06f, t) * Sm(1.0f, 0.94f, t);
            float thick = (0.019f + 0.006f * back) * endS, wide = (0.042f - 0.008f * back) * Lerp(0.3f, 1.0f, endS);
            p = p + o * 0.014f;
            for (int u = 0; u < cu; u++) {
                float a = TAU * u / cu;
                pts.push_back(p + o * (cosf(a) * thick) + b * (sinf(a) * wide));
                cols.push_back(Vec3(1.0f));
            }
        }
        mb.Surface(I4, cu, cv, true, pts, cols, false, true);
        H.collar = Add(r, mb, "h_collar");
    }
    {   // waist belt with buckle (spine frame); baked 0.42 leather, buckle 1.0 (brass after tint)
        Rings R = {Rg(0, 0.118f, 0, 0.157f, 0.105f, 0.103f, 2.4f, Vec3(0.42f)), Rg(0, 0.121f, 0, 0.161f, 0.109f, 0.107f, 2.4f, Vec3(0.42f)),
                   Rg(0, 0.163f, 0, 0.161f, 0.109f, 0.107f, 2.4f, Vec3(0.42f)), Rg(0, 0.166f, 0, 0.157f, 0.105f, 0.103f, 2.4f, Vec3(0.42f))};
        mb.Loft(I4, R, 18);
        mb.BoxMinMax(I4, Vec3(-0.026f, 0.124f, 0.104f), Vec3(0.026f, 0.16f, 0.114f), Vec3(1.0f));
        H.belt = Add(r, mb, "h_belt");
        // slung gun belt (hips frame): a wide cartridge belt, sewn double with a rolled top and bottom edge, a stitched
        // loop for every round from one front hip round the back to the other, and a big oval buckle plate at the front
        Mat4 tilt = RZ(-0.1f) * T(Vec3(0, 0.05f, 0));
        const float RX_ = 0.177f, RZF = 0.114f, RZB = 0.125f;
        auto band = [&](float y0, float y1, float out, float shade) {
            Rings G = {Rg(0, y0, 0, RX_ - 0.004f + out, RZF - 0.004f + out, RZB - 0.004f + out, 2.3f, Vec3(shade)),
                       Rg(0, y0 + 0.002f, 0, RX_ + out, RZF + out, RZB + out, 2.3f, Vec3(shade)),
                       Rg(0, y1 - 0.002f, 0, RX_ + out, RZF + out, RZB + out, 2.3f, Vec3(shade)),
                       Rg(0, y1, 0, RX_ - 0.004f + out, RZF - 0.004f + out, RZB - 0.004f + out, 2.3f, Vec3(shade))};
            mb.Loft(tilt, G, 40);
        };
        band(-0.029f, 0.03f, 0.0f, 0.5f);                                  // the belt itself, ~6 cm
        band(-0.031f, -0.025f, 0.0025f, 0.36f);                            // rolled, darker stitched edges
        band(0.026f, 0.032f, 0.0025f, 0.36f);
        auto onBelt = [&](float a, float out, Vec3& c, float& yaw) {        // a point on the belt oval and its outward heading
            float rz = sinf(a) > 0 ? RZF : RZB;
            c = Vec3(cosf(a) * (RX_ + out), 0, sinf(a) * (rz + out));
            yaw = atan2f(sinf(a) / rz, cosf(a) / RX_);
        };
        std::vector<float> loopsA;
        for (float a = PI * 0.5f + 0.42f; a < PI * 2.5f - 0.42f; a += 0.0175f / 0.155f) loopsA.push_back(a);   // ~1.75 cm pitch
        for (float a : loopsA) {
            Vec3 c; float yaw; onBelt(a, 0.0098f, c, yaw);
            mb.Box(RY(-yaw) * T(c + Vec3(0, -0.007f, 0)) * tilt, Vec3(0.0017f, 0.019f, 0.0072f), Vec3(0.44f));   // the loop, over the round
        }
        H.gunbelt = Add(r, mb, "h_gunbelt");
        int ki = 0;
        for (float a : loopsA) {                                            // tarnished brass rounds in the loops, only the tops showing
            Vec3 c; float yaw; onBelt(a, 0.0045f, c, yaw);
            Mat4 m = T(c + Vec3(0, -0.017f, 0)) * tilt;
            float h = fmodf(ki++ * 0.618034f, 1.0f);
            mb.Cylinder(m, 0.0045f, 0.0045f, 0.034f, 7, Vec3(0.6f, 0.46f, 0.24f) * (0.82f + 0.3f * h), true);
            mb.Cylinder(T(Vec3(0, 0.034f, 0)) * m, 0.0043f, 0.0016f, 0.0085f, 7, Vec3(0.3f, 0.3f, 0.31f), true);
        }
        {   // the buckle: an oval brass plate with a raised rim and a worn boss in the middle
            Vec3 c; float yaw; onBelt(PI * 0.5f, 0.004f, c, yaw);
            Mat4 m = RX(PI * 0.5f) * T(c) * tilt;
            Vec3 brass(0.64f, 0.49f, 0.25f);
            mb.Cylinder(S(Vec3(1.0f, 1, 0.72f)) * m, 0.04f, 0.038f, 0.006f, 24, brass, true);
            mb.Cylinder(S(Vec3(1.0f, 1, 0.72f)) * T(Vec3(0, 0.0045f, 0)) * m, 0.034f, 0.031f, 0.0035f, 24, brass * 0.9f, true);
            mb.Ellipsoid(S(Vec3(1.0f, 1, 0.72f)) * T(Vec3(0, 0.006f, 0)) * m, Vec3(0.017f, 0.004f, 0.017f), 14, 6, brass * 1.08f);
            for (int sd = -1; sd <= 1; sd += 2) {
                Vec3 rc; float ry; onBelt(PI * 0.5f + sd * 0.33f, 0.0015f, rc, ry);
                mb.Sphere(T(rc + Vec3(0, 0.014f, 0)) * tilt, 0.0032f, 8, 4, brass);
                mb.Sphere(T(rc + Vec3(0, -0.014f, 0)) * tilt, 0.0032f, 8, 4, brass);
            }
        }
        H.gunbeltBrass = Add(r, mb, "h_gunbelt_brass");
        {   // a possibles pouch for the off hip: stitched box with a domed flap and a brass stud; hips frame, origin at the belt
            Vec3 lc(0.62f);
            Rings P = {Rg(0, -0.115f, 0, 0.016f, 0.034f, 0.034f, 3.2f, lc), Rg(0, -0.108f, 0, 0.021f, 0.04f, 0.04f, 3.2f, lc),
                       Rg(0, -0.03f, 0, 0.023f, 0.042f, 0.042f, 3.2f, lc), Rg(0, 0.0f, 0, 0.021f, 0.04f, 0.04f, 3.2f, lc)};
            CapStart(P, 0.004f, 2); CapEnd(P, 0.003f, 2);
            mb.Loft(I4, P, 16);
            Rings F = {Rg(0.004f, -0.062f, 0, 0.004f, 0.043f, 0.043f, 3.0f, lc * 0.85f), Rg(0.003f, -0.058f, 0, 0.022f, 0.045f, 0.045f, 3.0f, lc * 0.85f),
                       Rg(0, 0.0f, 0, 0.025f, 0.044f, 0.044f, 3.0f, lc * 0.85f), Rg(0, 0.006f, 0, 0.022f, 0.04f, 0.04f, 3.0f, lc * 0.85f)};
            mb.Loft(I4, F, 16);
            mb.BoxMinMax(I4, Vec3(-0.025f, 0.0f, -0.016f), Vec3(-0.018f, 0.05f, 0.016f), lc);   // the belt loop at the back
            H.pouch = Add(r, mb, "h_pouch");
        }
    }
    {   // upper arm and forearm (sleeves)
        Rings R = {Rg(0, 0.0f, 0, 0.06f, 0.062f, 0.06f), Rg(0, -0.06f, 0, 0.058f, 0.058f, 0.056f), Rg(0, -0.16f, 0, 0.05f, 0.052f, 0.05f),
                   Rg(0, -0.26f, 0, 0.045f, 0.046f, 0.045f), Rg(0, -0.31f, 0, 0.044f, 0.044f, 0.044f)};
        CapStart(R, 0.045f); CapEnd(R, 0.04f);
        mb.Loft(I4, R, 12);
        H.upperArm = Add(r, mb, "h_uarm");
        Rings F = {Rg(0, 0.0f, 0, 0.045f, 0.045f, 0.045f), Rg(0, -0.06f, 0, 0.046f, 0.05f, 0.046f), Rg(0, -0.18f, 0, 0.04f, 0.04f, 0.04f),
                   Rg(0, -0.25f, 0, 0.036f, 0.036f, 0.036f), Rg(0, -0.265f, 0, 0.041f, 0.041f, 0.041f, 2, Vec3(0.9f)), Rg(0, -0.285f, 0, 0.039f, 0.039f, 0.039f, 2, Vec3(0.9f))};
        CapStart(F, 0.035f); CapEnd(F, 0.012f, 2);
        mb.Loft(I4, F, 12);
        H.forearm = Add(r, mb, "h_farm");
    }
    // hands: palm faces the body (-s x), thumb forward (+z)
    for (int k = 0; k < 2; k++) {
        float s = k == 0 ? -1.0f : 1.0f;
        for (int fist = 0; fist < 2; fist++) {
            Rings P = {Rg(0, 0.012f, 0, 0.016f, 0.024f, 0.024f, 2.6f), Rg(0, -0.02f, 0, 0.019f, 0.04f, 0.038f, 2.8f), Rg(0, -0.07f, 0, 0.017f, 0.043f, 0.04f, 2.8f),
                       Rg(0, -0.088f, 0, 0.014f, 0.04f, 0.037f, 2.6f)};
            CapStart(P, 0.01f, 2); CapEnd(P, 0.01f, 2);
            mb.Loft(I4, P, 10);
            float zs[4] = {0.028f, 0.009f, -0.01f, -0.027f}, ls[4] = {0.075f, 0.082f, 0.076f, 0.06f};
            for (int f = 0; f < 4; f++) Finger(mb, Vec3(-s * 0.003f, -0.082f, zs[f]), ls[f], 0.0085f, fist ? 1.05f : 0.22f, s, (zs[f]) * (fist ? 0.0f : 1.2f));
            // thumb with its fleshy base
            mb.Ellipsoid(T(Vec3(-s * 0.008f, -0.035f, 0.03f)), Vec3(0.014f, 0.024f, 0.014f), 8, 6, Vec3(1));
            Vec3 tb(-s * 0.01f, -0.03f, 0.036f);
            Vec3 d1 = fist ? Normalize(Vec3(-s * 0.75f, -0.55f, 0.35f)) : Normalize(Vec3(-s * 0.3f, -0.6f, 0.75f));
            Vec3 d2 = fist ? Normalize(Vec3(-s * 0.9f, -0.3f, -0.2f)) : Normalize(Vec3(-s * 0.35f, -0.8f, 0.45f));
            Rings Th = {Rg(tb, 0.011f, 0.011f, 0.011f), Rg(tb + d1 * 0.03f, 0.0105f, 0.0105f, 0.0105f), Rg(tb + d1 * 0.03f + d2 * 0.028f, 0.009f, 0.009f, 0.009f)};
            CapStart(Th, 0.006f, 2); CapEnd(Th, 0.009f, 2);
            mb.Loft(I4, Th, 6, Vec3(0, 1, 0));
            (fist ? H.fist[k] : H.handOpen[k]) = Add(r, mb, fist ? "h_fist" : "h_hand");
        }
    }
    {   // neck (head joint frame)
        Rings R = {Rg(0, -0.07f, -0.005f, 0.07f, 0.064f, 0.066f), Rg(0, 0.0f, 0, 0.062f, 0.06f, 0.06f), Rg(0, 0.08f, 0.0f, 0.058f, 0.056f, 0.062f), Rg(0, 0.11f, -0.004f, 0.05f, 0.045f, 0.055f)};
        CapStart(R, 0.02f, 2); CapEnd(R, 0.03f, 2);
        mb.Loft(I4, R, 12);
        H.neck = Add(r, mb, "h_neck");
    }
    const int NU = 36, NV = 37;
    {   // head: sculpted ellipsoid, nose, ears; baked lips and brows
        HeadShell(mb, NU, NV, [](const Vec3&) { return 0.0f; }, [](const Vec3& d) {
            float front = Saturate((d.z - 0.55f) * 3);
            float lips = G(d.y + 0.47f, 0.06f) * G(d.x, 0.2f) * front;
            float brow = G(d.y - 0.3f, 0.05f) * G(fabsf(d.x) - 0.33f, 0.14f) * front;
            float cheek = G(d.y + 0.1f, 0.2f) * G(fabsf(d.x) - 0.55f, 0.2f) * Saturate(d.z);
            Vec3 c = Lerp(Vec3(0.94f), Vec3(0.78f, 0.56f, 0.52f), lips);
            c = Lerp(c, Vec3(0.8f), brow * 0.5f);
            return c * Lerp(Vec3(1), Vec3(1.0f, 0.93f, 0.9f), cheek);
        });
        Vec3 C = kHeadC;
        Rings N = {Rg(C + Vec3(0, 0.014f, 0.09f), 0.007f, 0.005f, 0.007f, 2, Vec3(0.94f)), Rg(C + Vec3(0, -0.006f, 0.098f), 0.0075f, 0.007f, 0.008f, 2, Vec3(0.94f)),
                   Rg(C + Vec3(0, -0.024f, 0.102f), 0.009f, 0.0085f, 0.009f, 2, Vec3(0.95f)), Rg(C + Vec3(0, -0.035f, 0.103f), 0.0105f, 0.0088f, 0.0088f, 2, Vec3(1.0f, 0.93f, 0.9f)),
                   Rg(C + Vec3(0, -0.043f, 0.097f), 0.008f, 0.007f, 0.007f, 2, Vec3(0.88f))};
        CapStart(N, 0.004f, 2); CapEnd(N, 0.004f, 2);
        mb.Loft(I4, N, 10, Vec3(0, 0, 1));
        for (int s = -1; s <= 1; s += 2) {   // nostril wings
            mb.Ellipsoid(T(C + Vec3(s * 0.0112f, -0.04f, 0.093f)), Vec3(0.0068f, 0.0058f, 0.008f), 8, 5, Vec3(0.9f, 0.84f, 0.8f));
            // ear: flattened ellipsoid with a rim
            Mat4 em = RY(s * 0.25f) * T(C + Vec3(s * 0.088f, -0.005f, -0.01f));
            mb.Ellipsoid(em, Vec3(0.011f, 0.031f, 0.02f), 10, 7, Vec3(0.92f));
            mb.Ellipsoid(T(Vec3(s * 0.004f, -0.004f, 0.004f)) * em, Vec3(0.006f, 0.02f, 0.012f), 8, 5, Vec3(0.75f));
        }
        for (int s = -1; s <= 1; s += 2) {   // brows and eyelids
            Vec3 bc = HeadPoint(Normalize(Vec3(s * 0.33f, 0.29f, 0.9f)), 0.001f);
            mb.Ellipsoid(RZ(s * 0.04f) * RY(s * 0.35f) * T(bc), Vec3(0.021f, 0.0045f, 0.006f), 10, 6, Vec3(0.85f));
            // heavy upper lid covering the top of the iris, thin lower lid: no staring whites
            Vec3 lc = HeadPoint(Normalize(Vec3(s * 0.34f, 0.206f, 0.93f)), -0.0015f);
            mb.Ellipsoid(RZ(s * 0.06f) * RY(s * 0.35f) * T(lc), Vec3(0.0152f, 0.0052f, 0.0092f), 12, 7, Vec3(0.86f));
            Vec3 ll = HeadPoint(Normalize(Vec3(s * 0.34f, 0.074f, 0.93f)), -0.0015f);
            mb.Ellipsoid(RY(s * 0.35f) * T(ll), Vec3(0.0145f, 0.0035f, 0.0085f), 12, 6, Vec3(0.9f));
        }
        Vec3 mc = HeadPoint(Normalize(Vec3(0, -0.46f, 0.89f)), -0.003f);
        mb.Ellipsoid(T(mc + Vec3(0, 0.004f, 0)), Vec3(0.021f, 0.0045f, 0.007f), 10, 6, Vec3(0.75f, 0.52f, 0.48f));
        mb.Ellipsoid(T(mc + Vec3(0, -0.005f, -0.001f)), Vec3(0.019f, 0.005f, 0.007f), 10, 6, Vec3(0.8f, 0.56f, 0.52f));
        H.head = Add(r, mb, "h_head");
    }
    {   // eyes: drawn untinted (sclera, iris, pupil baked)
        for (int s = -1; s <= 1; s += 2) {
            Vec3 ed = Normalize(Vec3(s * 0.34f, 0.13f, 0.93f));
            Vec3 c = HeadPoint(ed, -0.0065f);
            size_t from = mb.v.size();
            mb.Ellipsoid(T(c), Vec3(0.0128f), 12, 10, Vec3(1));
            Vec3 fwd = Normalize(Vec3(s * 0.12f, 0.0f, 1.0f));
            Recolor(mb, from, [&](const Vec3& p, const Vec3&) {
                float k = Dot(Normalize(p - c), fwd);
                if (k > 0.945f) return Vec3(0.012f, 0.01f, 0.008f);
                if (k > 0.835f) { float t = (k - 0.835f) / 0.11f; return Lerp(Vec3(0.09f, 0.08f, 0.06f), Vec3(0.30f, 0.24f, 0.13f), Sm(0.0f, 0.5f, t)); }
                if (k > 0.8f) return Vec3(0.12f, 0.1f, 0.08f);
                return Lerp(Vec3(0.66f, 0.6f, 0.55f), Vec3(0.5f, 0.42f, 0.38f), Sm(0.6f, 0.0f, k));
            });
        }
        H.eyes = Add(r, mb, "h_eyes");
    }
    {   // hair: a shell over the scalp; outside the hairline it sinks under the skin
        auto mask = [](const Vec3& d) {
            float f = d.z;
            float edge = f > 0 ? Lerp(-0.05f, 0.6f, Saturate(f * 1.15f)) : Lerp(-0.05f, -0.55f, Saturate(-f * 1.3f));
            edge += 0.07f * G(fabsf(d.x) - 0.42f, 0.14f) * Saturate(f * 2);   // receding temples
            edge -= 0.32f * G(d.z - 0.2f, 0.12f) * Saturate((fabsf(d.x) - 0.75f) * 6);   // sideburns
            return Sm(edge - 0.04f, edge + 0.04f, d.y);
        };
        HeadShell(mb, NU, NV, [&](const Vec3& d) { float m = mask(d); float clump = 0.0025f * (sinf(atan2f(d.x, d.z) * 9.0f + d.y * 4.0f) * 0.5f + sinf(atan2f(d.x, d.z) * 23.0f - d.y * 7.0f) * 0.5f);
                                                    return Lerp(-0.002f, 0.0025f + 0.004f * m + 0.006f * Sm(0.3f, 1.0f, d.y) * Sm(-0.6f, 0.3f, d.z) + clump * m, Sm(0.0f, 0.6f, m)); },
                  [](const Vec3&) { return Vec3(1.0f); });
        SetAlpha(mb, 0, [&](const Vec3& p) { Vec3 d = Normalize(Vec3((p.x - kHeadC.x) / kHeadA.x, (p.y - kHeadC.y) / kHeadA.y, (p.z - kHeadC.z) / kHeadA.z)); return 0.62f + 0.3f * Sm(0.12f, 0.8f, mask(d)); });
        H.hair = Add(r, mb, "h_hair");
        // beard and moustache
        auto beardMask = [](const Vec3& d) {
            float front = Saturate((d.z - 0.55f) * 3);
            float edge = Lerp(-0.42f, -0.14f, Saturate((fabsf(d.x) - 0.22f) / 0.55f)) + 0.2f * G(d.z - 0.15f, 0.15f) * Saturate((fabsf(d.x) - 0.8f) * 6);
            float m = Sm(edge + 0.05f, edge - 0.05f, d.y) * Sm(-0.45f, -0.05f, d.z);
            float mous = G(d.y + 0.385f, 0.045f) * G(d.x, 0.27f) * front;
            m = std::max(m, mous);
            return m * (1 - G(d.y + 0.48f, 0.045f) * G(d.x, 0.18f) * front);
        };
        HeadShell(mb, NU, NV, [&](const Vec3& d) {
            float m = beardMask(d);
            float chin = G(d.y + 0.85f, 0.25f) * Saturate(d.z + 0.3f);
            return Lerp(-0.002f, 0.0015f + 0.0035f * m + 0.0045f * chin, Sm(0.05f, 0.5f, m));
        }, [](const Vec3&) { return Vec3(1.0f); });
        SetAlpha(mb, 0, [&](const Vec3& p) { Vec3 d = Normalize(Vec3((p.x - kHeadC.x) / kHeadA.x, (p.y - kHeadC.y) / kHeadA.y, (p.z - kHeadC.z) / kHeadA.z)); return 0.62f + 0.3f * Sm(0.15f, 0.75f, beardMask(d)); });
        H.beard = Add(r, mb, "h_beard");
    }
    {   // bandana over mouth and nose, with a knot flap at the front
        Rings R = {Rg(0, 0.02f, 0, 0.074f, 0.078f, 0.064f), Rg(0, 0.05f, 0, 0.086f, 0.104f, 0.08f), Rg(0, 0.085f, 0, 0.098f, 0.124f, 0.094f),
                   Rg(0, 0.12f, 0, 0.104f, 0.132f, 0.104f), Rg(0, 0.142f, 0, 0.104f, 0.128f, 0.108f)};
        mb.Loft(T(Vec3(0, 0, 0.006f)), R, 18, Vec3(0, 0, 1), 0, TAU, true);
        Vec3 a(-0.07f, 0.04f, 0.075f), b(0.07f, 0.04f, 0.075f), c(0, -0.06f, 0.07f), m(0, 0.045f, 0.105f);
        mb.Tri(I4, a, m, c, Vec3(0.9f)); mb.Tri(I4, m, b, c, Vec3(0.9f));
        mb.Tri(I4, a, c, m, Vec3(0.75f)); mb.Tri(I4, m, c, b, Vec3(0.75f));
        H.bandana = Add(r, mb, "h_bandana");
    }
    {   // neckerchief for the realistic bodies (neck-base frame: x side, y up, z forward): a rumpled band knotted round
        // the collar with a folded triangle draped over the chest
        const int nu = 32, nv = 4;
        std::vector<Vec3> pts, cols;
        for (int v = 0; v < nv; v++) {
            float t = (float)v / (nv - 1);
            for (int u = 0; u < nu; u++) {
                float a = TAU * u / nu;
                float rumple = 1 + 0.05f * sinf(a * 7 + t * 2.3f) + 0.03f * sinf(a * 13 + 1.1f);
                float rx = Lerp(0.079f, 0.069f, t) * rumple, rz = Lerp(0.083f, 0.072f, t) * rumple;
                pts.push_back(Vec3(sinf(a) * rx, -0.006f + t * 0.046f, 0.012f + cosf(a) * rz));
                cols.push_back(Vec3(0.82f + 0.18f * (0.5f + 0.5f * sinf(a * 7 + t * 2.3f))) * (v == 0 || v == nv - 1 ? 0.88f : 1.0f));
            }
        }
        mb.Surface(I4, nu, nv, true, pts, cols, false, true);
        pts.clear(); cols.clear();
        const int du = 11, dv = 8;
        for (int v = 0; v < dv; v++) {
            float t = (float)v / (dv - 1);
            for (int u = 0; u < du; u++) {
                float w = (float)u / (du - 1) * 2 - 1;                     // -1..1 across
                float a = w * 0.95f * (1 - t * 0.92f);
                float y = 0.004f - t * 0.125f;
                float fold = sinf(w * 9.5f + t * 1.3f) * 0.0045f * (0.3f + t);
                float zf = 0.012f + cosf(a) * 0.088f + t * 0.05f + fold + 0.006f;
                pts.push_back(Vec3(sinf(a) * 0.088f * (1 + t * 0.1f), y, zf));
                cols.push_back(Vec3(0.8f + 0.2f * (0.5f + 0.5f * sinf(w * 9.5f + t * 1.3f))) * (u == 0 || u == du - 1 ? 0.85f : 1.0f));
            }
        }
        mb.Surface(I4, du, dv, false, pts, cols, false, true);
        H.neckerchief = Add(r, mb, "h_neckerchief");
    }
    // ---- hats (head joint frame offset by +0.235 y when drawn)
    auto brim = [&](float rIn, float rOut, float zScale, const std::function<float(float, float)>& yf) {
        const int nu = 36, nv = 6;
        std::vector<Vec3> pts, cols;
        for (int v = 0; v < nv; v++)
            for (int u = 0; u < nu; u++) {
                float t = (float)v / (nv - 1), a = TAU * u / nu, rr = Lerp(rIn, rOut, t);
                pts.push_back(Vec3(cosf(a) * rr, yf(a, t), sinf(a) * rr * zScale));
                cols.push_back(Vec3(v == nv - 1 ? 0.8f : 1.0f));
            }
        mb.Surface(I4, nu, nv, true, pts, cols, true, true);
    };
    {   // cattleman: crown with a centre crease and front pinch, ribbon band, snap brim
        const int nu = 40, side = 9, top = 7;
        std::vector<Vec3> pts, cols;
        auto rim = [](float a, float t, float& rx, float& rz) {
            float sn = sinf(a);
            float pinch = 1 - 0.2f * t * t * Sm(0.1f, 0.95f, sn);              // front pinches
            rx = Lerp(0.099f, 0.088f, t * t) * pinch;
            rz = Lerp(0.113f, 0.104f, t * t) * (1 - 0.04f * t * Sm(0.0f, 1.0f, sn));
        };
        for (int v = 0; v < side; v++) {                                        // sides, band at the bottom
            float t = (float)v / (side - 1);
            for (int u = 0; u < nu; u++) {
                float a = TAU * u / nu, rx, rz; rim(a, t, rx, rz);
                float y = -0.004f + t * 0.122f - 0.012f * t * t * Sm(0.2f, 1.0f, sinf(a));   // crown slopes down to the front
                pts.push_back(Vec3(cosf(a) * rx, y, sinf(a) * rz));
                cols.push_back(Vec3(y < 0.026f ? 0.32f : 1.0f));
            }
        }
        for (int v = 1; v <= top; v++) {                                        // top with a front-to-back crease
            float q = 1 - (float)v / top;
            for (int u = 0; u < nu; u++) {
                float a = TAU * u / nu, rx, rz; rim(a, 1.0f, rx, rz);
                float x = cosf(a) * rx * q, z = sinf(a) * rz * q;
                float yRim = 0.118f - 0.012f * Sm(0.2f, 1.0f, sinf(a));
                float y = yRim + 0.012f * (1 - q * q) - 0.011f * G(x, 0.028f) * (0.55f + 0.45f * (1 - q)) - 0.008f * Saturate(z / 0.1f) * G(x, 0.05f);
                pts.push_back(Vec3(x * (1 - 0.04f * (1 - q)), y, z));
                cols.push_back(Vec3(1.0f));
            }
        }
        mb.Surface(I4, nu, side + top, true, pts, cols, false, true);
        brim(0.095f, 0.205f, 1.1f, [](float a, float t) {
            float c = fabsf(cosf(a)), sn = sinf(a);
            return 0.042f * c * c * t * t - 0.007f * std::max(sn, 0.0f) * std::max(sn, 0.0f) * t - 0.008f * std::max(-sn, 0.0f) * t * t - 0.005f * t;
        });
        H.hatCowboy = Add(r, mb, "h_hat");
    }
    {   // bowler
        Rings R = {Rg(0, -0.005f, 0, 0.098f, 0.108f, 0.108f, 2, Vec3(0.35f)), Rg(0, 0.02f, 0, 0.1f, 0.11f, 0.11f, 2, Vec3(0.35f)), Rg(0, 0.024f, 0, 0.1f, 0.11f, 0.11f),
                   Rg(0, 0.07f, 0, 0.098f, 0.107f, 0.107f), Rg(0, 0.105f, 0, 0.08f, 0.088f, 0.088f), Rg(0, 0.125f, 0, 0.05f, 0.055f, 0.055f), Rg(0, 0.133f, 0, 0, 0, 0)};
        mb.Loft(I4, R, 22);
        brim(0.095f, 0.165f, 1.1f, [](float a, float t) { float c = fabsf(cosf(a)); return 0.04f * c * c * t * t; });
        H.hatBowler = Add(r, mb, "h_bowler");
    }
    {   // flat-brim
        Rings R = {Rg(0, -0.005f, 0, 0.1f, 0.11f, 0.11f, 2.2f, Vec3(0.3f)), Rg(0, 0.02f, 0, 0.1f, 0.11f, 0.11f, 2.2f, Vec3(0.3f)), Rg(0, 0.024f, 0, 0.099f, 0.109f, 0.109f, 2.2f),
                   Rg(0, 0.095f, 0, 0.094f, 0.103f, 0.103f, 2.3f), Rg(0, 0.102f, 0, 0.085f, 0.094f, 0.094f, 2.3f), Rg(0, 0.104f, 0, 0, 0, 0)};
        mb.Loft(I4, R, 22);
        brim(0.094f, 0.29f, 1.08f, [](float, float t) { return -0.008f * t * t; });
        H.hatFlat = Add(r, mb, "h_flat");
    }
}

// ===================================================================== guns, saddle, birds
void Characters::BuildGear(Renderer& r) {
    MeshBuilder mb;
    Vec3 metal(0.11f, 0.11f, 0.12f), wood(0.30f, 0.17f, 0.08f), leather(0.30f, 0.17f, 0.08f);
    auto rod = [&](Vec3 a, Vec3 b, float rad, Vec3 col, int seg = 8) {
        Rings R = {Rg(a, rad, rad, rad, 2, col), Rg(b, rad, rad, rad, 2, col)};
        CapStart(R, rad * 0.3f, 1); CapEnd(R, rad * 0.3f, 1);
        Vec3 d = Normalize(b - a);
        mb.Loft(I4, R, seg, fabsf(d.y) > 0.9f ? Vec3(0, 0, 1) : Vec3(0, 1, 0));
    };
    {   // single-action revolver, barrel along +z, grip down/back
        rod(Vec3(0, 0.006f, 0.03f), Vec3(0, 0.006f, 0.228f), 0.0085f, metal, 10);
        rod(Vec3(0, -0.007f, 0.045f), Vec3(0, -0.007f, 0.16f), 0.004f, metal, 6);
        Rings cyl = {Rg(0, -0.002f, -0.006f, 0.021f, 0.021f, 0.021f, 2, metal), Rg(0, -0.002f, 0.046f, 0.021f, 0.021f, 0.021f, 2, metal)};
        CapStart(cyl, 0.004f, 2); CapEnd(cyl, 0.004f, 2);
        mb.Loft(I4, cyl, 12, Vec3(0, 1, 0));
        mb.BoxMinMax(I4, Vec3(-0.011f, -0.016f, -0.035f), Vec3(0.011f, 0.02f, -0.004f), metal);
        mb.BoxMinMax(I4, Vec3(-0.007f, 0.015f, -0.004f), Vec3(0.007f, 0.021f, 0.05f), metal);
        mb.BoxMinMax(I4, Vec3(-0.004f, 0.012f, -0.047f), Vec3(0.004f, 0.03f, -0.03f), metal);   // hammer
        mb.BoxMinMax(I4, Vec3(-0.0015f, 0.014f, 0.215f), Vec3(0.0015f, 0.02f, 0.225f), metal);  // sight
        Rings guard = {Rg(0, -0.016f, 0.0f, 0.0025f, 0.0025f, 0.0025f, 2, metal), Rg(0, -0.034f, -0.006f, 0.0025f, 0.0025f, 0.0025f, 2, metal),
                       Rg(0, -0.037f, -0.024f, 0.0025f, 0.0025f, 0.0025f, 2, metal), Rg(0, -0.02f, -0.036f, 0.0025f, 0.0025f, 0.0025f, 2, metal)};
        mb.Loft(I4, guard, 6, Vec3(1, 0, 0));
        mb.BoxMinMax(I4, Vec3(-0.002f, -0.03f, -0.02f), Vec3(0.002f, -0.016f, -0.014f), metal);
        Rings grip = {Rg(0, -0.012f, -0.03f, 0.0135f, 0.016f, 0.016f, 2.5f, wood), Rg(0, -0.05f, -0.045f, 0.0135f, 0.017f, 0.017f, 2.5f, wood),
                      Rg(0, -0.09f, -0.06f, 0.0135f, 0.018f, 0.018f, 2.5f, wood), Rg(0, -0.104f, -0.062f, 0.012f, 0.016f, 0.016f, 2.5f, wood)};
        CapEnd(grip, 0.008f, 2);
        mb.Loft(I4, grip, 10);
        revolver = Add(r, mb, "c_revolver");
    }
    {   // lever-action rifle
        rod(Vec3(0, 0.0f, 0.12f), Vec3(0, 0.0f, 0.86f), 0.0085f, metal, 10);
        rod(Vec3(0, -0.017f, 0.15f), Vec3(0, -0.017f, 0.76f), 0.0075f, metal, 8);
        mb.BoxMinMax(I4, Vec3(-0.0015f, 0.008f, 0.84f), Vec3(0.0015f, 0.014f, 0.85f), metal);
        mb.BoxMinMax(I4, Vec3(-0.013f, -0.035f, -0.03f), Vec3(0.013f, 0.016f, 0.13f), metal);   // receiver
        Rings fore = {Rg(0, -0.012f, 0.13f, 0.014f, 0.012f, 0.02f, 2.4f, wood), Rg(0, -0.012f, 0.45f, 0.013f, 0.011f, 0.018f, 2.4f, wood)};
        CapEnd(fore, 0.01f, 2);
        mb.Loft(I4, fore, 10, Vec3(0, 1, 0));
        Rings lever = {Rg(0, -0.035f, 0.08f, 0.003f, 0.003f, 0.003f, 2, metal), Rg(0, -0.07f, 0.06f, 0.003f, 0.003f, 0.003f, 2, metal),
                       Rg(0, -0.075f, 0.0f, 0.003f, 0.003f, 0.003f, 2, metal), Rg(0, -0.055f, -0.05f, 0.003f, 0.003f, 0.003f, 2, metal), Rg(0, -0.03f, -0.04f, 0.003f, 0.003f, 0.003f, 2, metal)};
        mb.Loft(I4, lever, 6, Vec3(1, 0, 0));
        Rings stock = {Rg(0, -0.01f, -0.025f, 0.012f, 0.022f, 0.022f, 2.4f, wood), Rg(0, -0.025f, -0.12f, 0.013f, 0.02f, 0.026f, 2.4f, wood),
                       Rg(0, -0.045f, -0.3f, 0.016f, 0.022f, 0.045f, 2.6f, wood), Rg(0, -0.055f, -0.42f, 0.018f, 0.024f, 0.055f, 2.8f, wood),
                       Rg(0, -0.056f, -0.43f, 0.017f, 0.023f, 0.053f, 2.8f, Vec3(0.12f)), Rg(0, -0.057f, -0.44f, 0, 0, 0, 2, Vec3(0.12f))};
        mb.Loft(I4, stock, 10, Vec3(0, 1, 0));
        rifle = Add(r, mb, "c_rifle");
    }
    {   // holster (revolver frame)
        Rings R = {Rg(0, -0.002f, -0.04f, 0.022f, 0.032f, 0.036f, 2.3f, leather), Rg(0, -0.002f, 0.05f, 0.026f, 0.03f, 0.03f, 2.3f, leather),
                   Rg(0, 0.003f, 0.12f, 0.018f, 0.02f, 0.02f, 2.2f, leather), Rg(0, 0.004f, 0.235f, 0.013f, 0.015f, 0.015f, 2, leather * 0.8f)};
        CapEnd(R, 0.01f, 2);
        mb.Loft(I4, R, 12, Vec3(0, 1, 0));
        // stitched flap toward the belt
        mb.BoxMinMax(I4, Vec3(-0.005f, -0.045f, -0.07f), Vec3(0.005f, -0.01f, -0.02f), leather * 0.8f);
        // a loop holster: the pocket hangs through two leather bands on a flat skirt that rides behind it, against the leg
        mb.BoxMinMax(I4, Vec3(-0.031f, -0.05f, -0.085f), Vec3(-0.025f, 0.046f, 0.17f), leather * 0.92f);
        mb.BoxMinMax(I4, Vec3(-0.0325f, -0.052f, -0.087f), Vec3(-0.0235f, 0.048f, -0.081f), leather * 0.7f);   // its rolled top edge
        for (float z0 : {0.0f, 0.085f}) {
            float ru = 0.028f, rr = 0.036f - z0 * 0.09f;
            Rings L = {Rg(-0.003f, -0.002f, z0, ru, rr, rr, 2.6f, leather * 0.8f), Rg(-0.003f, -0.002f, z0 + 0.022f, ru, rr - 0.001f, rr - 0.001f, 2.6f, leather * 0.8f)};
            mb.Loft(I4, L, 14, Vec3(0, 1, 0));
        }
        H.holster = Add(r, mb, "h_holster");
    }
    {   // rein / strap: unit tube along +z
        Rings R = {Rg(0, 0, 0, 1, 1, 1), Rg(0, 0, 1, 1, 1, 1)};
        mb.Loft(I4, R, 5, Vec3(0, 1, 0));
        rein = Add(r, mb, "c_rein");
    }
    {   // antlers (head frame, at the top of the skull); untinted bone
        Vec3 bone(0.55f, 0.48f, 0.38f);
        for (int s = -1; s <= 1; s += 2) {
            Vec3 pts[5] = {Vec3(s * 0.04f, 0, 0), Vec3(s * 0.12f, 0.15f, -0.06f), Vec3(s * 0.21f, 0.32f, -0.1f), Vec3(s * 0.27f, 0.47f, -0.05f), Vec3(s * 0.28f, 0.6f, 0.05f)};
            Rings R;
            for (int k = 0; k < 5; k++) { float rr = Lerp(0.022f, 0.009f, k / 4.0f); R.push_back(Rg(pts[k], rr, rr, rr, 2, bone * (k == 0 ? 0.7f : 1.0f))); }
            CapStart(R, 0.01f, 2); CapEnd(R, 0.012f, 2);
            mb.Loft(I4, R, 7, Vec3(1, 0, 0));
            for (int k = 1; k < 4; k++) {
                Vec3 b = Lerp(pts[k], pts[k + 1], 0.3f), tip = b + Normalize(Vec3(s * 0.05f, 0.45f, 0.75f)) * (0.17f - k * 0.02f);
                Rings Tn = {Rg(b, 0.011f, 0.011f, 0.011f, 2, bone), Rg(Lerp(b, tip, 0.5f) + Vec3(0, 0.02f, 0), 0.008f, 0.008f, 0.008f, 2, bone), Rg(tip, 0.005f, 0.005f, 0.005f, 2, bone)};
                CapEnd(Tn, 0.006f, 2);
                mb.Loft(I4, Tn, 6, Vec3(1, 0, 0));
            }
            Vec3 b = pts[0] + Vec3(0, 0.06f, 0), tip = b + Normalize(Vec3(s * 0.1f, 0.3f, 1.0f)) * 0.16f;   // brow tine
            Rings Tn = {Rg(b, 0.012f, 0.012f, 0.012f, 2, bone), Rg(tip, 0.005f, 0.005f, 0.005f, 2, bone)};
            CapEnd(Tn, 0.006f, 2);
            mb.Loft(I4, Tn, 6, Vec3(1, 0, 0));
        }
        antler = Add(r, mb, "c_antler");
    }
    {   // bird: body + head + hooked beak + tail fan in one; wings separate (two-sided)
        Rings R = {Rg(0, 0.0f, -0.45f, 0.05f, 0.04f, 0.04f), Rg(0, 0.0f, -0.25f, 0.13f, 0.11f, 0.13f), Rg(0, 0.0f, 0.0f, 0.16f, 0.14f, 0.15f), Rg(0, 0.01f, 0.2f, 0.11f, 0.11f, 0.1f),
                   Rg(0, 0.03f, 0.3f, 0.075f, 0.08f, 0.07f, 2, Vec3(1)), Rg(0, 0.04f, 0.37f, 0.085f, 0.085f, 0.075f, 2, Vec3(1)), Rg(0, 0.035f, 0.45f, 0.055f, 0.055f, 0.05f, 2, Vec3(1)),
                   Rg(0, 0.025f, 0.5f, 0.025f, 0.03f, 0.03f, 2, Vec3(0.9f, 0.75f, 0.3f)), Rg(0, 0.0f, 0.55f, 0.008f, 0.01f, 0.01f, 2, Vec3(0.9f, 0.75f, 0.3f))};
        CapStart(R, 0.05f); CapEnd(R, 0.01f, 2);
        mb.Loft(I4, R, 12, Vec3(0, 1, 0));
        Recolor(mb, 0, [](const Vec3& p, const Vec3&) { return p.z > 0.28f ? Vec3(1) : Vec3(0.55f); });
        std::vector<Vec3> pts, cols;
        for (int v = 0; v < 2; v++)
            for (int u = 0; u < 5; u++) {
                float t = u / 4.0f, a = (t - 0.5f) * 0.9f;
                pts.push_back(Vec3(sinf(a) * (0.05f + v * 0.3f), 0.0f, -0.35f - cosf(a) * (v * 0.32f)));
                cols.push_back(Vec3(v ? 0.4f : 0.55f));
            }
        mb.Surface(I4, 5, 2, false, pts, cols, false, true);
        birdBody = Add(r, mb, "c_bird");
        for (int k = 0; k < 2; k++) {
            float s = k == 0 ? -1.0f : 1.0f;
            const int nu = 8, nv = 3;
            pts.clear(); cols.clear();
            for (int v = 0; v < nv; v++)
                for (int u = 0; u < nu; u++) {
                    float x = u / (float)(nu - 1);
                    float lead = 0.14f - 0.06f * x, trail = -0.24f + 0.12f * x * x;
                    if (u == nu - 1) trail = lead - 0.04f;
                    float jag = (v == nv - 1 && x > 0.6f) ? ((u & 1) ? -0.05f : 0.0f) : 0.0f;
                    float z = Lerp(lead, trail + jag, v / (float)(nv - 1));
                    pts.push_back(Vec3(s * (0.04f + x * 1.0f), 0.07f * x * x - 0.02f * (v / (float)(nv - 1)), z));
                    cols.push_back(Vec3(x > 0.7f && v == nv - 1 ? 0.35f : 0.55f));
                }
            mb.Surface(I4, nu, nv, false, pts, cols, s < 0, true);
            birdWing[k] = Add(r, mb, "c_wing");
        }
    }
}

// ===================================================================== quadrupeds
namespace {
struct Prop { float bodyY, bodyW, bodyH, bodyL, legLen, legR, neckLen, neckAng, headL, headW, tail, headAng, neckY, neckZ; };
Prop GetProp(Species spc) {
    switch (spc) {
    case SP_DEER: return {0.95f, 0.36f, 0.42f, 1.15f, 0.92f, 0.066f, 0.55f, 0.95f, 0.38f, 0.17f, 0.12f, 0.62f, 0.25f, 0.42f};
    case SP_ELK: return {1.25f, 0.5f, 0.6f, 1.6f, 1.15f, 0.086f, 0.72f, 0.9f, 0.52f, 0.21f, 0.12f, 0.62f, 0.22f, 0.42f};
    case SP_BISON: return {1.15f, 0.85f, 1.0f, 2.0f, 0.75f, 0.13f, 0.45f, 1.35f, 0.6f, 0.42f, 0.35f, 1.45f, 0.05f, 0.44f};
    case SP_WOLF: return {0.62f, 0.26f, 0.3f, 0.95f, 0.55f, 0.05f, 0.3f, 1.0f, 0.32f, 0.14f, 0.45f, 0.2f, 0.2f, 0.42f};
    default: return {1.38f, 0.56f, 0.62f, 1.9f, 1.18f, 0.09f, 1.0f, 0.85f, 0.66f, 0.25f, 0.7f, 0.95f, 0.15f, 0.42f};
    }
}
struct PR { float z, ru, top, bot, y; };
PR Interp(const std::vector<PR>& p, float z) {
    if (z <= p.front().z) return p.front();
    for (size_t i = 1; i < p.size(); i++)
        if (z <= p[i].z) {
            float t = (z - p[i - 1].z) / (p[i].z - p[i - 1].z);
            const PR &a = p[i - 1], &b = p[i];
            return {z, Lerp(a.ru, b.ru, t), Lerp(a.top, b.top, t), Lerp(a.bot, b.bot, t), Lerp(a.y, b.y, t)};
        }
    return p.back();
}
const std::vector<PR> kHorseBody = {
    {-1.00f, 0.00f, 0.00f, 0.00f, 0.15f}, {-0.985f, 0.30f, 0.28f, 0.36f, 0.15f}, {-0.95f, 0.55f, 0.55f, 0.68f, 0.16f}, {-0.88f, 0.82f, 0.80f, 0.94f, 0.17f},
    {-0.72f, 1.00f, 0.95f, 1.05f, 0.15f}, {-0.45f, 0.98f, 0.88f, 1.10f, 0.05f}, {-0.15f, 1.00f, 0.85f, 1.20f, 0.00f}, {0.15f, 0.98f, 0.86f, 1.20f, 0.00f},
    {0.45f, 0.90f, 1.00f, 1.12f, 0.10f}, {0.70f, 0.86f, 0.92f, 1.08f, 0.03f}, {0.88f, 0.72f, 0.66f, 0.95f, -0.14f}, {0.95f, 0.52f, 0.46f, 0.70f, -0.18f},
    {0.985f, 0.28f, 0.24f, 0.36f, -0.2f}, {1.00f, 0.00f, 0.00f, 0.00f, -0.21f}};
std::vector<PR> BodyProfile(Species spc) {
    std::vector<PR> p = kHorseBody;
    for (auto& q : p) {
        float z = q.z;
        switch (spc) {
        case SP_DEER: case SP_ELK:
            q.ru *= 0.9f; q.bot *= 1 - 0.12f * G(z + 0.1f, 0.4f); q.top *= 1 + 0.06f * G(z + 0.7f, 0.25f);
            break;
        case SP_BISON:
            q.top += 0.62f * G(z - 0.35f, 0.42f) * (q.ru > 0 ? 1.0f : 0.0f);
            q.y += 0.12f * G(z - 0.35f, 0.42f);
            if (z > 0.1f) { q.bot *= 1.15f; q.ru *= 1.08f; }
            if (z < -0.2f) { q.ru *= 0.82f; q.top *= 0.85f; q.bot *= 0.9f; }
            break;
        case SP_WOLF:
            q.ru *= 1 - 0.32f * G(z + 0.15f, 0.38f); q.bot *= (1 - 0.42f * G(z + 0.2f, 0.35f)) * (1 + 0.22f * G(z - 0.5f, 0.25f));
            q.top *= 1 - 0.1f * G(z + 0.2f, 0.4f);
            break;
        default: break;
        }
    }
    return p;
}
std::vector<PR> HeadProfile(Species spc) {
    switch (spc) {
    case SP_DEER: case SP_ELK:
        return {{-0.12f, 0, 0, 0, -0.05f}, {-0.08f, 0.32f, 0.28f, 0.38f, -0.05f}, {0.08f, 0.52f, 0.45f, 0.55f, -0.1f}, {0.25f, 0.45f, 0.4f, 0.45f, -0.2f},
                {0.5f, 0.33f, 0.3f, 0.32f, -0.3f}, {0.75f, 0.25f, 0.24f, 0.27f, -0.36f}, {0.92f, 0.25f, 0.22f, 0.25f, -0.38f}, {1.0f, 0.16f, 0.14f, 0.16f, -0.4f}, {1.03f, 0, 0, 0, -0.41f}};
    case SP_BISON:
        return {{-0.15f, 0, 0, 0, 0}, {-0.1f, 0.4f, 0.5f, 0.4f, 0}, {0.1f, 0.55f, 0.6f, 0.6f, -0.05f}, {0.35f, 0.5f, 0.45f, 0.55f, -0.15f},
                {0.6f, 0.45f, 0.35f, 0.45f, -0.25f}, {0.85f, 0.43f, 0.3f, 0.4f, -0.3f}, {0.97f, 0.32f, 0.22f, 0.3f, -0.32f}, {1.02f, 0, 0, 0, -0.33f}};
    case SP_WOLF:
        return {{-0.12f, 0, 0, 0, 0}, {-0.08f, 0.4f, 0.38f, 0.4f, 0}, {0.1f, 0.62f, 0.55f, 0.55f, -0.05f}, {0.3f, 0.54f, 0.45f, 0.48f, -0.1f},
                {0.45f, 0.33f, 0.28f, 0.34f, -0.18f}, {0.65f, 0.27f, 0.22f, 0.29f, -0.22f}, {0.88f, 0.21f, 0.17f, 0.21f, -0.25f}, {1.0f, 0.13f, 0.1f, 0.13f, -0.26f}, {1.03f, 0, 0, 0, -0.265f}};
    default:
        return {{-0.12f, 0, 0, 0, -0.1f}, {-0.08f, 0.30f, 0.25f, 0.40f, -0.1f}, {0.05f, 0.50f, 0.35f, 0.85f, -0.25f}, {0.20f, 0.48f, 0.32f, 0.80f, -0.32f},
                {0.35f, 0.40f, 0.30f, 0.55f, -0.38f}, {0.55f, 0.33f, 0.28f, 0.42f, -0.42f}, {0.78f, 0.31f, 0.27f, 0.38f, -0.46f}, {0.90f, 0.33f, 0.25f, 0.37f, -0.48f},
                {0.98f, 0.24f, 0.18f, 0.27f, -0.50f}, {1.02f, 0, 0, 0, -0.51f}};
    }
}
}  // namespace

void Characters::BuildQuad(Renderer& r, Species spc) {
    MeshBuilder mb;
    Prop P = GetProp(spc);
    QuadMeshes& M = Q[spc];
    const char* nm[5] = {"horse", "deer", "bison", "wolf", "elk"};
    char name[48];
    auto N = [&](const char* part) { snprintf(name, sizeof name, "q_%s_%s", nm[spc], part); return name; };
    float W = P.bodyW * 0.5f, Hh = P.bodyH * 0.5f, L2 = P.bodyL * 0.5f, rr = P.legR;
    bool wild = spc != SP_HORSE;
    // ---- body
    {
        std::vector<PR> prof = BodyProfile(spc);
        Rings R;
        for (auto& q : prof) R.push_back(Rg(0, q.y * Hh, q.z * L2, q.ru * W, q.top * Hh, q.bot * Hh));
        mb.Loft(I4, R, 22, Vec3(0, 1, 0));
        Recolor(mb, 0, [&](const Vec3& p, const Vec3& n) {
            float zn = p.z / L2;
            float c = 0.85f;
            if (wild) c = Lerp(0.85f, 1.0f, Saturate(-n.y * 1.6f)) * Lerp(1.0f, 0.82f, Saturate(n.y * 1.5f - 0.3f));
            if ((spc == SP_DEER || spc == SP_ELK) && zn < -0.8f) c = Lerp(c, 1.0f, Saturate((-0.8f - zn) * 6) * Saturate(0.6f - n.y));
            if (spc == SP_BISON) c *= Lerp(1.0f, 0.55f, Sm(-0.2f, 0.3f, zn));
            if (spc == SP_HORSE) c *= Lerp(1.0f, 0.9f, Saturate(n.y));
            return Vec3(c);
        });
        M.body = Add(r, mb, N("body"));
    }
    // ---- neck (frame pitched forward; local +y up the neck, +z throat side)
    {
        float n = P.neckLen;
        Vec3 b, t;   // ru, throat, crest at base and top (in W units)
        switch (spc) {
        case SP_DEER: b = Vec3(0.8f, 1.0f, 0.8f); t = Vec3(0.5f, 0.62f, 0.5f); break;
        case SP_ELK: b = Vec3(0.85f, 1.15f, 0.95f); t = Vec3(0.48f, 0.62f, 0.5f); break;
        case SP_BISON: b = Vec3(0.9f, 1.1f, 1.1f); t = Vec3(0.62f, 0.75f, 0.7f); break;
        case SP_WOLF: b = Vec3(0.75f, 0.95f, 0.8f); t = Vec3(0.55f, 0.62f, 0.55f); break;
        default: b = Vec3(0.85f, 1.2f, 1.0f); t = Vec3(0.36f, 0.55f, 0.36f); break;
        }
        Rings R;
        for (int k = 0; k <= 6; k++) {
            float f = k / 6.0f, y = Lerp(-0.3f, 1.0f, f) * n, e = 0.5f * f + 0.5f * Sm(0.0f, 1.0f, f);
            Vec3 s = Lerp(b * 1.15f, t, e) * W;
            R.push_back(Rg(0, y, -0.12f * W * sinf(PI * f), s.x, s.y, s.z));
        }
        CapStart(R, 0.1f * n, 2); CapEnd(R, 0.12f * n, 3);
        mb.Loft(I4, R, 16);
        if (spc == SP_ELK || spc == SP_BISON) Recolor(mb, 0, [&](const Vec3&, const Vec3&) { return Vec3(spc == SP_BISON ? 0.55f : 0.6f); });
        if (wild && spc != SP_ELK && spc != SP_BISON) Recolor(mb, 0, [](const Vec3&, const Vec3& n) { return Vec3(Lerp(0.85f, 1.0f, Saturate(n.z))); });
        else if (spc == SP_HORSE) Recolor(mb, 0, [](const Vec3&, const Vec3&) { return Vec3(0.85f); });
        M.neck = Add(r, mb, N("neck"));
        if (spc == SP_HORSE) {   // mane: a jagged fringe along the crest, falling to the right
            const int nu = 22, nv = 4;
            std::vector<Vec3> pts, cols;
            for (int v = 0; v < nv; v++)
                for (int u = 0; u < nu; u++) {
                    float f = u / (float)(nu - 1), y = Lerp(0.0f, 1.04f, f) * n;
                    float ff = (y / n + 0.3f) / 1.3f;
                    float crest = Lerp(b.z * 1.15f, t.z, 0.5f * ff + 0.5f * Sm(0.0f, 1.0f, ff)) * W + 0.12f * W * sinf(PI * ff);
                    float len = (0.2f + 0.09f * Hash2(u, 3, 5)) * (u == nu - 1 ? 0.5f : 1.0f);
                    float tv = v / (float)(nv - 1);
                    Vec3 root(0.0f, y, -crest + 0.01f);
                    Vec3 p = root + Vec3(0.03f + len * 0.55f * tv, -len * 0.75f * tv * tv - 0.03f * tv, 0.02f * tv);
                    pts.push_back(p);
                    cols.push_back(Vec3(1.0f - 0.25f * tv));
                }
            mb.Surface(I4, nu, nv, false, pts, cols, false, true);
            M.mane = Add(r, mb, N("mane"));
        }
    }
    // ---- head (local +z toward the muzzle, poll at origin)
    std::vector<PR> hp = HeadProfile(spc);
    float HL = P.headL, HW = P.headW;
    auto at = [&](float zn) { return Interp(hp, zn); };
    {
        Rings R;
        for (auto& q : hp) R.push_back(Rg(0, q.y * HW, q.z * HL, q.ru * HW, q.top * HW, q.bot * HW));
        mb.Loft(I4, R, 18, Vec3(0, 1, 0));
        if (wild) Recolor(mb, 0, [&](const Vec3& p, const Vec3& n) {
            float c = Lerp(0.85f, 1.0f, Saturate(-n.y * 2));
            if (spc == SP_WOLF) c = Lerp(c, 1.0f, Saturate(-n.y * 3 + 0.4f) * Saturate((p.z / HL - 0.3f) * 3));
            if (spc == SP_BISON) c = 0.6f;
            if (spc == SP_ELK) c *= 0.8f;
            return Vec3(c);
        });
        else Recolor(mb, 0, [](const Vec3&, const Vec3&) { return Vec3(0.85f); });
        // eyes and nostrils (dark), ears
        PR e = at(spc == SP_WOLF ? 0.3f : 0.2f);
        for (int s = -1; s <= 1; s += 2) {
            Vec3 ep(s * e.ru * HW * 0.86f, (e.y + e.top * 0.48f) * HW, e.z * HL);
            mb.Ellipsoid(T(ep), Vec3(0.045f, 0.06f, 0.07f) * HW, 8, 6, Vec3(0.06f));
            PR m = at(0.96f);
            mb.Ellipsoid(T(Vec3(s * m.ru * HW * 0.45f, m.y * HW, m.z * HL + 0.01f)), Vec3(0.07f, 0.09f, 0.05f) * HW, 6, 4, Vec3(0.1f));
            PR ea = at(0.02f);
            float len = 0.16f, wd = 0.045f;
            if (spc == SP_DEER) { len = 0.19f; wd = 0.065f; }
            if (spc == SP_ELK) { len = 0.18f; wd = 0.06f; }
            if (spc == SP_WOLF) { len = 0.11f; wd = 0.05f; }
            if (spc == SP_BISON) { len = 0.08f; wd = 0.04f; }
            Mat4 em = RZ(-s * (spc == SP_DEER || spc == SP_ELK ? 0.9f : 0.35f)) * RX(-0.35f) * T(Vec3(s * ea.ru * HW * 0.55f, (ea.y + ea.top * 0.8f) * HW, ea.z * HL));
            Rings ER = {Rg(0, 0, 0, wd * 0.35f, wd * 0.9f, wd * 0.9f), Rg(0, len * 0.3f, 0, wd * 0.3f, wd, wd), Rg(0, len * 0.7f, 0, wd * 0.2f, wd * 0.6f, wd * 0.6f, 2, Vec3(spc == SP_WOLF ? 0.5f : 0.9f))};
            CapStart(ER, wd * 0.3f, 2); CapEnd(ER, len * 0.3f, 2);
            mb.Loft(em, ER, 8);
        }
        PR top = at(0.08f);
        M.antlerPos = Vec3(0, (top.y + top.top * 0.9f) * HW, top.z * HL);
        PR bit = at(0.86f);
        M.bitPos = Vec3(bit.ru * HW * 0.95f, (bit.y - bit.bot * 0.5f) * HW, bit.z * HL);
        M.head = Add(r, mb, N("head"));
    }
    if (spc == SP_HORSE) {   // forelock, plus a bridle drawn when saddled
        PR f = at(0.0f);
        std::vector<Vec3> pts, cols;
        for (int v = 0; v < 3; v++)
            for (int u = 0; u < 5; u++) {
                float x = (u / 4.0f - 0.5f) * 0.09f, tv = v / 2.0f;
                pts.push_back(Vec3(x * (1 - 0.4f * tv), (f.y + f.top) * HW + 0.01f - 0.02f * tv, -0.02f + 0.17f * tv));
                cols.push_back(Vec3(1 - 0.2f * tv));
            }
        mb.Surface(I4, 5, 3, false, pts, cols, true, true);
        M.extra = Add(r, mb, N("forelock"));
        Vec3 lth(0.22f, 0.12f, 0.06f), brass(0.6f, 0.45f, 0.2f);
        auto band = [&](float zn, float grow) {
            PR q = at(zn);
            Rings R = {Rg(0, q.y * HW, q.z * HL - 0.012f, q.ru * HW + grow * 0.3f, q.top * HW + grow * 0.3f, q.bot * HW + grow * 0.3f, 2, lth),
                       Rg(0, q.y * HW, q.z * HL - 0.01f, q.ru * HW + grow, q.top * HW + grow, q.bot * HW + grow, 2, lth),
                       Rg(0, q.y * HW, q.z * HL + 0.01f, q.ru * HW + grow, q.top * HW + grow, q.bot * HW + grow, 2, lth),
                       Rg(0, q.y * HW, q.z * HL + 0.012f, q.ru * HW + grow * 0.3f, q.top * HW + grow * 0.3f, q.bot * HW + grow * 0.3f, 2, lth)};
            mb.Loft(I4, R, 16, Vec3(0, 1, 0));
        };
        band(0.7f, 0.008f);   // noseband
        band(-0.02f, 0.01f);  // throatlatch / browband
        for (int s = -1; s <= 1; s += 2) {
            PR a = at(0.0f), b = at(0.7f);
            Vec3 pa(s * (a.ru * HW + 0.006f), (a.y + a.top * 0.3f) * HW, a.z * HL), pb(s * (b.ru * HW + 0.006f), b.y * HW, b.z * HL);
            Rings R = {Rg(pa, 0.006f, 0.012f, 0.012f, 2.5f, lth), Rg(Lerp(pa, pb, 0.5f) + Vec3(s * 0.012f, 0, 0), 0.006f, 0.012f, 0.012f, 2.5f, lth), Rg(pb, 0.006f, 0.012f, 0.012f, 2.5f, lth)};
            mb.Loft(I4, R, 6, Vec3(s, 0, 0));
            mb.Ellipsoid(T(Vec3(s * M.bitPos.x, M.bitPos.y, M.bitPos.z)), Vec3(0.008f, 0.02f, 0.02f), 8, 5, brass);
        }
        M.bridle = Add(r, mb, N("bridle"));
    }
    if (spc == SP_BISON) {   // shaggy head mass, beard and horns (drawn with the mane tint)
        PR f = at(0.15f), c = at(0.5f);
        mb.Ellipsoid(T(Vec3(0, (f.y + f.top * 0.7f) * HW, f.z * HL - 0.04f)), Vec3(0.75f, 0.58f, 0.68f) * HW, 12, 8, Vec3(1));
        Rings B = {Rg(0, (c.y - c.bot * 0.7f) * HW, c.z * HL, 0.1f, 0.1f, 0.12f), Rg(0, (c.y - c.bot) * HW - 0.15f, c.z * HL - 0.02f, 0.09f, 0.08f, 0.1f),
                   Rg(0, (c.y - c.bot) * HW - 0.32f, c.z * HL - 0.06f, 0.05f, 0.04f, 0.05f)};
        CapStart(B, 0.05f, 2); CapEnd(B, 0.05f, 2);
        mb.Loft(I4, B, 10);
        for (int s = -1; s <= 1; s += 2) {
            float h = (f.y + f.top * 0.4f) * HW, z = f.z * HL;
            Vec3 pts[4] = {Vec3(s * 0.35f * HW, h, z), Vec3(s * 0.62f * HW, h + 0.02f, z), Vec3(s * 0.76f * HW, h + 0.08f, z), Vec3(s * 0.8f * HW, h + 0.16f, z - 0.02f)};
            Rings R;
            for (int k = 0; k < 4; k++) { float rd = Lerp(0.045f, 0.012f, k / 3.0f); R.push_back(Rg(pts[k], rd, rd, rd, 2, Vec3(0.45f))); }
            CapEnd(R, 0.015f, 2);
            mb.Loft(I4, R, 8, Vec3(0, 0, 1));
        }
        // shaggy front-leg "chaps" and hump fringe live on the body via the darker front recolour
        M.extra = Add(r, mb, N("shag"));
    }
    // ---- legs.  Vertical budget: upper + cannon + angled pastern + hoof/paw = hip height.
    float hipH = P.bodyY - P.bodyH * 0.12f;
    float pa = spc == SP_WOLF ? 0.7f : 0.45f;
    M.hindRest = spc == SP_WOLF ? 0.5f : 0.4f;
    M.ulF = 0.44f * hipH; M.ulH = 0.44f * hipH / cosf(M.hindRest); M.ll = 0.37f * hipH;
    float pl = 0.12f * hipH, hoofH = hipH * (1 - 0.44f - 0.37f - 0.12f * cosf(pa));
    float legCol = spc == SP_HORSE ? 0.85f : 0.9f;
    {
        float u = M.ulF;
        Rings R = {Rg(0, 0.0f, 0, 1.2f * rr, 1.7f * rr, 1.6f * rr), Rg(0, -0.28f * u, 0.01f * u, 1.25f * rr, 1.6f * rr, 1.4f * rr), Rg(0, -0.55f * u, 0, 1.1f * rr, 1.2f * rr, 1.05f * rr),
                   Rg(0, -0.85f * u, 0, 0.9f * rr, 1.0f * rr, 0.88f * rr), Rg(0, -1.0f * u, 0, 0.85f * rr, 0.92f * rr, 0.85f * rr)};
        for (auto& g : R) g.col = Vec3(legCol);
        CapStart(R, 0.15f * u); CapEnd(R, 0.08f * u);
        mb.Loft(I4, R, 12);
        M.upperF = Add(r, mb, N("upperF"));
        u = M.ulH;
        Rings Hn = {Rg(0, 0.0f, 0, 1.55f * rr, 2.1f * rr, 2.5f * rr), Rg(0, -0.3f * u, 0, 1.35f * rr, 1.45f * rr, 1.9f * rr), Rg(0, -0.65f * u, 0, 1.05f * rr, 0.95f * rr, 1.2f * rr),
                    Rg(0, -0.92f * u, 0, 0.8f * rr, 0.8f * rr, 1.15f * rr), Rg(0, -1.0f * u, 0, 0.75f * rr, 0.75f * rr, 0.95f * rr)};
        for (auto& g : Hn) g.col = Vec3(legCol);
        CapStart(Hn, 0.2f * u); CapEnd(Hn, 0.08f * u);
        mb.Loft(I4, Hn, 12);
        M.upperH = Add(r, mb, N("upperH"));
        float l = M.ll;
        for (int k = 0; k < 2; k++) {
            float tendon = k == 0 ? 1.0f : 1.08f;
            Rings C = {Rg(0, 0.0f, 0, 0.8f * rr, 0.82f * rr, 0.85f * rr * tendon), Rg(0, -0.4f * l, 0, 0.62f * rr, 0.62f * rr, 0.72f * rr * tendon),
                       Rg(0, -0.86f * l, 0, 0.62f * rr, 0.62f * rr, 0.74f * rr), Rg(0, -0.97f * l, -0.05f * rr, 0.74f * rr, 0.75f * rr, 0.9f * rr)};
            for (auto& g : C) g.col = Vec3(legCol * (spc == SP_HORSE ? 0.92f : 1.0f));
            CapStart(C, 0.06f * l, 2); CapEnd(C, 0.05f * l, 2);
            mb.Loft(I4, C, 10);
            (k == 0 ? M.lowerF : M.lowerH) = Add(r, mb, N(k == 0 ? "lowerF" : "lowerH"));
        }
        // pastern (and paw for the wolf), in the fetlock frame
        Vec3 pe(0, -pl * cosf(pa), pl * sinf(pa));
        Rings Pn = {Rg(0, 0.0f, -0.05f * rr, 0.7f * rr, 0.7f * rr, 0.85f * rr), Rg(pe * 0.5f, 0.6f * rr, 0.62f * rr, 0.62f * rr), Rg(pe, 0.6f * rr, 0.62f * rr, 0.6f * rr)};
        for (auto& g : Pn) g.col = Vec3(legCol * 0.9f);
        CapStart(Pn, 0.4f * rr, 2); CapEnd(Pn, 0.3f * rr, 2);
        mb.Loft(I4, Pn, 10);
        if (spc == SP_WOLF) {
            mb.Ellipsoid(T(pe + Vec3(0, -hoofH * 0.45f, 0.5f * rr)), Vec3(1.05f * rr, hoofH * 0.55f, 1.5f * rr), 10, 6, Vec3(0.8f));
            for (int s = -1; s <= 1; s += 2) mb.Ellipsoid(T(pe + Vec3(s * 0.45f * rr, -hoofH * 0.6f, 1.55f * rr)), Vec3(0.45f * rr, hoofH * 0.4f, 0.5f * rr), 6, 4, Vec3(0.6f));
        }
        M.foot = Add(r, mb, N("foot"));
        if (spc != SP_WOLF) {   // hoof: sloped wall, flat sole (untinted dark horn)
            float split = (spc == SP_DEER || spc == SP_ELK || spc == SP_BISON) ? 1.0f : 0.0f;
            Rings Hf = {Rg(pe + Vec3(0, 0.15f * hoofH, -0.05f * rr), 0.66f * rr, 0.7f * rr, 0.66f * rr, 2.3f), Rg(pe + Vec3(0, -0.2f * hoofH, 0.05f * rr), 0.78f * rr, 0.85f * rr, 0.72f * rr, 2.3f),
                        Rg(pe + Vec3(0, -1.0f * hoofH, 0.22f * rr), 0.9f * rr, 1.0f * rr, 0.8f * rr, 2.4f)};
            Hf.push_back(Rg(pe + Vec3(0, -1.0f * hoofH, 0.22f * rr), 0, 0, 0));
            CapStart(Hf, 0.05f * hoofH, 1);
            mb.Loft(I4, Hf, 12);
            if (split > 0) Recolor(mb, 0, [&](const Vec3& p, const Vec3&) { return Vec3(fabsf(p.x) < 0.08f * rr && p.z > pe.z ? 0.4f : 1.0f); });
            M.hoof = Add(r, mb, N("hoof"));
        }
    }
    // ---- tails (tail frame: local -y down the tail)
    switch (spc) {
    case SP_HORSE: {
        M.tailDock = 0.26f;
        Rings D = {Rg(0, 0.03f, 0.02f, 0.06f, 0.06f, 0.06f, 2, Vec3(0.85f)), Rg(0, -0.12f, 0, 0.05f, 0.05f, 0.05f), Rg(0, -0.28f, -0.01f, 0.04f, 0.04f, 0.04f)};
        CapStart(D, 0.03f, 2); CapEnd(D, 0.03f, 2);
        mb.Loft(I4, D, 10);
        M.tail1 = Add(r, mb, N("dock"));
        Rings Hr = {Rg(0, 0.02f, 0, 0.05f, 0.04f, 0.04f), Rg(0, -0.15f, -0.03f, 0.075f, 0.06f, 0.06f), Rg(0, -0.4f, -0.045f, 0.09f, 0.055f, 0.06f),
                    Rg(0, -0.65f, -0.03f, 0.085f, 0.05f, 0.05f, 2, Vec3(0.85f)), Rg(0, -0.82f, 0.0f, 0.055f, 0.035f, 0.035f, 2, Vec3(0.75f)), Rg(0, -0.9f, 0.01f, 0, 0, 0, 2, Vec3(0.7f))};
        CapStart(Hr, 0.03f, 2);
        mb.Loft(I4, Hr, 12);
        M.tail2 = Add(r, mb, N("tailhair"));
        break;
    }
    case SP_WOLF: {
        float s = P.tail;
        Rings R = {Rg(0, 0.02f, 0, 0.03f, 0.03f, 0.03f), Rg(0, -0.3f * s, -0.04f * s, 0.07f, 0.075f, 0.075f), Rg(0, -0.7f * s, -0.03f * s, 0.075f, 0.08f, 0.08f, 2, Vec3(0.8f)),
                   Rg(0, -0.92f * s, 0, 0.05f, 0.05f, 0.05f, 2, Vec3(0.35f))};
        CapStart(R, 0.02f, 2); CapEnd(R, 0.07f * s, 3);
        mb.Loft(I4, R, 10);
        M.tail1 = Add(r, mb, N("tail"));
        break;
    }
    case SP_DEER: case SP_ELK: {
        float s = spc == SP_DEER ? 1.0f : 0.7f;
        Rings R = {Rg(0, 0.0f, 0, 0.04f * s, 0.03f * s, 0.04f * s), Rg(0, -0.06f * s, -0.01f, 0.06f * s, 0.035f * s, 0.05f * s), Rg(0, -0.15f * s, 0, 0.045f * s, 0.03f * s, 0.04f * s)};
        CapStart(R, 0.02f, 2); CapEnd(R, 0.04f * s, 2);
        mb.Loft(I4, R, 8);
        M.tail1 = Add(r, mb, N("tail"));
        break;
    }
    default: {   // bison: rope tail with a tuft
        Rings R = {Rg(0, 0.02f, 0, 0.035f, 0.035f, 0.035f), Rg(0, -0.25f, -0.03f, 0.022f, 0.022f, 0.022f), Rg(0, -0.42f, -0.02f, 0.02f, 0.02f, 0.02f)};
        CapStart(R, 0.02f, 2);
        mb.Loft(I4, R, 8);
        mb.Ellipsoid(T(Vec3(0, -0.5f, -0.02f)), Vec3(0.05f, 0.1f, 0.05f), 8, 6, Vec3(0.6f));
        M.tail1 = Add(r, mb, N("tail"));
        break;
    }
    }
}

static Mat4 RotOnly(const Mat4& m) { Mat4 r = m; r.m[3][0] = r.m[3][1] = r.m[3][2] = 0; return r; }
// rotation about a unit axis (Rodrigues), as a row-vector matrix
static Mat4 AxisAngle(const Vec3& a, float ang) {
    float c = cosf(ang), s = sinf(ang);
    auto rot = [&](const Vec3& v) { return v * c + Cross(a, v) * s + a * (Dot(a, v) * (1 - c)); };
    Vec3 x = rot(Vec3(1, 0, 0)), y = rot(Vec3(0, 1, 0)), z = rot(Vec3(0, 0, 1));
    Mat4 m = Mat4::Identity();
    m.m[0][0] = x.x; m.m[0][1] = x.y; m.m[0][2] = x.z;
    m.m[1][0] = y.x; m.m[1][1] = y.y; m.m[1][2] = y.z;
    m.m[2][0] = z.x; m.m[2][1] = z.y; m.m[2][2] = z.z;
    return m;
}
// rotation taking unit vector a onto unit vector b
static Mat4 RotBetween(const Vec3& a, const Vec3& b) {
    Vec3 ax = Cross(a, b); float sl = Length(ax), c = Clamp(Dot(a, b), -1.0f, 1.0f);
    if (sl < 1e-5f) return Mat4::Identity();
    return AxisAngle(ax / sl, atan2f(sl, c));
}
// two-bone IK: shoulder at S, grip target G, elbow bending toward `pole`. Returns the upper-arm and
// forearm directions (the forearm direction carries on through the wrist to the grip).
static void SolveArm(const Vec3& S, const Vec3& G, const Vec3& pole, float L1, float L2, Vec3& u, Vec3& f) {
    Vec3 t = G - S; float D = Length(t);
    Vec3 th = D > 1e-5f ? t / D : Vec3(0, -1, 0);
    D = Clamp(D, fabsf(L1 - L2) + 1e-3f, (L1 + L2) * 0.999f);
    float a1 = acosf(Clamp((L1 * L1 + D * D - L2 * L2) / (2 * L1 * D), -1.0f, 1.0f));
    Vec3 b = pole - th * Dot(pole, th); float bl = Length(b);
    b = bl > 1e-5f ? b / bl : Normalize(Cross(th, Vec3(1, 0, 0)));
    u = th * cosf(a1) + b * sinf(a1);
    f = Normalize(S + th * D - (S + u * L1));
}

void Characters::LoadHorse(Renderer& r) {
    HorseRig& H = horseRig;
    int id = r.LoadSkinModel("data/chars/horse.chr");
    if (id < 0) id = r.LoadSkinModel("../data/chars/horse.chr");
    if (id < 0) { LogWrite("chr: horse not found, procedural horse"); return; }
    const SkinModel& m = r.SkinModelAt(id);
    H.idle = m.Clip("idle"); H.idle2 = m.Clip("idle3"); H.eat = m.Clip("eat"); H.walk = m.Clip("walk");
    H.gallop = m.Clip("gallop"); H.death = m.Clip("death"); H.stop = m.Clip("stop");
    const char* need[] = {"seat", "horn", "bit_l", "bit_r", "withers", "croup", "belly", "muzzle", "poll"};
    SkinMarker* dst[] = {&H.seat, &H.horn, &H.bit[0], &H.bit[1], &H.withers, &H.croup, &H.belly, &H.muzzle, &H.poll};
    for (int i = 0; i < 9; i++) {
        const SkinMarker* mk = m.Marker(need[i]);
        if (!mk) { LogWrite("chr: horse lacks marker %s", need[i]); return; }
        *dst[i] = *mk;
    }
    if (H.idle < 0 || H.walk < 0 || H.gallop < 0) { LogWrite("chr: horse lacks clips"); return; }
    auto pollY = [&](int clip, u32 f) {
        SkinPose one; one.Reset(m.bones.size());
        one.Add(m.clips[clip], f / m.clips[clip].fps, 1);
        return one.Bone(H.poll.bone).TransformPoint(H.poll.pos).y;
    };
    if (H.eat >= 0) {   // grazing: the stretch of the eat clip with the muzzle in the grass, reaching forward
        // (the lowest poll is the head tucked back between the knees, which reads as a broken neck)
        const SkinClip& c = m.clips[H.eat];
        auto muzzle = [&](u32 f) { SkinPose one; one.Reset(m.bones.size()); one.Add(c, f / c.fps, 1); return one.Bone(H.muzzle.bone).TransformPoint(H.muzzle.pos); };
        float lo = 1e9f;
        std::vector<Vec3> mz(c.frames);
        for (u32 f = 0; f < c.frames; f++) { mz[f] = muzzle(f); lo = std::min(lo, mz[f].y); }
        auto score = [&](u32 f) { return mz[f].z - 3.0f * std::max(0.0f, mz[f].y - lo - 0.06f); };
        u32 best = 0;
        for (u32 f = 0; f < c.frames; f++) if (score(f) > score(best)) best = f;
        u32 a = best, b = best;
        while (a > 0 && score(a - 1) > score(best) - 0.12f) a--;
        while (b + 1 < c.frames && score(b + 1) > score(best) - 0.12f) b++;
        H.eatA = a / c.fps; H.eatB = b / c.fps;
        LogWrite("chr: horse grazes on eat frames %u-%u of %u (muzzle y %.2f z %.2f; lowest y %.2f)", a, b, c.frames, mz[best].y, mz[best].z, lo);
    }
    if (H.stop >= 0) {   // the sliding stop rears up: find its tallest moment for spooks and bumps
        const SkinClip& c = m.clips[H.stop];
        size_t nb = m.bones.size();
        float best = -1;
        (void)nb;
        for (u32 f = 0; f < c.frames; f++) {
            float y = pollY(H.stop, f);
            if (y > best) { best = y; H.rearTime = f / c.fps; }
        }
    }
    H.model = id;
}

void Characters::LoadSkinnedBodies(Renderer& r) {
    LoadHorse(r);
    static const char* names[kBodies] = {"drifter", "townsman", "elder", "rancher", "outlaw", "woman"};
    for (int i = 0; i < kBodies; i++) {
        char path[128];
        snprintf(path, sizeof path, "data/chars/%s.chr", names[i]);
        int id = r.LoadSkinModel(path);
        if (id < 0) { snprintf(path, sizeof path, "../data/chars/%s.chr", names[i]); id = r.LoadSkinModel(path); }
        if (id < 0) { LogWrite("chr: %s not found, procedural people only", names[i]); continue; }
        const SkinModel& m = r.SkinModelAt(id);
        SkinRig& R = rig[i];
        const char* side[2] = {"_l", "_r"};
        auto bone = [&](const char* base, int s) { char n[48]; snprintf(n, sizeof n, "%s%s", base, s >= 0 ? side[s] : ""); return m.Bone(n); };
        R.pelvis = m.Bone("pelvis"); R.spine = m.Bone("spine_01"); R.neck = m.Bone("neck_01"); R.head = m.Bone("head");
        bool ok = R.pelvis >= 0 && R.spine >= 0 && R.head >= 0;
        for (int s = 0; s < 2; s++) {
            R.thigh[s] = bone("thigh", s); R.calf[s] = bone("calf", s); R.foot[s] = bone("foot", s);
            R.upper[s] = bone("upperarm", s); R.lower[s] = bone("lowerarm", s); R.hand[s] = bone("hand", s);
            ok = ok && R.thigh[s] >= 0 && R.calf[s] >= 0 && R.foot[s] >= 0 && R.upper[s] >= 0 && R.lower[s] >= 0 && R.hand[s] >= 0;
        }
        if (!ok) { LogWrite("chr: %s lacks the game_engine bones", names[i]); continue; }
        size_t nb = m.bones.size();
        std::vector<int> st(nb, 0);
        std::function<void(int)> visit = [&](int b) { if (st[b]) return; st[b] = 1; if (m.bones[b].parent >= 0) visit(m.bones[b].parent); R.order.push_back(b); };
        for (size_t b = 0; b < nb; b++) visit((int)b);
        R.thighMid = (m.bones[R.thigh[0]].head + m.bones[R.thigh[1]].head) * 0.5f;
        // finger curl axes: across the knuckles, oriented so a positive angle closes the hand towards the palm
        R.curlSide.assign(nb, -1); R.curlAxis.assign(nb, Vec3(1, 0, 0)); R.curlRelax.assign(nb, 0); R.curlHold.assign(nb, 0);
        R.restQ.assign(nb, Mat4::Identity());
        for (int s = 0; s < 2; s++) {
            int idx1 = bone("index_01", s), pk1 = bone("pinky_01", s), th1 = bone("thumb_01", s);
            if (idx1 < 0 || pk1 < 0) continue;
            Vec3 hh = m.bones[R.hand[s]].head;
            Vec3 across = Normalize(m.bones[idx1].head - m.bones[pk1].head);
            Vec3 down = Normalize((m.bones[idx1].head + m.bones[pk1].head) * 0.5f - hh);
            Vec3 palm = th1 >= 0 ? m.bones[th1].head - hh : Cross(down, across);
            palm = palm - down * Dot(palm, down) - across * Dot(palm, across);
            palm = Length(palm) > 1e-5f ? Normalize(palm) : Cross(down, across);
            auto childOf = [&](int b) { for (size_t c = 0; c < nb; c++) if (m.bones[c].parent == b) return (int)c; return -1; };
            auto dirOf = [&](int b) {
                int ch = b >= 0 ? childOf(b) : -1;
                Vec3 d = ch >= 0 ? m.bones[ch].head - m.bones[b].head : down;
                return Length(d) > 1e-5f ? Normalize(d) : down;
            };
            // the bind pose has the fingers fanned wide and the thumb stuck out sideways: a relaxed hand
            // keeps them close together, the thumb resting in front of the index finger
            int mid1 = bone("middle_01", s);
            Vec3 dMid = mid1 >= 0 ? dirOf(mid1) : down;
            // per-joint curl, index -> pinky closing a little more each finger (as a hand at rest does)
            static const char* names[5] = {"thumb", "index", "middle", "ring", "pinky"};
            static const float relax[5][3] = {{0.10f, 0.18f, 0.22f}, {0.22f, 0.38f, 0.26f}, {0.30f, 0.48f, 0.30f}, {0.38f, 0.56f, 0.32f}, {0.46f, 0.62f, 0.34f}};
            static const float hold[5][3]  = {{0.35f, 0.55f, 0.50f}, {1.15f, 1.45f, 0.95f}, {1.25f, 1.50f, 1.00f}, {1.30f, 1.50f, 1.00f}, {1.35f, 1.45f, 0.95f}};
            static const float together[5] = {0.0f, 0.7f, 0.0f, 0.65f, 0.6f};
            for (size_t b = 0; b < nb; b++) {
                const std::string& n = m.bones[b].name;
                if (n.size() < 3 || n.compare(n.size() - 2, 2, side[s]) != 0) continue;
                int f = -1;
                for (int k = 0; k < 5; k++) if (n.rfind(names[k], 0) == 0) f = k;
                if (f < 0) continue;
                int j = n.find("_01") != std::string::npos ? 0 : (n.find("_02") != std::string::npos ? 1 : 2);
                Vec3 d = dirOf((int)b);
                Mat4 Q = Mat4::Identity();
                if (j == 0 && f > 0) {
                    Vec3 t = Normalize(d + (dMid - d) * together[f]);
                    Q = RotBetween(d, t);
                } else if (j == 0 && f == 0) {
                    // thumb: swing it in toward the palm and down along the index finger
                    Vec3 t = Normalize(down * 0.8f + across * 0.32f + palm * 0.5f);
                    Q = RotBetween(d, Normalize(d + (t - d) * 0.65f));
                }
                Vec3 d2 = Q.TransformDir(d);
                Vec3 pq = Q.TransformDir(palm);
                Vec3 ax = Cross(d2, f == 0 ? Normalize(pq + across * 0.6f) : pq);   // the thumb closes across the palm
                if (Length(ax) < 1e-4f) ax = across;
                R.curlSide[b] = s; R.curlAxis[b] = Normalize(ax); R.restQ[b] = Q;
                R.curlRelax[b] = relax[f][j]; R.curlHold[b] = hold[f][j];
            }
        }
        R.model = id;
    }
}

void Characters::BuildMeshes(Renderer& r) {
    LoadSkinnedBodies(r);
    BuildHuman(r);
    BuildGear(r);
    for (int s = 0; s < 5; s++) BuildQuad(r, (Species)s);
    // saddle, fitted to the horse body profile (saddle frame = body + (0, bodyH/2, -0.02))
    MeshBuilder mb;
    Prop P = GetProp(SP_HORSE);
    std::vector<PR> prof = BodyProfile(SP_HORSE);
    float W = P.bodyW * 0.5f, Hh = P.bodyH * 0.5f, L2 = P.bodyL * 0.5f, oy = -Hh, oz = 0.02f;
    auto backY = [&](float z) { PR q = Interp(prof, (z - oz) / L2); return oy + (q.y + q.top) * Hh; };
    auto surf = [&](float z, float a, float grow) {   // point on the body surface at angle a (0 = right side, pi/2 = top)
        PR q = Interp(prof, (z - oz) / L2);
        return Vec3(cosf(a) * (q.ru * W + grow), oy + q.y * Hh + sinf(a) * (q.top * Hh + grow), z);
    };
    Vec3 leather(0.33f, 0.19f, 0.09f), dark(0.2f, 0.11f, 0.05f), cream(0.7f, 0.6f, 0.45f), red(0.5f, 0.12f, 0.08f), blue(0.18f, 0.22f, 0.3f);
    {   // striped wool blanket
        const int nu = 14, nv = 12;
        std::vector<Vec3> pts, cols;
        for (int v = 0; v < nv; v++)
            for (int u = 0; u < nu; u++) {
                float z = Lerp(-0.4f, 0.36f, v / (float)(nv - 1)), a = Lerp(0.3f, PI - 0.3f, u / (float)(nu - 1));
                pts.push_back(surf(z, a, 0.012f));
                int band = v % 4;
                cols.push_back(v == 0 || v == nv - 1 ? dark : (band == 1 ? red : (band == 2 ? blue : cream)));
            }
        mb.Surface(I4, nu, nv, false, pts, cols, true, true);
        pts.clear(); cols.clear();   // leather skirt under the seat
        for (int v = 0; v < 8; v++)
            for (int u = 0; u < 10; u++) {
                float z = Lerp(-0.34f, 0.3f, v / 7.0f), a = Lerp(0.62f, PI - 0.62f, u / 9.0f);
                pts.push_back(surf(z, a, 0.024f));
                cols.push_back(leather * (v == 0 || v == 7 || u == 0 || u == 9 ? 0.7f : 0.9f));
            }
        mb.Surface(I4, 10, 8, false, pts, cols, true, true);
    }
    {   // seat: cantle, dished seat, swell; horn; skirts
        Rings R;
        float zs[6] = {-0.31f, -0.25f, -0.12f, 0.05f, 0.18f, 0.27f}, lift[6] = {0.11f, 0.06f, 0.03f, 0.035f, 0.07f, 0.1f}, ru[6] = {0.15f, 0.17f, 0.175f, 0.165f, 0.14f, 0.11f};
        for (int k = 0; k < 6; k++) R.push_back(Rg(0, backY(zs[k]) + lift[k] - 0.035f, zs[k], ru[k], 0.035f, 0.06f, 2.6f, leather));
        CapStart(R, 0.02f, 2); CapEnd(R, 0.03f, 2);
        mb.Loft(I4, R, 16, Vec3(0, 1, 0));
        float hy = backY(0.26f) + 0.1f;
        Rings Hn = {Rg(0, hy - 0.02f, 0.25f, 0.025f, 0.025f, 0.025f, 2, leather), Rg(0, hy + 0.08f, 0.27f, 0.022f, 0.022f, 0.022f, 2, leather),
                    Rg(0, hy + 0.09f, 0.275f, 0.045f, 0.05f, 0.045f, 2, leather), Rg(0, hy + 0.105f, 0.28f, 0.045f, 0.05f, 0.045f, 2, leather), Rg(0, hy + 0.11f, 0.28f, 0, 0, 0, 2, leather)};
        mb.Loft(I4, Hn, 10);
        // skirts and fenders hanging on both sides, with stirrups
        for (int s = -1; s <= 1; s += 2) {
            const int nu = 5, nv = 5;
            std::vector<Vec3> pts, cols;
            for (int v = 0; v < nv; v++)
                for (int u = 0; u < nu; u++) {
                    float z = Lerp(-0.1f, 0.1f, u / (float)(nu - 1)) - v * 0.012f, tv = v / (float)(nv - 1);
                    float a = Lerp(0.55f, 0.0f, tv);
                    Vec3 p = surf(z, a, 0.035f);
                    p.y -= tv * 0.12f;
                    p.x *= s;
                    pts.push_back(p);
                    cols.push_back(leather * (0.72f - 0.12f * tv));
                }
            mb.Surface(I4, nu, nv, false, pts, cols, s > 0, true);
            Vec3 st = surf(0.0f, 0.0f, 0.045f); st.x *= s; st.y -= 0.2f;
            Rings Sr = {Rg(st + Vec3(0, 0.06f, 0), 0.012f, 0.03f, 0.03f, 3, dark), Rg(st, 0.02f, 0.05f, 0.05f, 3, dark), Rg(st + Vec3(0, -0.03f, 0), 0.025f, 0.06f, 0.06f, 3, dark)};
            CapEnd(Sr, 0.01f, 2);
            mb.Loft(I4, Sr, 8);
            // saddlebag
            Vec3 bg = surf(-0.42f, 0.25f, 0.06f); bg.x *= s;
            Rings B = {Rg(bg + Vec3(0, 0.08f, 0), 0.045f, 0.13f, 0.13f, 3.5f, dark), Rg(bg, 0.055f, 0.14f, 0.14f, 3.5f, leather * 0.85f), Rg(bg + Vec3(0, -0.1f, 0), 0.05f, 0.13f, 0.13f, 3.5f, leather * 0.85f)};
            CapStart(B, 0.02f, 2); CapEnd(B, 0.03f, 2);
            mb.Loft(I4, B, 12);
        }
        // bedroll behind the cantle
        float by = backY(-0.4f) + 0.07f;
        Rings Bd = {Rg(-0.26f, by, -0.4f, 0.065f, 0.065f, 0.065f, 2, blue * 1.4f), Rg(-0.24f, by, -0.4f, 0.068f, 0.068f, 0.068f, 2, blue * 1.4f),
                    Rg(0.24f, by, -0.4f, 0.068f, 0.068f, 0.068f, 2, blue * 1.4f), Rg(0.26f, by, -0.4f, 0.065f, 0.065f, 0.065f, 2, blue * 1.4f)};
        CapStart(Bd, 0.02f, 2); CapEnd(Bd, 0.02f, 2);
        mb.Loft(I4, Bd, 12, Vec3(0, 1, 0));
        for (int s = -1; s <= 1; s += 2) mb.Box(T(Vec3(s * 0.14f, by, -0.4f)), Vec3(0.012f, 0.072f, 0.072f), dark);
    }
    saddle = Add(r, mb, "c_saddle");
}

// ===================================================================== drawing people
void Characters::DrawHuman(Renderer& r, const HumanPose& p, const Outfit& o, float flash, std::vector<HitSphere>* hits, float dist, const Mat4* rideFrame) {
    bool shadow = dist < 120;
    auto drawP = [&](int mesh, const Mat4& m, const Vec3& tint, float mat) {
        DrawOpts d; d.tint = tint; d.material = mat; d.flash = flash; d.shadow = shadow; d.reflect = dist < 200;
        r.Draw(mesh, m, d);
    };
    // realistic skinned body up close; the procedural skeleton below still animates it
    const bool skin = HasBody(o.body) && dist < kSkinDist;
    auto draw = [&](int mesh, const Mat4& m, const Vec3& tint, float mat) { if (!skin) drawP(mesh, m, tint, mat); };
    Mat4 fHips, fSpine, fNeck, fHead, fThigh[2], fKnee[2], fAnkle[2], fSh[2], fElbow[2], fHand[2];
    bool fHold[2] = {false, false};
    bool closeUp = dist < 45;
    const float shirtMat = MAT_CLOTH + (o.shirtType == 1 ? CLOTH_PLAID : (o.shirtType == 2 ? CLOTH_WOOL : CLOTH_COTTON));
    const float coatMat = o.coatType == 1 ? (float)MAT_LEATHER : MAT_CLOTH + (o.coatType == 2 ? CLOTH_WOOL : CLOTH_CANVAS);
    const float pantsMat = MAT_CLOTH + (o.pantsType == 1 ? CLOTH_DENIM : CLOTH_WOOL);
    const float faceMat = MAT_FACE + Clamp(o.stubble, 0.0f, 1.0f) * 0.88f;
    // --- root frame
    Mat4 root = (rideFrame && p.death <= 0) ? *rideFrame : RY(p.yaw) * T(p.pos);
    const float tGlobal = GetTickCount() * 0.001f;
    const float sd = p.seed * 13.7f;
    const float sp = p.speed;
    const bool onFoot = !p.riding && !p.sitting;
    // death: knees buckle first, then the body goes over backwards and rolls a little to one side
    const float dA = Sm(0.0f, 0.4f, p.death), dB = Sm(0.25f, 1.0f, p.death), alive = p.death > 0 ? 0.0f : 1.0f;
    const float dS = p.deathSide < 0 ? -1.0f : 1.0f;
    // gait: t = 0 at heel strike of the right leg; the left leg is half a cycle behind
    const float cyc = p.walkPhase / TAU;
    const float run = SmoothStep(3.0f, 6.0f, sp) * alive;
    const float moveW = Saturate(sp * 2.5f) * alive * (onFoot ? 1.0f : 0.0f) * (1 - p.swim);
    const float idleW = (1 - Saturate(sp * 3.0f)) * alive * (onFoot ? 1.0f : 0.0f) * (1 - p.swim) * (1 - p.air);
    const float amp = std::min(0.62f, 0.16f + sp * 0.12f);   // stride grows with speed
    auto frac = [](float x) { return x - floorf(x); };
    auto Gc = [](float x, float w) { x -= floorf(x + 0.5f); return expf(-(x * x) / (w * w)); };   // circular bump on [0,1)
    struct LegA { float thigh, knee, foot; };
    auto gait = [&](float t) {
        LegA w, r;
        // walk: stance 60%, loading-response knee flex, heel rocker, push-off, swing flexion
        float a = amp;
        if (t < 0.6f) w.thigh = Lerp(-0.75f * a, 0.55f * a, t / 0.6f);
        else { float u = (t - 0.6f) / 0.4f; w.thigh = Lerp(0.55f * a, -0.75f * a, 0.5f - 0.5f * cosf(PI * u)); }
        float ks = a / 0.6f;
        w.knee = 0.06f + 0.22f * ks * Gc(t - 0.13f, 0.08f) + 1.05f * ks * Gc(t - 0.72f, 0.13f);
        w.foot = (-0.24f * Gc(t, 0.07f) - 0.12f * Gc(t - 0.93f, 0.06f) + 0.55f * Gc(t - 0.6f, 0.075f)) * std::min(1.0f, ks * 1.3f);
        // run: 38% stance, deep stance flex, high heel recovery, reach then retract before strike
        float b = 0.62f;
        if (t < 0.38f) r.thigh = Lerp(-0.55f * b, 0.7f * b, t / 0.38f);
        else {
            float u = (t - 0.38f) / 0.62f;
            r.thigh = Lerp(0.7f * b, -0.95f * b, SmoothStep(0.0f, 0.8f, u)) + 0.4f * b * SmoothStep(0.8f, 1.0f, u);
        }
        r.knee = 0.14f + 0.45f * Gc(t - 0.15f, 0.1f) + 2.0f * Gc(t - 0.62f, 0.17f);
        r.foot = -0.06f * Gc(t, 0.06f) + 0.75f * Gc(t - 0.38f, 0.07f) + 0.25f * Gc(t - 0.62f, 0.12f);
        LegA o{Lerp(w.thigh, r.thigh, run), Lerp(w.knee, r.knee, run), Lerp(w.foot, r.foot, run)};
        return o;
    };
    LegA leg[2];   // 0 left, 1 right
    for (int k = 0; k < 2; k++) {
        float t = frac(cyc + (k ? 0.0f : 0.5f));
        LegA g = gait(t);
        leg[k] = {g.thigh * moveW, Lerp(0.05f, g.knee, moveW), g.foot * moveW};
    }
    // idle: weight shifts from leg to leg every few seconds, the free knee relaxes
    float shift = sinf(tGlobal * 0.42f + sd) * 0.7f + sinf(tGlobal * 0.17f + sd * 2.1f) * 0.3f;
    for (int k = 0; k < 2; k++) {
        float free = Saturate((k ? -shift : shift) * 1.6f) * idleW;
        leg[k].knee += free * 0.22f; leg[k].thigh -= free * 0.08f; leg[k].foot += free * 0.12f;
    }
    // crouch, jump tuck
    for (int k = 0; k < 2; k++) {
        leg[k].thigh += -p.crouch * 0.75f - p.air * (k ? 0.55f : 0.25f) - p.land * 0.35f;
        leg[k].knee += p.crouch * 1.35f + p.air * (k ? 1.1f : 0.6f) + p.land * 0.6f;
        leg[k].foot += -p.crouch * 0.55f + p.air * 0.35f - p.land * 0.2f;
    }
    // hips rest on whichever leg reaches the ground (keeps the stance foot planted and gives the gait its bob)
    auto reach = [&](const LegA& g) {
        float ankle = 0.06f + 0.13f * sinf(std::max(0.0f, g.foot + g.thigh + g.knee - 0.05f) * 0.8f) * moveW;
        return 0.45f * cosf(g.thigh) + 0.44f * cosf(g.thigh + g.knee) + ankle;
    };
    float hipY = std::max(reach(leg[0]), reach(leg[1]));
    float tR = frac(cyc);
    hipY += run * moveW * 0.06f * (Gc(tR - 0.44f, 0.07f) + Gc(tR - 0.94f, 0.07f));   // flight phase
    hipY += p.air * 0.25f;
    if (p.riding) hipY = 0.0f;
    else if (p.sitting) hipY = 0.48f;
    // swimming: body pitched forward near the surface
    hipY = Lerp(hipY, 1.05f, p.swim);
    // death sink
    hipY = Lerp(hipY - 0.38f * dA, 0.13f, dB);
    float sway = onFoot ? (leg[1].thigh - leg[0].thigh) * 0.0f + sinf(cyc * TAU) * 0.035f * moveW * (1 - run * 0.5f) : 0.0f;   // pelvic list
    float hipShiftX = shift * 0.03f * idleW;
    sway += shift * 0.045f * idleW;
    float pelvisYaw = (leg[1].thigh - leg[0].thigh) * (0.16f - run * 0.05f);
    float bank = p.lean * alive;
    Mat4 hips = RX(-dB * PI * 0.5f + p.swim * 1.2f) * RZ(sway + bank + dS * dB * 0.22f) * RY(pelvisYaw + dS * dB * 0.3f) * T(Vec3(hipShiftX, hipY, 0)) * root;
    fHips = hips;
    float bulk = o.bulk;
    Mat4 B = S(Vec3(bulk, 1, 0.55f + 0.45f * bulk));
    float lb = 0.6f + 0.4f * bulk;

    // --- legs
    float legSwing[2] = {0, 0};
    for (int s = -1; s <= 1; s += 2) {
        int k = s > 0;
        float swing, knee, footA, splay = 0, footTwist = 0;
        if (p.riding && !p.death) { swing = -0.9f; knee = 1.05f; splay = s * 0.42f; footA = -0.45f; footTwist = -s * 0.35f; }
        else if (p.sitting && !p.death) { swing = -1.5f; knee = 1.5f; footA = -0.1f; }
        else {
            swing = leg[k].thigh; knee = leg[k].knee;
            footA = leg[k].foot - swing - knee * 0.92f;   // world foot angle -> ankle angle
            // swim: frog kick
            float kick = sinf(tGlobal * 3.2f + k * PI);
            swing = Lerp(swing, -0.35f + kick * 0.3f, p.swim); knee = Lerp(knee, 0.6f + kick * 0.5f, p.swim); splay = Lerp(splay, s * 0.15f, p.swim);
            footA = Lerp(footA, 0.6f, p.swim);
            // dying: buckle, then lie with one leg bent
            float lieSwing = k ? -0.22f : 0.08f, lieKnee = k ? 0.45f : 0.08f;
            swing = Lerp(Lerp(swing, -0.55f, dA), lieSwing, dB); knee = Lerp(Lerp(knee, 1.35f, dA), lieKnee, dB);
            footA = Lerp(footA, 0.35f, std::max(dA, dB)); splay += s * 0.12f * dB;
        }
        legSwing[k] = swing;
        Mat4 thighJ = Joint(hips, Vec3(s * 0.105f * bulk, 0, 0), swing, 0, splay);
        draw(H.thigh, S(Vec3(lb, 1, lb)) * thighJ, o.pants, pantsMat);
        Mat4 kneeJ = Joint(thighJ, Vec3(0, -0.45f, 0), knee);
        draw(H.shin, kneeJ, o.pants * 0.95f, pantsMat);
        Mat4 ankle = Joint(kneeJ, Vec3(0, -0.44f, 0), footA, footTwist);
        draw(H.boot, ankle, o.boots, MAT_LEATHER);
        fThigh[k] = thighJ; fKnee[k] = kneeJ; fAnkle[k] = ankle;
        if (hits && !p.riding) hits->push_back({kneeJ.TransformPoint(Vec3(0, 0.05f, 0)), 0.12f, 2});
    }
    draw(H.pelvis, B * hips, o.pants, pantsMat);
    draw(H.gunbelt, B * hips, Vec3(0.42f, 0.33f, 0.18f), MAT_LEATHER);
    draw(H.gunbeltBrass, B * hips, Vec3(1), MAT_METAL);
    // --- torso
    const float rel = Sm(0.0f, 0.12f, p.reload) * (1 - Sm(0.85f, 1.0f, p.reload));
    const float talkN = sinf(tGlobal * 2.3f + sd) * 0.6f + sinf(tGlobal * 3.7f + sd * 1.3f) * 0.4f;
    float gallopRide = p.riding ? SmoothStep(4.0f, 11.0f, sp) : 0.0f;
    float lean = p.riding ? 0.1f + gallopRide * 0.22f + sinf(cyc * TAU * 2) * 0.03f * gallopRide
                          : (run * 0.2f * moveW + (p.aiming ? 0.05f : 0) + p.crouch * 0.42f + p.air * 0.12f + p.land * 0.25f + rel * 0.12f);
    lean += -p.hurt * 0.35f;
    lean += sinf(cyc * TAU * 2 + 0.6f) * 0.025f * moveW;                  // trunk nods with each step
    lean = Lerp(Lerp(lean, 0.45f, dA), -0.05f, dB);
    lean = Lerp(lean, -0.9f, p.swim);                                      // head up out of the water
    // longarm: shouldered when aiming (stance bladed, left shoulder toward the target), otherwise carried
    // across the body in both hands; slung on the back when the hands are busy (riding, sitting, swimming)
    const bool rifleAim = p.weapon == 2 && p.aiming && p.death <= 0;
    const bool rifleHands = p.weapon == 2 && p.death <= 0 && !p.riding && !p.sitting && p.swim < 0.3f && (p.aiming || p.talk < 0.5f);
    const float kBlade = 0.7f;
    float twist = p.aiming ? Clamp(p.aimYaw, -1.2f, 1.2f) * 0.6f : -pelvisYaw * 1.9f;   // shoulders counter the pelvis
    if (rifleAim) twist += kBlade;
    twist += p.hurt * p.hurtSide * 0.35f + dS * dB * 0.25f + talkN * 0.06f * p.talk;
    float breatheRate = 1.6f + run * 1.6f, breathe = sinf(tGlobal * breatheRate + sd) * (0.006f + run * 0.006f);
    Mat4 spine = Joint(hips, Vec3(0, 0.02f, 0), lean, twist, -sway * 0.7f - bank * 0.4f);
    fSpine = spine;
    // rifle frame in the spine's space, and the two grip points the hands go to
    Mat4 rifleL = Mat4::Identity(); Vec3 gripL[2];
    if (rifleHands) {
        Vec3 d, ref, origin;
        if (rifleAim) {
            // aim direction from the root frame, re-expressed in the (twisted, leaning) spine frame
            float ya = Clamp(p.aimYaw, -1.2f, 1.2f), pa = p.aimPitch;
            Vec3 dw = RotOnly(root).TransformDir(Vec3(sinf(ya) * cosf(pa), -sinf(pa), cosf(ya) * cosf(pa)));
            d = Normalize(RotOnly(spine).Inverse().TransformDir(dw));
            ref = Vec3(0, 1, 0);
            origin = Vec3(0.11f, 0.6f, 0.1f) + d * 0.44f;        // butt in the right shoulder pocket
        } else {
            d = Normalize(Vec3(-0.55f, 0.45f, 0.7f));            // low port: muzzle up and left, across the chest
            ref = Vec3(0.25f, 0.2f, 1.0f);
            float bob = sinf(cyc * TAU * 2) * 0.012f * moveW;
            origin = Vec3(0.13f, 0.215f + bob, 0.2f) + d * 0.07f;
        }
        Vec3 up = ref - d * Dot(ref, d); up = Normalize(up);
        Vec3 rx = Cross(up, d);
        rifleL = Mat4::FromBasis(rx, up, d, origin);
        gripL[1] = rifleL.TransformPoint(Vec3(0, -0.035f, -0.07f));                      // right hand: wrist of the stock
        gripL[0] = rifleL.TransformPoint(Vec3(0, -0.03f, rifleAim ? 0.22f : 0.24f));     // left hand: fore-end
    }
    const Mat4 rifleW = rifleL * spine;
    draw(H.torso, S(Vec3(1 + breathe, 1, 1 + breathe)) * B * spine, o.shirt, shirtMat);
    draw(H.belt, B * spine, Vec3(0.42f, 0.33f, 0.18f), MAT_LEATHER);
    if (o.hasCoat) {
        draw(H.coat, S(Vec3(1 + breathe, 1, 1 + breathe)) * B * spine, o.coat, coatMat);
        if (o.coatType == 2) draw(H.collar, S(Vec3(1 + breathe, 1, 1 + breathe)) * B * spine, o.collar, MAT_FUR);
        for (int k = 0; k < 2; k++) {
            float s = k ? 1.0f : -1.0f;
            float ang, flare = 0;
            if (p.riding) { ang = 0.35f; flare = s * 0.55f; }
            else if (p.sitting) ang = -1.1f;
            else {
                ang = 0.04f + legSwing[k] * 0.75f + run * 0.35f + sinf(tGlobal * 7.0f + s) * 0.04f * run;
                ang = std::max(ang, -0.55f);
            }
            Mat4 pivot = RZ(flare) * RX(ang) * spine;
            draw(k ? H.tailR : H.tailL, B * pivot, o.coat * 0.96f, coatMat);
        }
    }
    // holstered revolver on the right hip
    const bool gunInHand = p.weapon == 1 && (p.aiming || p.riding || p.reload > 0);
    Mat4 holsterM = RX(1.3f) * RZ(0.08f) * T(Vec3(0.19f * bulk, 0.04f, 0.035f)) * hips;
    draw(H.holster, holsterM, Vec3(1), MAT_LEATHER);
    if (!gunInHand) draw(revolver, holsterM, Vec3(1), MAT_METAL);
    Mat4 neck = Joint(spine, Vec3(0, 0.62f, 0), 0);
    if (hits) {
        hits->push_back({spine.TransformPoint(Vec3(0, 0.38f, 0)), 0.24f, 0});
        hits->push_back({spine.TransformPoint(Vec3(0, 0.1f, 0)), 0.2f, 0});
    }
    // --- head: idle glances, looking where the player looks, stabilised against the gait
    float glance = sinf(tGlobal * 0.31f + sd) * 0.6f + sinf(tGlobal * 0.83f + sd * 0.7f) * 0.25f;
    glance = (glance < 0 ? -1.0f : 1.0f) * SmoothStep(0.25f, 0.75f, fabsf(glance)) * 0.55f;   // holds, then turns
    float headPitch, headYaw;
    if (p.aiming) { headPitch = p.aimPitch * 0.6f; headYaw = Clamp(p.aimYaw, -1.2f, 1.2f) * 0.4f; }
    if (rifleAim) { headYaw -= kBlade; headPitch += 0.12f; }   // eyes down the sights
    else {
        headPitch = -lean * 0.45f + p.lookPitch * 0.5f + rel * 0.45f - sinf(cyc * TAU * 2 + 0.6f) * 0.02f * moveW;
        float lookW = Saturate(fabsf(p.look) * 4.0f);
        headYaw = Lerp(glance * idleW * (1 - p.talk), Clamp(p.look, -1.1f, 1.1f) * 0.75f, lookW) - twist * 0.75f * (1 - lookW);
        headPitch += talkN * 0.05f * p.talk;
    }
    headPitch += p.hurt * -0.3f;
    headPitch = Lerp(Lerp(headPitch, 0.5f, dA), -0.15f, dB);
    headYaw = Lerp(headYaw, dS * 0.7f, dB);
    Mat4 headJ = Joint(neck, Vec3(0, 0.02f, 0), headPitch, headYaw);
    fNeck = neck; fHead = headJ;
    draw(H.neck, headJ, o.skin, MAT_SKIN);
    draw(H.head, headJ, o.skin, faceMat);
    if (closeUp) draw(H.eyes, headJ, Vec3(1), MAT_EYE);
    draw(H.hair, headJ, o.hair, MAT_HAIR);
    if (o.beard) draw(H.beard, headJ, o.hair, MAT_HAIR);
    if (o.hasBandana) draw(H.bandana, headJ, o.bandana, MAT_CLOTH + CLOTH_COTTON);
    if (o.hasHat) {
        int hm = o.hatStyle == 1 ? H.hatBowler : (o.hatStyle == 2 ? H.hatFlat : H.hatCowboy);
        draw(hm, T(Vec3(0, 0.232f, -0.004f)) * RX(-0.06f) * headJ, o.hat, MAT_FELT);
    }
    if (hits) hits->push_back({headJ.TransformPoint(Vec3(0, 0.15f, 0)), 0.13f, 1});

    // --- arms
    const int idleStyle = (int)(p.seed * 7.0f) % 3;   // 0 relaxed, 1 thumbs in the belt, 2 hands loose and wider
    for (int s = -1; s <= 1; s += 2) {
        int k = s > 0;
        float sx, sz = s * 0.045f, el, wristT = 0;
        bool right = s > 0;
        bool aimArm = p.aiming && p.weapon > 0 && (right || p.weapon == 2);
        if (aimArm) {
            sx = p.aimPitch - PI / 2 + p.recoil * 0.25f;
            sz = right ? 0.0f : -0.45f;
            el = right ? 0.0f : -0.6f;
            if (p.weapon == 2 && right) { sx += 0.2f; el = -0.9f; sz = 0.25f; }
        } else if (p.riding) {
            // hands on the reins, rising and falling with the gait
            float bounce = sinf(cyc * TAU * 2) * 0.06f * gallopRide;
            sx = -0.6f - gallopRide * 0.15f + bounce; el = -0.9f - gallopRide * 0.2f; sz = s * 0.15f;
        } else if (p.handsUp > 0.01f) { sx = -2.75f * p.handsUp; el = -1.25f * p.handsUp; sz = s * 0.4f * p.handsUp; }
        else if (p.wave > 0 && right) { sx = -2.6f * p.wave; el = -0.6f * p.wave + sinf(tGlobal * 12.0f) * 0.3f * p.wave; sz = 0.3f * p.wave; }
        else if (p.sitting) { sx = 0.05f; el = -0.85f; sz = s * 0.05f; }   // upper arms hang, forearms angle down onto the thighs
        else {
            // walking: arms swing with the opposite leg, a beat behind, elbows bend as they come forward
            const LegA& opp = leg[k ? 0 : 1];
            float sw = opp.thigh * (0.85f - run * 0.1f);
            sx = sw * moveW;
            el = (-0.16f - run * 1.15f - std::max(0.0f, -sw) * 0.55f) * moveW;
            sz += s * run * 0.06f;
            // idle styles
            float iw = idleW;
            if (idleStyle == 1) { sx += 0.3f * iw; sz += s * 0.38f * iw; el += -0.85f * iw; }
            else if (idleStyle == 2) { sz += s * 0.1f * iw; el += -0.12f * iw; sx += sinf(tGlobal * 0.5f + sd + k) * 0.04f * iw; }
            else { el += (-0.14f + sinf(tGlobal * 1.6f + sd) * 0.02f) * iw; }
            // crouch: hands forward for balance; jump: arms up
            sx += 0.1f * p.crouch - 0.7f * p.air; el += -0.45f * p.crouch - 0.4f * p.air; sz += s * 0.2f * p.air;
            // talking: hands gesture
            if (p.talk > 0) {
                float gN = sinf(tGlobal * (2.1f + k * 0.9f) + sd + k * 1.7f) * 0.5f + 0.5f;
                float use = right ? 1.0f : 0.55f;
                sx = Lerp(sx, -0.2f - gN * 0.3f * use, p.talk * use); el = Lerp(el, -0.85f - gN * 0.35f, p.talk * use);
                sz = Lerp(sz, s * (0.18f + gN * 0.2f), p.talk * use); wristT = (gN - 0.5f) * 0.6f * p.talk;
            }
            // reloading: gun brought to the chest, the off hand feeds cartridges
            if (rel > 0) {
                float feed = sinf(p.reload * PI * 12.0f) * 0.12f;
                if (right) { sx = Lerp(sx, -0.3f, rel); sz = Lerp(sz, -0.28f, rel); el = Lerp(el, -1.0f, rel); }
                else { sx = Lerp(sx, -0.25f + feed, rel); sz = Lerp(sz, 0.32f, rel); el = Lerp(el, -1.2f - feed, rel); }
            }
            // swimming: breaststroke
            float st = tGlobal * 3.2f;
            sx = Lerp(sx, -2.4f + sinf(st) * 0.6f, p.swim); sz = Lerp(sz, s * (0.5f + cosf(st) * 0.4f), p.swim); el = Lerp(el, -0.5f + sinf(st) * 0.4f, p.swim);
            // flinch
            sx += p.hurt * -0.4f * (right == (p.hurtSide > 0) ? 1.0f : 0.3f);
        }
        // dying (whatever the arms were doing: seated, aiming, riding): they fly up as the knees go, then lie at the sides
        if (p.death > 0) {
            // on his back "forward" is the sky, so lying arms swing back a touch (onto the ground) with the elbows nearly straight
            float lieUp = k ? 0.12f : 0.06f;
            sx = Lerp(Lerp(sx, -0.7f, dA), lieUp, dB); sz = Lerp(sz, s * (k ? 0.5f : 0.3f), dB); el = Lerp(Lerp(el, -0.5f, dA), -0.08f, dB);
            wristT *= 1 - dB;
        }
        Mat4 sh = Joint(spine, Vec3(s * 0.228f * bulk, 0.535f, 0), sx, 0, sz + s * 0.06f);
        if (rifleHands) {
            // hands on the rifle: solve the arm onto its grip point
            Vec3 S(s * 0.228f * bulk, 0.535f, 0), u, f;
            Vec3 pole = rifleAim ? (right ? Vec3(0.75f, -0.6f, -0.1f) : Vec3(-0.25f, -1.0f, 0.0f))
                                 : (right ? Vec3(0.6f, -0.5f, -0.5f) : Vec3(-0.5f, -0.8f, 0.0f));
            SolveArm(S, gripL[k], pole, 0.3f, 0.285f + 0.065f, u, f);
            Vec3 Y = u * -1.0f, Z = f - u * Dot(f, u);
            Z = Length(Z) > 1e-4f ? Normalize(Z) : Normalize(Cross(Y, Vec3(1, 0, 0)));
            sh = Mat4::FromBasis(Cross(Y, Z), Y, Z, S) * spine;
            el = -acosf(Clamp(Dot(u, f), -1.0f, 1.0f));
            wristT = 0;
        }
        Vec3 sleeve = o.hasCoat ? o.coat : o.shirt;
        float sleeveMat = o.hasCoat ? coatMat : shirtMat;
        draw(H.upperArm, sh, sleeve, sleeveMat);
        Mat4 elbow = Joint(sh, Vec3(0, -0.3f, 0), el);
        draw(H.forearm, elbow, sleeve * 0.97f, sleeveMat);
        Mat4 hand = Joint(elbow, Vec3(0, -0.285f, 0), wristT, (aimArm || rifleHands) ? 0.0f : s * 0.2f);
        bool holding = (right && gunInHand) || rifleHands || p.riding || (p.sitting && !aimArm && p.death <= 0);   // seated: loose fists on the thighs (or the reins)
        fSh[k] = sh; fElbow[k] = elbow; fHand[k] = hand; fHold[k] = holding || (idleStyle == 1 && idleW > 0.5f && !p.talk);
        draw(holding ? H.fist[right] : H.handOpen[right], hand, o.skin, MAT_SKIN);
        if (right && gunInHand) draw(revolver, RX(PI / 2 - rel * 0.9f) * T(Vec3(0, -0.07f, 0.02f)) * hand, Vec3(1), MAT_METAL);
    }
    // rifle in the hands, or slung diagonally across the back (muzzle up over the right shoulder)
    const Mat4 slungL = Mat4::FromBasis(Vec3(0, 0, -1), Normalize(Vec3(-0.89f, 0.45f, 0)), Normalize(Vec3(0.45f, 0.89f, 0)), Vec3(-0.07f, 0.24f, -0.19f));
    if (p.weapon == 2) draw(rifle, rifleHands ? rifleW : slungL * spine, Vec3(1), MAT_DEFAULT);
    if (!skin) return;

    // ---- realistic body: every bone takes its rotation from the matching procedural joint
    const SkinRig& R = rig[o.body];
    const SkinModel& M = r.SkinModelAt(R.model);
    const size_t nb = std::min<size_t>(M.bones.size(), 64);
    Mat4 Rw[64], pal[64]; Vec3 pos[64];
    const Mat4* src[64] = {};
    src[R.pelvis] = &fHips; src[R.spine] = &fSpine; src[R.head] = &fHead;
    if (R.neck >= 0) src[R.neck] = &fNeck;
    for (int k = 0; k < 2; k++) {
        src[R.thigh[k]] = &fThigh[k]; src[R.calf[k]] = &fKnee[k]; src[R.foot[k]] = &fAnkle[k];
        src[R.upper[k]] = &fSh[k]; src[R.lower[k]] = &fElbow[k]; src[R.hand[k]] = &fHand[k];
    }
    const Mat4 rootR = RotOnly(root);
    const float dy = (onFoot || p.death > 0) ? R.thighMid.y - 0.95f : 0.0f;   // keep the real legs' feet on the ground

    for (int b : R.order) {
        if (b >= (int)nb) continue;
        int par = M.bones[b].parent;
        const Mat4& Rp = par >= 0 ? Rw[par] : rootR;
        const Vec3& hb = M.bones[b].head;
        if (b == R.pelvis) pos[b] = fHips.TransformPoint(hb - R.thighMid + Vec3(0, dy, 0));
        else if (par >= 0) pos[b] = pos[par] + Rp.TransformDir(hb - M.bones[par].head);
        else pos[b] = root.TransformPoint(hb);
        int armK = -1, armJ = -1;
        for (int k = 0; k < 2 && rifleHands; k++) {
            if (b == R.upper[k]) { armK = k; armJ = 0; }
            else if (b == R.lower[k]) { armK = k; armJ = 1; }
            else if (b == R.hand[k]) { armK = k; armJ = 2; }
        }
        if (src[b]) Rw[b] = RotOnly(*src[b]);
        if (armK >= 0 && src[b]) {
            // the real body's arms differ in length from the procedural ones: re-solve them onto the grips
            static Mat4 qFore[2];
            int k = armK;
            if (armJ == 0) {
                Vec3 vU = M.bones[R.lower[k]].head - hb, vF = M.bones[R.hand[k]].head - M.bones[R.lower[k]].head;
                float L1 = Length(vU), L2 = Length(vF) + 0.07f;
                Vec3 G = rifleW.TransformPoint(Vec3(0, k ? -0.035f : -0.03f, k ? -0.07f : (rifleAim ? 0.22f : 0.24f)));   // grip, world
                Vec3 poleL = rifleAim ? (k ? Vec3(0.75f, -0.6f, -0.1f) : Vec3(-0.25f, -1.0f, 0.0f)) : (k ? Vec3(0.6f, -0.5f, -0.5f) : Vec3(-0.5f, -0.8f, 0.0f));
                Vec3 u, f;
                SolveArm(pos[b], G, RotOnly(fSpine).TransformDir(poleL), L1, L2, u, f);
                Rw[b] = Rw[b] * RotBetween(Normalize(Rw[b].TransformDir(vU)), u);
                Mat4 Rl = RotOnly(fElbow[k]);
                qFore[k] = RotBetween(Normalize(Rl.TransformDir(vF)), f);
            } else Rw[b] = Rw[b] * qFore[k];
        }
        else if (src[b]) {}
        else if (R.curlSide[b] >= 0) Rw[b] = R.restQ[b] * AxisAngle(R.curlAxis[b], fHold[R.curlSide[b]] ? R.curlHold[b] : R.curlRelax[b]) * Rp;
        else Rw[b] = Rp;
        pal[b] = T(hb * -1.0f) * Rw[b] * T(pos[b]);
    }
    SkinDrawOpts so;
    so.flash = flash; so.shadow = shadow; so.reflect = dist < 200;
    for (auto& t : so.tint) t = Vec4(1, 1, 1, 0);
    so.tint[SS_TOP] = Vec4(o.shirt, 0.85f);
    so.tint[SS_BOTTOM] = Vec4(o.pants, 0.8f);
    so.tint[SS_FEET] = Vec4(o.boots, 0.55f);
    // light hair has to cover more of the dark hair texture beneath it, or blond comes out muddy brown
    float hl = Clamp((o.hair.x * 0.3f + o.hair.y * 0.59f + o.hair.z * 0.11f - 0.07f) / 0.1f, 0.0f, 1.0f);
    so.tint[SS_HAIR] = Vec4(o.hair, 0.6f + 0.3f * hl);
    so.tint[SS_BROWS] = Vec4(o.hair * (1.0f - 0.25f * hl), 0.45f + 0.35f * hl);   // brows a shade darker than the hair
    so.tint[SS_COAT] = Vec4(o.coat, 0.9f);
    so.tint[SS_BODY] = Vec4(o.hair, -(Clamp(o.stubble, 0.0f, 1.0f) + (o.beard ? 1.0f : 0.0f)));   // stubble / beard from the skin map's mask
    // the coat layer (models built with tools/make_humans.py): canvas duster knee length, leather and wool a hip-length
    // jacket, and without a coat the same garment cut into a waistcoat
    so.variant = o.hasCoat ? (o.coatType == 0 ? 0 : 1) : 2;
    {   // woven fabrics: shirt cotton / plaid flannel / wool; trousers wool / denim / striped cassimere; coat canvas / leather / wool, waistcoat
        float h = o.stubble * 5.17f + o.bulk * 9.3f; h -= floorf(h);
        so.fabric[SS_TOP] = 10.0f + (float)Clamp(o.shirtType, 0, 2);
        so.fabric[SS_BOTTOM] = o.pantsType == 1 ? 21.0f : (h < 0.4f ? 22.0f : 20.0f);
        so.fabric[SS_COAT] = o.hasCoat ? 30.0f + (float)Clamp(o.coatType, 0, 2) : 33.0f;
    }
    if (!o.hasCoat && o.hasVest) so.tint[SS_COAT] = Vec4(o.vest, 0.92f);
    else if (!o.hasCoat) so.hideSlots |= 1u << SS_COAT;
    so.hatOn = o.hasHat;
    r.DrawSkinned(R.model, pal, so);

    // gear fitted to the real body
    const Vec3 leatherCol(0.24f, 0.15f, 0.075f);   // oiled dark-brown gun leather
    {
        float sx = (M.hipHalfW + 0.014f) / 0.177f, sz = (M.hipHalfD + 0.014f) / 0.125f;
        Mat4 beltM = S(Vec3(sx, 1, sz)) * T(M.hipCenter - Vec3(0, 0.05f, 0)) * pal[R.pelvis];
        drawP(H.gunbelt, beltM, leatherCol, MAT_LEATHER);
        drawP(H.gunbeltBrass, beltM, Vec3(1), MAT_METAL);
        drawP(H.pouch, RY(-0.25f) * T(Vec3(-(M.hipHalfW + 0.024f), M.hipCenter.y - 0.035f, M.hipCenter.z + 0.03f)) * pal[R.pelvis], leatherCol * 1.35f, MAT_LEATHER);
        Mat4 holsterS = RX(1.3f) * RZ(0.08f) * T(Vec3(M.hipHalfW + 0.016f, M.hipCenter.y - 0.012f, M.hipCenter.z + 0.035f)) * pal[R.pelvis];
        drawP(H.holster, holsterS, Vec3(0.66f, 0.62f, 0.6f), MAT_LEATHER);   // darker, matching the oiled gun belt
        if (!gunInHand) drawP(revolver, holsterS, Vec3(1), MAT_METAL);
    }
    if (o.hasHat) {
        int hm = o.hatStyle == 1 ? H.hatBowler : (o.hatStyle == 2 ? H.hatFlat : H.hatCowboy);
        float hs = Clamp((M.headWidth + 0.032f) / 0.182f, 0.9f, 1.06f);   // sized over the hair, not the bare skull
        drawP(hm, S(Vec3(hs)) * RX(-0.13f) * T(M.crown + Vec3(0, -0.054f, -0.012f)) * pal[R.head], o.hat, MAT_FELT);   // clears the hair's volume
    }
    if (o.hasBandana && R.neck >= 0) drawP(H.neckerchief, T(M.bones[R.neck].head) * pal[R.neck], o.bandana, MAT_CLOTH + CLOTH_COTTON);
    Mat4 handR = T(M.bones[R.hand[1]].head) * pal[R.hand[1]];
    if (gunInHand) drawP(revolver, RX(PI / 2 - rel * 0.9f) * T(Vec3(0, -0.085f, 0.02f)) * handR, Vec3(1), MAT_METAL);
    if (p.weapon == 2) {
        if (rifleHands) drawP(rifle, rifleW, Vec3(1), MAT_DEFAULT);
        else drawP(rifle, Mat4::FromBasis(Vec3(0, 0, -1), Normalize(Vec3(-0.89f, 0.45f, 0)), Normalize(Vec3(0.45f, 0.89f, 0)), Vec3(-0.07f, 0.24f, -0.19f + M.hipCenter.z)) * T(M.bones[R.spine].head) * pal[R.spine], Vec3(1), MAT_DEFAULT);
    }
}

Vec3 Characters::MuzzlePos(const HumanPose& p, const Mat4* rideFrame) const {
    Mat4 root = rideFrame ? *rideFrame : RY(p.yaw) * T(p.pos);
    float hipY = p.riding ? 0.0f : 0.95f;
    Vec3 local(0.18f, hipY + 0.55f, 0.65f + (p.weapon == 2 ? 0.5f : 0));
    Mat4 m = RY(Clamp(p.aimYaw, -1.2f, 1.2f)) * root;
    return m.TransformPoint(local);
}

// ===================================================================== drawing animals
// Realistic horse: the walk, gallop, idle, grazing and death clips are blended from the pose and played in
// step with the gait phase. Returns the rider frame (origin at the rider's hips on the saddle seat).
Mat4 Characters::DrawHorseSkinned(Renderer& r, const QuadPose& p, const HorseLook& look, float flash, std::vector<HitSphere>* hits, float dist) {
    const HorseRig& H = horseRig;
    const SkinModel& m = r.SkinModelAt(H.model);
    size_t nb = m.bones.size();
    static SkinPose pose;
    static std::vector<Mat4> pal;
    pose.Reset(nb);
    pal.resize(nb);
    float tg = GetTickCount() * 0.001f + fmodf(fabsf(p.pos.x * 1.7f + p.pos.z * 0.9f), 60.0f);   // per-horse offset
    float sp = p.speed;
    float cyc = p.phase - floorf(p.phase);
    if (p.death > 0 && H.death >= 0) {
        const SkinClip& c = m.clips[H.death];
        pose.Add(c, p.death * c.Duration(), 1);
    } else {
        float moving = SmoothStep(0.05f, 0.7f, sp);
        float gal = SmoothStep(2.8f, 4.8f, sp);
        float base = 1 - Saturate(p.rear);
        float still = (1 - moving) * base;
        float graze = H.eat >= 0 ? Saturate(p.headLow) : 0;
        float alt = H.idle2 >= 0 ? SmoothStep(0.85f, 0.97f, sinf(tg * 0.05f)) : 0;   // now and then a different idle
        pose.Add(m.clips[H.idle], tg, still * (1 - graze) * (1 - alt));
        if (alt > 0) pose.Add(m.clips[H.idle2], tg, still * (1 - graze) * alt);
        if (graze > 0) pose.Add(m.clips[H.eat], H.eatA + (H.eatB - H.eatA) * (0.5f - 0.5f * cosf(tg * 0.8f)), still * graze);
        pose.Add(m.clips[H.walk], cyc * m.clips[H.walk].Duration(), moving * (1 - gal) * base);
        pose.Add(m.clips[H.gallop], cyc * m.clips[H.gallop].Duration(), moving * gal * base);
        if (p.rear > 0 && H.stop >= 0) pose.Add(m.clips[H.stop], H.rearTime, Saturate(p.rear));
    }
    Mat4 root = RX(p.pitch) * RZ(p.roll) * RY(p.yaw) * T(p.pos);
    for (size_t b = 0; b < nb; b++) pal[b] = pose.Bone(b) * root;
    auto at = [&](const SkinMarker& mk) { return pal[mk.bone].TransformPoint(mk.pos); };

    SkinDrawOpts o;
    bool paint = look.blaze;   // Juniper and horses with a blaze are paints; the rest solid, dyed
    o.variant = paint ? 0 : 1;
    if (!paint) o.tint[SS_BODY] = Vec4(look.coat.x, look.coat.y, look.coat.z, 0.85f);
    o.tint[SS_HAIR] = Vec4(look.mane.x, look.mane.y, look.mane.z, 1);
    o.tint[SS_EYES] = Vec4(0.012f, 0.009f, 0.007f, 1);
    o.hideSlots = p.saddled ? 0 : ((1u << SS_TOP) | (1u << SS_BOTTOM) | (1u << SS_FEET));
    o.flash = flash; o.shadow = dist < 160; o.reflect = dist < 250;
    o.center = at(H.seat); o.radius = 1.8f;
    r.DrawSkinned(H.model, pal.data(), o);

    if (hits) {
        Vec3 wi = at(H.withers), cr = at(H.croup), be = at(H.belly), mu = at(H.muzzle), po = at(H.poll);
        Vec3 mid = (wi + cr) * 0.5f, down = (be - mid) * 0.5f;   // barrel centre line, croup to chest
        static const float along[4] = {-0.15f, 0.3f, 0.75f, 1.15f};
        for (float t : along) hits->push_back({Lerp(cr, wi, t) + down, 0.36f, 0});
        hits->push_back({Lerp(wi, po, 0.5f) - Vec3(0, 0.08f, 0), 0.2f, 0});   // neck
        hits->push_back({Lerp(po, mu, 0.55f), 0.17f, 1});
    }
    // rider frame: the hips sit a hand above the seat leather, carried by the saddle's spine bone
    Mat4 frame = T(H.seat.pos + Vec3(0, 0.09f, -0.03f)) * pose.Bone(H.seat.bone) * root;
    if (p.saddled && dist < 80 && rein >= 0) {   // reins: bit ring, down the side of the neck, up to the hands
        Vec3 right = Normalize(Vec3(root.m[0][0], root.m[0][1], root.m[0][2]));
        Vec3 neckMid = Lerp(at(H.withers), at(H.poll), 0.42f);
        DrawOpts dd; dd.tint = Vec3(0.06f, 0.035f, 0.02f); dd.material = MAT_DEFAULT; dd.shadow = dist < 40; dd.reflect = false;
        for (int s = 0; s < 2; s++) {
            float sd = s ? 1.0f : -1.0f;
            Vec3 pts[3] = {at(H.bit[s]), neckMid + right * (sd * 0.125f) - Vec3(0, 0.10f, 0), frame.TransformPoint(Vec3(sd * 0.08f, 0.06f, 0.40f))};
            for (int k = 0; k < 2; k++) {
                Vec3 d = pts[k + 1] - pts[k];
                float len = Length(d);
                if (len > 0.01f) r.Draw(rein, S(Vec3(0.008f, 0.008f, len)) * OrientTo(pts[k], d, Vec3(0, 1, 0)), dd);
            }
        }
    }
    return frame;
}

Mat4 Characters::DrawQuadruped(Renderer& r, Species spc, const QuadPose& p, const HorseLook& look, float flash, std::vector<HitSphere>* hits, float dist, bool antlers) {
    if (spc == SP_HORSE && horseRig.model >= 0) return DrawHorseSkinned(r, p, look, flash, hits, dist);
    bool shadow = dist < 140;
    auto draw = [&](int mesh, const Mat4& m, const Vec3& tint, float mat) {
        if (mesh < 0) return;
        DrawOpts d; d.tint = tint; d.material = mat; d.flash = flash; d.shadow = shadow; d.reflect = dist < 250;
        r.Draw(mesh, m, d);
    };
    Prop P = GetProp(spc);
    const QuadMeshes& M = Q[spc];
    // death: the legs fold, the body sinks, then rolls onto its side
    const float dA = Sm(0.0f, 0.35f, p.death), dB = Sm(0.2f, 1.0f, p.death);
    Mat4 root = RZ(dB * PI * 0.5f) * T(Vec3(0, dB * P.bodyW * 0.4f, 0)) * RX(p.pitch) * RZ(p.roll) * RY(p.yaw) * T(p.pos);
    float sp = p.death > 0 ? 0.0f : p.speed;
    // gaits blend smoothly: walk (lateral four-beat), trot (diagonal pairs), gallop (rotary)
    float wTrot = SmoothStep(1.8f, 3.2f, sp) * (1 - SmoothStep(6.0f, 8.0f, sp)), wGal = SmoothStep(6.0f, 8.0f, sp), wWalk = 1 - wTrot - wGal;
    static const float offW[4] = {0, 0.5f, 0.75f, 0.25f}, offT[4] = {0, 0.5f, 0.5f, 0}, offG[4] = {0, 0.12f, 0.55f, 0.65f};
    float off[4];
    for (int i = 0; i < 4; i++) off[i] = offW[i] * wWalk + offT[i] * wTrot + offG[i] * wGal;
    float duty = 0.64f * wWalk + 0.5f * wTrot + 0.4f * wGal;
    float amp = (0.22f + std::min(sp, 2.5f) * 0.08f) * wWalk + 0.42f * wTrot + 0.62f * wGal;
    float lift = 0.55f * wWalk + 0.85f * wTrot + 1.1f * wGal;
    float moving = SmoothStep(0.03f, 0.3f, sp);
    amp *= moving;
    float gallop = SmoothStep(7, 12, sp);
    float bob = moving * (sinf(p.phase * TAU * 2) * (0.015f * wWalk + 0.03f * wTrot) + sinf(p.phase * TAU) * 0.05f * wGal);
    float rockPitch = wGal * sinf(p.phase * TAU + 0.5f) * 0.07f * moving;
    float tGlobal = GetTickCount() * 0.001f;
    float breathe = 1 + sinf(tGlobal * (1.2f + gallop * 2.5f) + p.pos.x) * (0.008f + gallop * 0.012f);
    float sink = P.bodyY * 0.42f * dA * (1 - dB);
    Mat4 body = RX(rockPitch - p.rear * 0.7f) * T(Vec3(0, P.bodyY + bob + p.rear * 0.4f - sink, 0)) * root;
    Vec3 coat = look.coat * 1.15f;
    draw(M.body, S(Vec3(breathe, breathe, 1)) * body, coat, MAT_COAT);
    if (hits) {
        hits->push_back({body.TransformPoint(Vec3(0, 0, P.bodyL * 0.25f)), std::max(P.bodyW, P.bodyH) * 0.55f, 0});
        hits->push_back({body.TransformPoint(Vec3(0, 0, -P.bodyL * 0.25f)), std::max(P.bodyW, P.bodyH) * 0.55f, 0});
    }
    // legs: stance sweeps the hoof back along the ground, swing lifts and folds the leg forward
    Vec3 hoofTint = spc == SP_BISON ? Vec3(0.06f, 0.05f, 0.045f) : Vec3(0.12f, 0.1f, 0.08f);
    float idleShift = sinf(tGlobal * 0.35f + p.pos.z) * (1 - moving);   // resting a hind leg now and then
    for (int i = 0; i < 4; i++) {
        bool front = i < 2;
        int side = (i % 2 == 0) ? -1 : 1;
        float t = p.phase + off[i]; t -= floorf(t);
        float sw, kn;
        if (t < duty) { float u = t / duty; sw = Lerp(amp, -amp, u); kn = 0.04f * moving; }
        else { float u = (t - duty) / (1 - duty); sw = Lerp(-amp, amp, 0.5f - 0.5f * cosf(PI * u)); kn = sinf(PI * powf(u, 0.8f)) * amp * lift * 1.25f; }
        if (!front) { float rest = Saturate(idleShift * side * 2.0f); kn += rest * 0.35f; sw += rest * 0.08f; }
        // dying: fold under, then lie with the legs loose
        sw = Lerp(Lerp(sw, front ? -0.5f : 0.4f, dA), 0.25f * side + (front ? -0.2f : 0.2f), dB);
        kn = Lerp(Lerp(kn, 1.5f, dA), 0.35f, dB);
        if (front && p.rear > 0) { sw = -1.2f * p.rear; kn = 1.6f * p.rear; }
        float rest = front ? 0.0f : M.hindRest;
        Vec3 hip(side * P.bodyW * (front ? 0.24f : 0.26f), -P.bodyH * 0.12f, (front ? 1 : -1) * P.bodyL * 0.34f);
        Mat4 upper = Joint(body, hip, sw + rest);
        draw(front ? M.upperF : M.upperH, upper, coat, MAT_COAT);
        Mat4 lower = Joint(upper, Vec3(0, -(front ? M.ulF : M.ulH), 0), (front ? kn : -kn * 0.8f) - rest);
        bool sock = look.socksOn && (i == 0 || i == 3);
        draw(front ? M.lowerF : M.lowerH, lower, sock ? look.socks : coat, MAT_COAT);
        Mat4 foot = Joint(lower, Vec3(0, -M.ll, 0), kn * (front ? 0.9f : 1.0f));
        draw(M.foot, foot, sock ? look.socks : coat, MAT_COAT);
        draw(M.hoof, foot, hoofTint, MAT_DEFAULT);
    }
    // neck and head: nods with the walk, stretches out at the gallop, drops when dying
    float headDown = Lerp(p.headLow, 0.75f, dB);
    float nod = moving * (sinf(p.phase * TAU * 2 + 0.8f) * 0.07f * wWalk + sinf(p.phase * TAU + 1.0f) * 0.08f * wGal);
    float neckA = P.neckAng + headDown * 1.6f + gallop * 0.3f - p.rear * 0.6f + nod + dA * 0.4f * (1 - dB);
    Mat4 neck = Joint(body, Vec3(0, P.bodyH * P.neckY, P.bodyL * P.neckZ), neckA);
    draw(M.neck, neck, coat, MAT_COAT);
    if (M.mane >= 0) draw(M.mane, neck, look.mane, MAT_COAT);
    float headTotal = P.headAng + headDown * 0.75f - gallop * 0.25f + sinf(tGlobal * 0.7f + p.pos.z) * 0.05f * (1 - gallop) + nod * 0.6f;
    float headYaw = sinf(tGlobal * 0.31f + p.pos.x * 0.7f) * 0.18f * (1 - gallop) * (1 - headDown);
    Mat4 headJ = Joint(neck, Vec3(0, P.neckLen, 0), headTotal - neckA, headYaw);
    draw(M.head, headJ, coat, MAT_COAT);
    if (look.blaze) {
        DrawOpts d; d.tint = Vec3(0.9f); d.material = MAT_COAT; d.flash = flash; d.shadow = false; d.reflect = false;
        r.Draw(M.head, S(Vec3(0.35f, 1.012f, 1.0f)) * T(Vec3(0, 0.004f, 0.006f)) * headJ, d);
    }
    if (spc == SP_HORSE) draw(M.extra, headJ, look.mane, MAT_COAT);
    if (spc == SP_BISON) draw(M.extra, headJ, look.mane, MAT_COAT);
    if (antlers) draw(antler, S(Vec3(spc == SP_ELK ? 1.7f : 1.0f)) * T(M.antlerPos) * headJ, Vec3(1), MAT_DEFAULT);
    if (hits) hits->push_back({headJ.TransformPoint(Vec3(0, -P.headW * 0.3f, P.headL * 0.4f)), P.headW * 1.1f, 1});
    // tail
    float tailSwish = sinf(p.phase * TAU * 0.5f + tGlobal * 1.5f) * 0.25f + sinf(tGlobal * 0.9f + p.pos.x) * 0.15f;
    float tailBase = (spc == SP_WOLF ? 0.9f : (spc == SP_HORSE ? 0.5f : 0.35f)) + gallop * 0.6f;
    Mat4 tail = Joint(body, Vec3(0, P.bodyH * (spc == SP_HORSE ? 0.36f : 0.28f), -P.bodyL * 0.48f), tailBase, tailSwish);
    Vec3 tailTint = spc == SP_DEER ? Vec3(0.92f, 0.9f, 0.86f) : (spc == SP_WOLF || spc == SP_ELK ? coat : look.mane);
    draw(M.tail1, tail, spc == SP_HORSE ? coat : tailTint, MAT_COAT);
    if (M.tail2 >= 0) {
        Mat4 tail2 = Joint(tail, Vec3(0, -M.tailDock * 0.85f, 0), -0.35f + gallop * 0.2f, tailSwish * 0.8f);
        draw(M.tail2, tail2, look.mane, MAT_COAT);
    }
    // saddle, bridle, reins + rider frame
    Mat4 saddleFrame = T(Vec3(0, P.bodyH * 0.5f, -0.02f)) * body;
    if (p.saddled) {
        draw(saddle, saddleFrame, Vec3(1), MAT_LEATHER);
        draw(M.bridle, headJ, Vec3(1), MAT_LEATHER);
        if (dist < 80)
            for (int s = -1; s <= 1; s += 2) {
                Vec3 a = headJ.TransformPoint(Vec3(s * M.bitPos.x, M.bitPos.y, M.bitPos.z));
                Vec3 b = saddleFrame.TransformPoint(Vec3(s * 0.08f, 0.2f, 0.36f));
                Vec3 d = b - a;
                float len = Length(d);
                if (len > 0.01f) draw(rein, S(Vec3(0.007f, 0.007f, len)) * OrientTo(a, d, Vec3(0, 1, 0)), Vec3(0.22f, 0.12f, 0.06f), MAT_DEFAULT);
            }
    }
    return T(Vec3(0, 0.15f, -0.06f)) * saddleFrame;
}

void Characters::DrawBird(Renderer& r, const Vec3& pos, const Vec3& dir, float flap, float size, const Vec3& color, float dist) {
    Mat4 root = OrientTo(pos, dir, Vec3(0, 1, 0));
    DrawOpts d; d.tint = color * 1.6f; d.material = MAT_COAT; d.shadow = dist < 60; d.reflect = false;
    r.Draw(birdBody, S(Vec3(size)) * root, d);
    float a = sinf(flap) * 0.7f;
    for (int k = 0; k < 2; k++) {
        float s = k ? 1.0f : -1.0f;
        r.Draw(birdWing[k], S(Vec3(size)) * RZ(s * a) * T(Vec3(s * 0.08f * size, 0.03f * size, 0)) * root, d);
    }
}
