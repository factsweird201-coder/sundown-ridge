// ===================================================================== meshes
// Instanced low-poly meshes: trees, rocks, buildings, people, horses, animals.
// Vertex colour rgb = albedo, a = wind-sway weight. Instance data at t0.

struct VIn { float3 pos : POSITION; float3 nrm : NORMAL; float4 col : COLOR; };
struct VOut
{
    float4 pos : SV_Position;
    float3 wpos : TEXCOORD0;
    float3 nrm : TEXCOORD1;
    float4 col : TEXCOORD2;     // rgb albedo, a emissive
    float4 prm : TEXCOORD3;     // x unused, y flash, z fade, w material
    float3 lpos : TEXCOORD4;    // object-space position (for procedural detail)
    float3 lnrm : TEXCOORD5;    // object-space normal
    float4 fol : TEXCOORD6;     // trees: xy card uv, z layer/8, w kind (|normal|: 2.x card, 3 conifer bark, 4 broadleaf bark)
};

float3 Wind(float3 w, float weight, float strength)
{
    if (weight * strength <= 0.0) return 0;
    // same travelling gust field as the grass, so wind visibly rolls through trees and meadow together
    float ph = windInfo.z;
    float2 wd = normalize(windInfo.xy + float2(1e-4, 0));
    float gust = tNoise.SampleLevel(sWrap, w.xz * 0.011 - wd * ph * 0.055, 0).r;
    gust = saturate((gust - 0.3) * 2.0);
    float sway = sin(ph * 1.1 + dot(w.xz, float2(0.13, 0.09))) * 0.35 + sin(ph * 2.7 + w.x * 0.41 + w.z * 0.37) * 0.15;
    float push = 0.25 + gust * 1.1;
    float3 dir = float3(wd.x, 0, wd.y);
    return (dir * (push + sway * (0.4 + gust)) + float3(0, -0.08, 0) * push) * weight * strength * groundAmbient.w;
}

float3 ToWorld(Instance I, float3 p)
{
    float4 p4 = float4(p, 1);
    return float3(dot(I.r0, p4), dot(I.r1, p4), dot(I.r2, p4));
}
float3 DirToWorld(Instance I, float3 n) { return float3(dot(I.r0.xyz, n), dot(I.r1.xyz, n), dot(I.r2.xyz, n)); }
// Foliage card lookup. The mips keep alpha-test coverage for isotropic LOD; plain isotropic LOD makes
// edge-on cards pick a very coarse mip (big square blocks), anisotropic picks a fine one (needles thin
// out and pines go see-through). Near-isotropic LOD, sharpened a little, keeps the coverage.
float4 FoliageTex(float2 uv, float layer)
{
    float3 dim; tFoliage.GetDimensions(dim.x, dim.y, dim.z);
    float2 dx = ddx(uv) * dim.xy, dy = ddy(uv) * dim.xy;
    float lmax = max(dot(dx, dx), dot(dy, dy)), lmin = min(dot(dx, dx), dot(dy, dy));
    float lod = 0.5 * log2(max(lmax, 1e-8)) - 0.75;
    return tFoliage.SampleLevel(sClamp, float3(uv, layer), lod);
}
// rounds off foliage card corners so leaf clusters never show the straight edge of their quad
float CardMask(float2 uv)
{
    float2 e = abs(uv * 2.0 - 1.0);
    float r = length(e) + (tNoise.SampleLevel(sWrap, uv * 0.35 + 0.17, 0).r - 0.5) * 0.3;
    return saturate((0.98 - r) * 5.0) * saturate((1.0 - max(e.x, e.y)) * 12.0);
}

VOut MeshVS(VIn v, Instance I)
{
    VOut o;
    float3 w = ToWorld(I, v.pos);
    float a = v.col.a;
    float swayW = a <= 0.61 ? a : 0.0;
    w += Wind(w, swayW * v.pos.y, I.params.x);
    o.wpos = w;
    o.nrm = normalize(DirToWorld(I, v.nrm));
    o.col = float4(v.col.rgb * I.color.rgb, I.color.a);
    float nl = length(v.nrm);
    o.fol = float4(v.col.rgb, nl > 1.5 ? nl : 0.0);
    if (nl > 1.5 && nl < 2.6)
    {
        // foliage card: colour carries uv; per-tree hue/brightness variation from the instance position
        float hv = Hash12(float2(I.r0.w, I.r2.w) * 0.37);
        o.col.rgb = I.color.rgb * lerp(float3(0.85, 0.88, 0.9), float3(1.12, 1.08, 0.95), hv);
        // leaf flutter on the outer cards
        w += Wind(w, a * 0.15, I.params.x) * sin(windInfo.z * 7.0 + dot(w, float3(1.7, 2.3, 1.1))) ;
    }
    o.prm = float4(a, I.params.yzw);
    o.lpos = v.pos;
    o.lnrm = v.nrm;
    o.pos = mul(float4(w, 1), viewProj);
    return o;
}

struct SOut { float4 pos : SV_Position; float fade : TEXCOORD0; float4 fol : TEXCOORD1; };
SOut MeshShadowVS(VIn v, Instance I)
{
    float3 w = ToWorld(I, v.pos);
    float swayW = v.col.a <= 0.61 ? v.col.a : 0.0;
    w += Wind(w, swayW * v.pos.y, I.params.x);
    float4x4 m = float4x4(dp0, dp1, dp2, dp3);
    SOut o;
    o.pos = mul(float4(w, 1), m);
    o.fade = I.params.z;
    float nl = length(v.nrm);
    o.fol = float4(v.col.rgb, nl > 1.5 ? nl : 0.0);
    return o;
}
void MeshShadowPS(SOut i)
{
    // alpha test before any other discard: derivatives after a discard are undefined on Metal/WebGPU
    float a = FoliageTex(i.fol.xy, round(i.fol.z * 8.0)).a * CardMask(i.fol.xy);
    if (i.fol.w > 1.5 && i.fol.w < 2.6 && a < (i.fol.z < 0.06 ? 0.36 : 0.5)) discard;
    if (i.fade < 0.999 && Hash12(i.pos.xy) > i.fade) discard;
}


// ---------------------------------------------------------------- detail helpers
// Bump mapping from screen-space derivatives of a procedural height h (metres).
float3 BumpN(float3 N, float3 P, float h)
{
    float3 dpx = ddx(P), dpy = ddy(P);
    float dhx = ddx(h), dhy = ddy(h);
    float3 r1 = cross(dpy, N), r2 = cross(N, dpx);
    float det = dot(dpx, r1);
    float3 grad = sign(det) * (dhx * r1 + dhy * r2);
    float3 r = abs(det) * N - grad;
    float l2 = dot(r, r);
    return (l2 > 1e-24 && dot(r, N) > 0) ? r * rsqrt(l2) : N;
}
// fades procedural detail out once its period gets close to a pixel
float DetailFade(float coord, float period) { return saturate(1.6 - fwidth(coord) / period * 2.0); }
float Band(float x, float a, float b, float fw) { return saturate((x - a) / fw + 0.5) * saturate((b - x) / fw + 0.5); }
float TriNoise(float3 p, float3 ln)
{
    float3 w = ln * ln; w *= w; w /= dot(w, 1.0) + 1e-5;
    return NoiseP(p.yz) * w.x + NoiseP(p.xz + 0.37) * w.y + NoiseP(p.xy + 0.71) * w.z;
}
static const float3 kHeadC = float3(0, 0.155, 0.006);
static const float3 kHeadA = float3(0.091, 0.117, 0.103);
float3 HeadDirL(float3 lp) { return normalize((lp - kHeadC) / kHeadA); }
float Gs(float x, float w) { return exp(-(x * x) / (w * w)); }

// Material ids (Renderer.h): 0 default 1 foliage 2 wood 3 skin 4 metal 6 rock 7 animal coat
// 8.x cloth (.0 cotton .2 plaid .4 wool .6 denim .8 canvas) 9 leather 10 hair 11 felt 12 fur
// 13.x face (+stubble) 14 building (vertex-alpha sub-materials) 15 eye
float4 MeshPS(VOut i, bool front : SV_IsFrontFace) : SV_Target
{
    // foliage alpha test first, while the whole quad is still alive for the uv derivatives
    bool isCard = i.fol.w > 1.5 && i.fol.w < 2.6;
    float4 tfCard = 0;
    if (isCard)
    {
        tfCard = FoliageTex(i.fol.xy, round(i.fol.z * 8.0));
        if (tfCard.a * CardMask(i.fol.xy) < (i.fol.z < 0.06 ? 0.36 : 0.5)) discard;
    }
    // dithered fade for LOD / distance transitions
    if (i.prm.z < 0.999 && Hash12(i.pos.xy) > i.prm.z) discard;
    float3 P = i.wpos;
    if (misc.w > 0.5 && P.y < worldInfo.z - 0.2) discard;
    float3 N = normalize(i.nrm);
    float3 albedo = i.col.rgb;
    float mat = i.prm.w;
    int mid = (int)(mat + 0.02);
    float mv = mat - mid;
    float va = i.prm.x;
    float3 lp = i.lpos;
    float3 ln = normalize(i.lnrm);

    // ground-contact darkening
    float hT = TerrainHeight(P.xz);
    float ao = saturate(0.55 + (P.y - hT) * 0.6);

    // anti-aliased plank seams (computed outside the material branches for valid derivatives)
    float bx = (lp.y + lp.x * 0.02) * 2.6;
    float bfw = max(fwidth(bx), 1e-4);
    float seam = saturate((0.06 - frac(bx)) / bfw + 0.5);
    seam = lerp(seam, 0.06, saturate(bfw * 2.5));
    if (i.fol.w > 1.5 && i.fol.w < 2.6)    // alpha-tested foliage card
    {
        float4 tf = tfCard;
        // leaves brushing the camera dissolve instead of filling the screen with giant cards
        float camD = length(P - camPos.xyz);
        if (Hash12(i.pos.xy) > saturate((camD - 0.5) / 0.9)) discard;
        float cao = saturate((i.fol.w - 2.0) / 0.4);
        float3 alb = tf.rgb * i.col.rgb;
        alb = lerp(alb, kSnowAlbedo, PropSnow(P, N.y * 0.55 + 0.55) * 0.85);   // snow-laden boughs
        float3 V = normalize(camPos.xyz - P);
        float shadowF = misc.w > 0.5 ? 1.0 : SunShadow(P, N);
        shadowF = lerp(shadowF, 1.0, 0.22);   // some light always filters through the leaves
        float occl = lerp(0.35, 1.0, cao);
        float3 cf = ShadeSurface(alb, N, P, shadowF, occl, 10, 0.04, 0.45);
        // light scattered through the leaves when looking toward the sun
        float VL = saturate(dot(-V, sunDir.xyz));
        float back = saturate(-dot(N, sunDir.xyz) * 0.5 + 0.5);
        cf += alb * float3(0.9, 1.05, 0.45) * sunColor.rgb * (pow(VL, 4.0) * 0.8 + 0.06) * back * shadowF * CloudShadow(P) * occl;
        cf = lerp(cf, float3(1.2, 0.25, 0.15), i.prm.y);
        return float4(ApplyFog(cf, P), 1);
    }
    if (i.fol.w > 2.6)                     // bark: photoscanned, object-space triplanar
    {
        float layer = i.fol.w > 3.5 ? 17.0 : 16.0;
        float3 avg = layer > 16.5 ? pow(float3(0.396, 0.361, 0.282), 2.2) : pow(float3(0.409, 0.331, 0.259), 2.2);
        float3 q = lp / (layer > 16.5 ? 1.1 : 1.4);
        float3 bw = pow(abs(ln), 4.0); bw /= dot(bw, 1.0);
        float4 ax = tMatA.Sample(sWrap, float3(q.zy, layer)), ay = tMatA.Sample(sWrap, float3(q.xz, layer)), az = tMatA.Sample(sWrap, float3(q.xy, layer));
        float4 bx = tMatB.Sample(sWrap, float3(q.zy, layer)), by = tMatB.Sample(sWrap, float3(q.xz, layer)), bz = tMatB.Sample(sWrap, float3(q.xy, layer));
        float4 ta = ax * bw.x + ay * bw.y + az * bw.z;
        float2 nx = bx.xy * 2 - 1, ny = by.xy * 2 - 1, nz = bz.xy * 2 - 1;
        float3 tnO = float3(0, -nx.y, nx.x * sign(ln.x)) * bw.x + float3(ny.x, 0, -ny.y) * bw.y + float3(-nz.x * sign(ln.z), -nz.y, 0) * bw.z;
        float3 tnW = tnO;   // trees only yaw, so the object-space bump direction is close enough
        float3 ratio = ta.rgb / avg;
        ratio = lerp(ratio, Luma(ratio).xxx, 0.35);
        float3 alb = ratio * i.col.rgb;
        float3 Nb = normalize(N + tnW * 1.2);
        alb = lerp(alb, kSnowAlbedo, PropSnow(P, Nb.y));
        float shadowB = misc.w > 0.5 ? 1.0 : SunShadow(P, N);
        float3 cb = ShadeSurface(alb, Nb, P, shadowB, ao * lerp(1.0, ta.a, 0.8), 16, 0.04, 0.15);
        cb = lerp(cb, float3(1.2, 0.25, 0.15), i.prm.y);
        return float4(ApplyFog(cb, P), 1);
    }
    bool foliage = mid == 1 || (va > 0.02 && va < 0.61);
    if (foliage)                           // foliage: translucent, wrap lit, colour noise (cheap path)
    {
        float n = NoiseP(P.xz * 0.21 + P.y * 0.13);
        albedo *= 0.8 + 0.45 * n;
        albedo = lerp(albedo, kSnowAlbedo, PropSnow(P, N.y * 0.55 + 0.55) * 0.8);
        float3 V = normalize(camPos.xyz - P);
        float trans = pow(saturate(dot(-V, sunDir.xyz)), 4.0) * 0.6;
        albedo += i.col.rgb * trans * 0.8;
        ao *= 0.65 + 0.35 * saturate(lp.y * 0.15);
        if (!front) N = -N;
        float shadowF = misc.w > 0.5 ? 1.0 : SunShadow(P, N);
        float3 cf = ShadeSurface(albedo, N, P, shadowF, ao, 16, 0.02, 0.6);
        cf = lerp(cf, float3(1.2, 0.25, 0.15), i.prm.y);
        return float4(ApplyFog(cf, P), 1);
    }
    if (!front) N = -N;
    float3 V = normalize(camPos.xyz - P);
    float distCam = length(camPos.xyz - P);
    Surf s = MakeSurf(albedo, N);
    s.ao = ao;
    float3 extra = 0;          // added radiance (hair highlights, glass glow)
    float nightLit = va > 0.95 ? 1.0 : 0.0;

    if (mid == 2)                          // wood props: grain + board seams
    {
        float g = NoiseP(float2(lp.x * 0.6 + lp.z * 0.6, lp.y * 9.0));
        if (va < 0.95) s.albedo *= (0.78 + 0.35 * g) * (1 - 0.4 * seam);
        s.rough = 0.85;
    }
    else if (mid == 3 || mid == 13)        // skin (13 = face, fraction = stubble)
    {
        float blot = NoiseP(lp.xy * 9.0 + lp.z * 7.0);
        float pores = NoiseP(float2(lp.x + lp.z, lp.y) * 60.0) + NoiseGP(float2(lp.x - lp.z, lp.y) * 140.0) - 1.0;
        float3 sk = s.albedo * (0.94 + 0.12 * blot);
        float oil = 0.0, stub = 0.0, poreAmp = 0.00012;
        if (mid == 13)
        {
            float3 d = HeadDirL(lp);
            float front = saturate((d.z - 0.55) * 3);
            float ax = abs(d.x);
            // blood flow: nose, cheeks, ears, lips warmer; eye sockets slightly darker/cooler
            float red = 0.45 * Gs(d.y + 0.2, 0.12) * Gs(d.x, 0.14) * front + 0.2 * Gs(d.y + 0.08, 0.16) * Gs(ax - 0.5, 0.18) * saturate(d.z)
                      + 0.4 * saturate((ax - 0.9) * 8);
            sk *= lerp(1.0, float3(1.05, 0.93, 0.9), saturate(red));
            // weathered: sun-darkened forehead/nose, fine creases at the eye corners and forehead
            sk *= 1 - 0.08 * saturate(d.y * 2) * front;
            float lines = NoiseP(float2(d.x * 3.0, d.y * 40.0)) * Gs(d.y - 0.45, 0.12) * front + NoiseGP(float2(d.y * 30.0, d.x * 4.0)) * Gs(ax - 0.62, 0.07) * Gs(d.y - 0.13, 0.1);
            sk *= 1 - 0.12 * saturate(lines * 1.5 - 0.3);
            // eyebrows: short dark hairs following the brow arch
            float bx = ax - 0.31, by = d.y - 0.265 + 0.12 * bx * bx - 0.03 * bx;
            float brow = Gs(by, 0.035) * Gs(bx, 0.17) * front;
            float bh = NoiseP(float2((d.x + d.y * 0.6) * 60.0, d.y * 8.0));
            sk = lerp(sk, sk * 0.25, saturate(brow * (0.6 + 0.8 * bh)) * 0.85);
            float sock = Gs(length(float2(ax - 0.34, d.y - 0.15)), 0.17) * front;
            sk *= 1 - 0.18 * sock;
            oil = Gs(d.y + 0.15, 0.25) * Gs(d.x, 0.2) * front + 0.6 * Gs(d.y - 0.42, 0.18) * front;   // T-zone
            // stubble: lower face, jaw, upper lip, under the chin
            float edge = lerp(-0.40, -0.12, saturate((ax - 0.22) / 0.55)) + 0.18 * Gs(d.z - 0.15, 0.15) * saturate((ax - 0.8) * 6);
            float region = smoothstep(edge + 0.07, edge - 0.05, d.y) * smoothstep(-0.55, -0.1, d.z);
            region = max(region, Gs(d.y + 0.385, 0.05) * Gs(d.x, 0.27) * front);
            region *= 1 - Gs(d.y + 0.475, 0.04) * Gs(d.x, 0.19) * front;               // lips stay clear
            float lon = atan2(d.x, d.z), lat = d.y;
            float hairs = NoiseP(float2(lon * 22.0, lat * 26.0)) * 0.6 + NoiseGP(float2(lon * 61.0, lat * 70.0)) * 0.6;
            float fadeH = DetailFade(lon * 61.0, 0.5);
            stub = saturate(mv * 1.12) * region;
            float dots = lerp(0.55, saturate((hairs - 0.35) * 2.5), fadeH);
            sk = lerp(sk, sk * float3(0.32, 0.29, 0.28), stub * (0.45 + 0.55 * dots));
            poreAmp *= 1 + stub;
        }
        s.albedo = sk;
        s.N = BumpN(N, P, pores * poreAmp * DetailFade(lp.y * 140.0, 1.0));
        s.wrap = float3(0.32, 0.17, 0.12);
        s.rough = lerp(0.52, 0.36, saturate(oil)) + stub * 0.25;
        s.f0 = 0.028;
        s.specOcc = 0.75 + 0.25 * saturate(pores + 0.5);
    }
    else if (mid == 4)                     // gun metal: blued steel, worn edges
    {
        float n = NoiseP(lp.xz * 40.0 + lp.y * 23.0);
        s.metal = 1.0; s.albedo = lerp(float3(0.06, 0.065, 0.075), float3(0.32, 0.31, 0.3), saturate(n * n * 1.5)) * 1.0;
        s.rough = 0.32 + 0.25 * n;
        if (Luma(albedo) > 0.4) { s.albedo = albedo; s.rough = 0.3; }   // brass buckles/cartridges
    }
    else if (mid == 6)                     // rock: noisy surface detail
    {
        float n = FbmTexP(float2(P.x + P.y * 0.7, P.z - P.y * 0.5) / 7.0);
        s.albedo *= 0.7 + 0.6 * n;
        float n2 = NoiseP(float2(P.x * 0.5 + P.z * 0.3, P.y * 0.5));
        s.N = normalize(N + (n2 - 0.5) * 0.5);
        s.albedo = lerp(s.albedo, float3(0.18, 0.22, 0.09), saturate(s.N.y - 0.6) * 0.8 * (1 - BiomeAt(P.xz).r));
        s.rough = 0.85;
    }
    else if (mid == 7)                     // horse/animal coat: short hair sheen
    {
        float n = TriNoise(lp * 14.0, ln);
        s.albedo *= 0.9 + 0.2 * n;
        s.rough = 0.55; s.sheen = 0.35; s.wrap = 0.2;
        s.N = BumpN(N, P, (n - 0.5) * 0.0015);
    }
    else if (mid == 8)                     // cloth
    {
        float r = max(length(lp.xz), 0.04);
        float u = atan2(lp.x, lp.z) * r, v = lp.y;
        float fold = NoiseP(float2(u * 1.6, v * 0.9)) - 0.5;
        float crease = NoiseGP(float2(u * 1.1 + fold * 0.3, v * 4.5)) - 0.5;
        float heather = NoiseP(float2(u, v) * 30.0 + 0.3);
        float h = fold * 0.012 + crease * 0.0025;
        s.ao *= 0.88 + 0.24 * saturate(fold * 1.5 + 0.5);
        s.albedo *= 0.95 + 0.1 * heather;
        s.rough = 0.88; s.sheen = 0.45; s.wrap = 0.12;
        if (mv > 0.1 && mv < 0.3)          // plaid flannel
        {
            float per = 0.075;
            float pu = frac(u / per), pv = frac(v / per);
            float fw = max(fwidth(u / per), fwidth(v / per));
            float fd = saturate(1.4 - fw * 3.0);
            float bu = Band(pu, 0.0, 0.42, fw), bv = Band(pv, 0.0, 0.42, fw);
            float lu = Band(pu, 0.62, 0.68, fw), lv = Band(pv, 0.62, 0.68, fw);
            float k = 1 - 0.33 * bu - 0.33 * bv + 0.25 * max(lu, lv);
            s.albedo *= lerp(0.8, k, fd);
            s.sheen = 0.55;
        }
        else if (mv > 0.3 && mv < 0.5)     // wool
        {
            s.albedo *= 0.95 + 0.08 * NoiseGP(float2(u, v) * 80.0);
            s.sheen = 0.7; s.rough = 0.95;
        }
        else if (mv > 0.5 && mv < 0.7)     // denim twill
        {
            float tw = NoiseP(float2((u + v) * 60.0, (u - v) * 5.0));
            s.albedo *= 0.9 + 0.18 * tw;
            s.rough = 0.8;
        }
        else if (mv > 0.7)                 // waxed canvas duster: stiff folds, oily sheen, dusty hem
        {
            h = fold * 0.016 + crease * 0.002;
            float wax = NoiseP(float2(u, v) * 7.0);
            s.albedo *= 0.85 + 0.25 * wax;
            s.rough = 0.55 + 0.25 * wax; s.sheen = 0.2;
            float dirt = smoothstep(-0.35, -0.8, v);
            s.albedo = lerp(s.albedo, float3(0.30, 0.25, 0.19) * 0.7, dirt * 0.45);
        }
        s.N = BumpN(N, P, h);
    }
    else if (mid == 9)                     // leather: creases, scuffed lighter edges
    {
        float n = TriNoise(lp * 9.0, ln);
        float cr = TriNoise(lp * 35.0 + 3.1, ln);
        float curv = saturate(length(fwidth(N)) / max(length(fwidth(P)), 1e-4) * 0.02);
        float grain = TriNoise(lp * 420.0 + 0.7, ln);
        // oiled, worked leather: smooth with a fine grain, soft creases and darker handled patches - not pebbled
        s.albedo *= (0.86 + 0.22 * n) * (0.97 + 0.06 * grain);
        s.albedo = lerp(s.albedo, s.albedo * 1.45 + 0.015, curv * 0.22);           // edges rubbed lighter, but only a little
        s.N = BumpN(N, P, (cr - 0.5) * 0.00035 + (n - 0.5) * 0.0003 + (grain - 0.5) * 0.00008);
        s.rough = 0.34 + 0.22 * n; s.wrap = 0.05; s.f0 = 0.045;
    }
    else if (mid == 10)                    // hair & beard: strand coverage, Kajiya-Kay highlights
    {
        float3 d = HeadDirL(lp);
        float lon = atan2(d.x, d.z), lat = d.y;
        float st1 = NoiseP(float2(lon * 16.0, lat * 1.6));
        float st2 = NoiseGP(float2(lon * 47.0, lat * 4.0));
        float strand = st1 * 0.55 + st2 * 0.45;
        float cov = (va > 0.615 && va < 0.95) ? saturate((va - 0.62) / 0.3) : 1.0;
        if (cov < 0.995)
        {
            float t = lerp(strand, Hash12(i.pos.xy), saturate(fwidth(lon * 47.0) * 0.8));
            if (t > cov * 1.25 - 0.12) discard;
        }
        s.albedo *= 0.5 + 0.95 * strand * strand + 0.15 * st2;
        s.ao *= 0.7 + 0.3 * st1;
        s.rough = 0.8; s.wrap = 0.2; s.specOcc = 0.4;
        float3 up = float3(0, 1, 0);
        float3 T = normalize(up - N * dot(up, N) + 1e-4);
        float3 H = normalize(sunDir.xyz + V);
        float3 T1 = normalize(T + N * 0.12), T2 = normalize(T - N * 0.18);
        float th1 = dot(T1, H), th2 = dot(T2, H);
        float kk1 = pow(sqrt(saturate(1 - th1 * th1)), 90.0), kk2 = pow(sqrt(saturate(1 - th2 * th2)), 30.0);
        float shH = misc.w > 0.5 ? 1.0 : SunShadow(P, N);
        extra = sunColor.rgb * CloudShadow(P) * shH * saturate(dot(N, sunDir.xyz) + 0.2) * (kk1 * 0.035 * (0.5 + strand) + kk2 * 0.12 * s.albedo);
    }
    else if (mid == 11)                    // felt hat: fuzz, dust on top, sweat stain above the band, worn brim edge
    {
        float fz = TriNoise(lp * 110.0, ln);
        float mot = TriNoise(lp * 6.0 + 1.7, ln);
        float rr = length(lp.xz);
        s.albedo *= 0.93 + 0.12 * fz;
        float dust = saturate(N.y) * (0.35 + 0.5 * mot);
        s.albedo = lerp(s.albedo, float3(0.36, 0.32, 0.27) * 0.55, dust * 0.35);
        float stain = Gs(lp.y - 0.045, 0.022) * saturate((0.125 - rr) * 40) * (0.5 + mot);
        s.albedo *= 1 - 0.35 * saturate(stain);
        float edgeW = smoothstep(0.17, 0.215, rr) * saturate(0.01 - lp.y * 0.0 + 1);
        s.albedo = lerp(s.albedo, Luma(s.albedo).xxx * 1.5 + 0.02, edgeW * 0.35 * (0.4 + mot));
        // finger marks: where the crown is pinched to put the hat on and off, the felt is darker, flattened and shiny
        float pinch = Gs(lp.y - 0.085, 0.02) * Gs(abs(lp.x) - 0.04, 0.018) * saturate(lp.z * 30.0);
        s.albedo *= 1 - 0.3 * saturate(pinch * (0.7 + 0.6 * mot));
        float hN = (fz - 0.5) * 0.0004 * (1 - pinch) + (mot - 0.5) * 0.0012;
        s.rough = lerp(0.92, 0.62, saturate(pinch)); s.sheen = 0.8 * (1 - saturate(pinch)); s.wrap = 0.15;
        // the band: smooth leather, stitched along both edges, a small worn-silver concho on the left
        float band = step(-0.006, lp.y) * step(lp.y, 0.026) * step(rr, 0.14);
        if (band > 0.5)
        {
            float ang = atan2(lp.z, lp.x);
            float dash = step(0.45, frac(ang * 140.0));
            float st = (Gs(lp.y - 0.0035, 0.0006) + Gs(lp.y - 0.0225, 0.0006)) * dash;
            s.albedo = lerp(s.albedo, float3(0.55, 0.47, 0.36), saturate(st) * 0.6);
            hN = (fz - 0.5) * 0.00012 + st * 0.00025;
            s.rough = 0.62; s.sheen = 0.0; s.f0 = 0.035;
            float3 cc = float3(-0.115, 0.013, 0.0);
            float cd = lp.x < -0.08 ? length(float2(lp.z - cc.z, lp.y - cc.y)) : 1.0;
            if (cd < 0.009)
            {
                s.albedo = float3(0.55, 0.53, 0.5) * (0.75 + 0.3 * fz); s.metal = 1; s.f0 = 0.6;
                s.rough = 0.35 + 0.2 * mot;
                hN = sqrt(saturate(1 - cd * cd / 0.000081)) * 0.0015 + step(abs(cd - 0.006), 0.0007) * 0.0003;
            }
        }
        s.N = BumpN(N, P, hN);
    }
    else if (mid == 12)                    // sheepskin fur
    {
        float c1 = TriNoise(lp * 40.0, ln), c2 = TriNoise(lp * 110.0 + 2.3, ln);
        float n = c1 * 0.6 + c2 * 0.4;
        s.albedo *= 0.55 + 0.7 * n;
        s.ao *= 0.55 + 0.45 * n;
        s.N = BumpN(N, P, n * 0.007);
        s.rough = 0.95; s.sheen = 0.6; s.wrap = float3(0.45, 0.4, 0.35);
    }
    else if (mid == 15)                    // eyes: wet cornea
    {
        s.rough = 0.08; s.f0 = 0.03; s.wrap = 0.25;
        s.ao = 0.85;
    }
    else if (mid == 14)                    // buildings: sub-material from vertex alpha
    {
        float3 an = abs(ln);
        float2 uv = an.y > max(an.x, an.z) ? (an.x > an.z ? lp.zx : lp.xz) : (an.x > an.z ? float2(lp.z, lp.y) : float2(lp.x, lp.y));
        float u = uv.x, v = uv.y;
        int k = va < 0.55 ? 4 : (va < 0.62 ? 9 : (int)round((va - 0.64) / 0.04));   // 0.58: plaster
        if (va > 0.95) k = 99;
        float3 weathered = float3(0.30, 0.27, 0.23);
        float mott = NoiseP(uv * 0.35);
        float big = FbmTexP(uv * 0.12 + 0.5);
        float h = 0;
        s.rough = 0.85;
        if (k == 9)                        // adobe: mud plaster over brick, trowel-marked, cracked, eroded at the foot
        {
            float trowel = NoiseP(uv * float2(1.6, 2.4)) * 0.6 + NoiseGP(uv * 7.0) * 0.4;
            float blotch = FbmTexP(uv * 0.22 + 1.3);
            float3 col = albedo * lerp(0.86, 1.12, blotch) * (0.93 + 0.1 * trowel);
            // hairline cracks: thin bands of a stretched noise
            float cn = NoiseP(uv * float2(0.9, 2.2) + 7.1);
            float cfw = max(fwidth(cn), 1e-4);
            float crack = saturate(1 - abs(cn - 0.5) / (cfw * 1.2 + 0.004)) * smoothstep(0.55, 0.8, big);
            col *= 1 - 0.35 * crack;
            // where the plaster has washed off near the ground, the adobe bricks show through
            float wash = smoothstep(0.62, 0.78, FbmTexP(uv * 0.5 + 2.2) + 0.45 * saturate(1 - (lp.y - 0.2) / 1.2) - 0.25);
            float2 bc = float2(u / 0.42 + 0.5 * floor(v / 0.12), v / 0.12);
            float2 bf = frac(bc);
            float bfw = max(fwidth(bc.y), 1e-4);
            float joint = max(Band(bf.y, -0.1, 0.12, bfw), Band(bf.x, -0.1, 0.05, max(fwidth(bc.x), 1e-4))) * DetailFade(bc.y, 1.0);
            float3 brick = albedo * float3(0.82, 0.74, 0.66) * lerp(0.8, 1.1, Hash12(floor(bc))) * (1 - 0.45 * joint);
            col = lerp(col, brick, wash);
            // rain streaks from the roof drains and splash-back dirt
            float drip = NoiseP(float2(u * 2.0, v * 0.12)) * NoiseGP(float2(u * 0.6, v * 0.35));
            col *= 1 - 0.18 * saturate(drip * 2 - 0.5);
            float dirt = saturate(1 - (lp.y - 0.1) / 0.8) * (0.6 + 0.4 * mott);
            s.albedo = lerp(col, float3(0.30, 0.22, 0.16), dirt * 0.4);
            s.ao *= 1 - 0.3 * crack - 0.2 * joint * wash;
            h = (trowel - 0.5) * 0.004 - crack * 0.003 - joint * wash * 0.006;
            s.rough = 0.96;
        }
        else if (lightInfo.y > 0.5 && k != 99)  // photoscanned materials (data/buildings.tex)
        {
            // layer, tile size (m), orientation (texture planks/corrugations run along t.y)
            float layer = 6, tile = 0.6, tint = 1.0;
            float2 t = float2(u, -v);
            float3 avg = float3(0.43, 0.395, 0.352);            // layer means (sRGB->linear below)
            bool painted = false;
            if (k == 0) { layer = 0; tile = 2.0; t = float2(-v, u); avg = float3(0.508, 0.479, 0.411); painted = true; }
            else if (k == 1) {
                painted = max(albedo.r - albedo.b, 0) > 0.15 && Luma(albedo) > 0.06;
                layer = painted ? 0 : 2; tile = 2.0;
                avg = painted ? float3(0.508, 0.479, 0.411) : float3(0.318, 0.268, 0.233);
                tint = painted ? 1.0 : 0.55;
            }
            else if (k == 2) { layer = 3; tile = 1.7; avg = float3(0.543, 0.47, 0.397); }
            else if (k == 3) { layer = 4; tile = 1.12; avg = float3(0.668, 0.702, 0.686); tint = 0; }
            else if (k == 5) { layer = 1; tile = 2.0; t = float2(uv.y, uv.x); avg = float3(0.386, 0.335, 0.281); tint = 0.35; }
            else if (k == 6) { layer = 5; tile = 1.52; avg = float3(0.472, 0.407, 0.306); tint = 0.5; }
            else { tint = 0.8; }                                 // trim, signs, logs: rough wood
            avg = pow(avg, 2.2);
            float2 tc = t / tile + Hash12(float2(layer, 3.0)) ;
            float4 ta = tMatA.Sample(sWrap, float3(tc, layer));
            float4 tb = tMatB.Sample(sWrap, float3(tc, layer));
            float3 tex = ta.rgb;
            float3 tn = float3(tb.xy * 2 - 1, 0); tn.z = sqrt(saturate(1 - dot(tn.xy, tn.xy)));
            float rough = tb.z, metal = tb.w;
            if (k == 2) tex = Luma(tex).xxx * float3(1.02, 1.0, 0.97);   // clay tiles -> greyed cedar shakes
            // tint by the vertex colour, keeping the scan's own variation
            float3 ratio = tex / max(avg, 1e-3);
            if (painted) ratio = lerp(ratio, (Luma(tex) / Luma(avg)).xxx, 0.75);   // keep the scan's wear, drop its own stains' hue
            float3 col = lerp(tex, albedo * ratio, tint);
            if (painted)
            {
                // paint flaking off to raw grey boards underneath
                float pn = FbmTexP(uv * 0.45 + 3.7);
                float big2 = FbmTexP(uv * 0.12 + 0.5);
                float peel = smoothstep(0.62, 0.76, pn + 0.2 * saturate(1.0 - lp.y * 0.6) + 0.1 * (big2 - 0.5) + 0.35 * (1 - Luma(tex) / Luma(avg)) - 0.18);
                float4 wa = tMatA.Sample(sWrap, float3(tc, 2));
                float4 wb = tMatB.Sample(sWrap, float3(tc, 2));
                col = lerp(col, lerp(col, Luma(col).xxx, 0.3) * 1.08, 0.2 * saturate(N.y + 0.3)); // sun-faded
                col = lerp(col, wa.rgb * 0.9, peel);
                float3 wn = float3(wb.xy * 2 - 1, 0); wn.z = sqrt(saturate(1 - dot(wn.xy, wn.xy)));
                tn = normalize(lerp(tn, wn, peel));
                rough = lerp(min(rough, 0.72), wb.z, peel);
                ta.a = lerp(ta.a, wa.a, peel);
            }
            if (k == 3)
            {   // aged zinc with rust blooms and streaks running down from the laps
                float rust = smoothstep(0.55, 0.88, big + 0.25 * NoiseP(float2(u * 0.8, v * 4.0)));
                float streak = NoiseP(float2(u * 1.5, v * 0.25));
                col *= 0.55 * (0.8 + 0.3 * mott) * (0.85 + 0.2 * streak);
                col = lerp(col, float3(0.2, 0.11, 0.065) * (0.8 + 0.4 * streak), rust * 0.8);
                metal *= 1 - rust; rough = lerp(max(rough, 0.45), 0.95, rust);
            }
            if (k == 2)
            {
                float moss = smoothstep(0.55, 0.78, big + 0.2 * mott);
                col = lerp(col, float3(0.12, 0.14, 0.065), moss * 0.55);
            }
            if (k != 2 && k != 3)
            {   // grime: water drips and splash-back dirt near the ground
                float drip = NoiseP(float2(u * 2.5, v * 0.15)) * NoiseGP(float2(u * 0.7, v * 0.4));
                col *= 1 - 0.22 * saturate(drip * 2 - 0.4);
                float dirt = saturate(1 - (lp.y - 0.1) / 0.9) * (0.6 + 0.4 * mott) * (k == 5 ? 0.3 : 1.0);
                col = lerp(col, float3(0.24, 0.19, 0.14) * 0.8, dirt * 0.45);
            }
            s.albedo = col;
            s.ao *= lerp(1.0, ta.a, 0.85);
            s.rough = clamp(rough, 0.25, 1.0);
            s.metal = metal;
            // normal map in a derivative (cotangent) frame of the planar mapping
            float3 dp1 = ddx(P), dp2 = ddy(P);
            float2 du1 = ddx(tc), du2 = ddy(tc);
            float3 dp2p = cross(dp2, N), dp1p = cross(N, dp1);
            float3 T = dp2p * du1.x + dp1p * du2.x;
            float3 B = dp2p * du1.y + dp1p * du2.y;
            float inv = rsqrt(max(max(dot(T, T), dot(B, B)), 1e-20));
            float3 nm = T * inv * tn.x + B * inv * tn.y + N * tn.z;
            s.N = dot(nm, nm) > 1e-8 ? normalize(nm) : N;
            h = 0;
        }
        else if (k == 0 || k == 1 || k == 4 || k == 7)   // wood: clapboard, vertical boards, trim, sign boards
        {
            bool vert = k == 1;
            float pitch = vert ? 0.24 : 0.15;
            float coord = vert ? u : v;
            float idx = floor(coord / pitch);
            float f = frac(coord / pitch);
            float fw = max(fwidth(coord / pitch), 1e-4);
            float fd = saturate(1.5 - fw * 3.0);
            float rnd = Hash12(float2(idx, 17.0 + (vert ? 3.0 : 0.0)));
            float along = vert ? v : u;
            float grain = NoiseP(float2(along * 1.3 + rnd * 9.0, (vert ? u : v) * 38.0 + idx * 3.7));
            float grain2 = NoiseGP(float2(along * 4.0, (vert ? u : v) * 120.0));
            float wood = 0.72 + 0.32 * grain + 0.12 * grain2;
            if (k == 4 || k == 7) { fd = 0; rnd = 0.5; }
            float3 boardTone = lerp(0.88, 1.12, rnd).xxx;
            float lip = Band(f, -0.1, vert ? 0.05 : 0.09, fw) * fd;
            // painted vs. raw weathered wood
            float painted = (k == 0 || k == 7 || (k == 1 && Luma(s.albedo) > 0.0 && max(s.albedo.r - s.albedo.b, 0) > 0.15)) ? 1.0 : 0.0;
            float3 woodCol = (k == 1 && painted < 0.5 ? s.albedo : weathered * lerp(0.95, 1.3, mott)) * wood * boardTone;
            float pn = FbmTexP(uv * 0.45 + 3.7);
            float peel = smoothstep(0.66, 0.78, pn + 0.18 * saturate(1.0 - lp.y * 0.6) + 0.25 * (grain2 - 0.5) + 0.1 * (big - 0.5));
            float3 paint = s.albedo * lerp(1.0, 1.25, mott) * (0.94 + 0.06 * grain) * boardTone;
            paint = lerp(paint, Luma(paint).xxx * 1.15, 0.15 + 0.2 * saturate(N.y + 0.3));       // sun-faded
            s.albedo = painted > 0 ? lerp(paint, woodCol, peel) : woodCol;
            if (k == 4) s.albedo = s.albedo * (0.8 + 0.3 * grain);
            s.albedo *= 1 - 0.55 * lip;
            s.ao *= 1 - 0.4 * lip;
            float drip = NoiseP(float2(u * 2.5, v * 0.15)) * NoiseGP(float2(u * 0.7, v * 0.4));
            s.albedo *= 1 - 0.25 * saturate(drip * 2 - 0.4);
            float dirt = saturate(1 - (lp.y - 0.1) / 0.9) * (0.6 + 0.4 * mott);
            s.albedo = lerp(s.albedo, float3(0.24, 0.19, 0.14) * 0.8, dirt * 0.5);
            h = (vert ? 0.0 : (1 - f) * 0.01 * fd) + (grain2 - 0.5) * 0.0015;
            s.rough = painted > 0 ? lerp(0.7, 0.9, peel) : 0.9;
        }
        else if (k == 2)                   // wood shingles
        {
            float row = 0.14;
            float ri = floor(v / row), f = frac(v / row);
            float uo = u + Hash12(float2(ri, 5.0)) * 0.5;
            float wv = lerp(0.14, 0.3, Hash12(float2(ri, 9.0)));
            float ci = floor(uo / wv), fu = frac(uo / wv);
            float fw = max(fwidth(v / row), 1e-4), fwu = max(fwidth(uo / wv), 1e-4);
            float fd = saturate(1.5 - fw * 3.0);
            float rnd = Hash12(float2(ci, ri));
            float gap = Band(fu, -0.1, 0.04, fwu) * fd;
            float lip = Band(f, -0.1, 0.12, fw) * fd;
            float grain = NoiseP(float2(uo * 3.0 + rnd * 7.0, v * 25.0));
            s.albedo *= lerp(0.7, 1.25, rnd) * (0.8 + 0.3 * grain) * (1 - 0.6 * max(gap, lip));
            float moss = smoothstep(0.55, 0.75, big + 0.2 * mott);
            s.albedo = lerp(s.albedo, float3(0.13, 0.15, 0.07), moss * 0.6);
            s.ao *= 1 - 0.5 * max(gap, lip);
            h = (1 - f) * 0.012 * fd;
            s.rough = 0.92;
        }
        else if (k == 3)                   // corrugated tin with rust
        {
            float per = 0.076;
            float ph = u / per * 6.2832;
            float fd = DetailFade(u / per, 1.0);
            h = sin(ph) * 0.008 * fd;
            float rust = smoothstep(0.5, 0.85, big + 0.25 * NoiseP(float2(u * 0.8, v * 4.0)));
            float streak = NoiseP(float2(u * 1.5, v * 0.25));
            s.metal = 0.8 * (1 - rust); s.rough = lerp(0.5, 0.95, rust);
            float3 zinc = float3(0.36, 0.36, 0.37) * (0.75 + 0.35 * mott) * (0.85 + 0.2 * streak);
            s.albedo = lerp(zinc, float3(0.22, 0.12, 0.07), rust * 0.85);
        }
        else if (k == 5)                   // deck planks
        {
            float pitch = 0.16;
            float coord = uv.y;
            float idx = floor(coord / pitch), f = frac(coord / pitch);
            float fw = max(fwidth(coord / pitch), 1e-4);
            float fd = saturate(1.5 - fw * 3.0);
            float rnd = Hash12(float2(idx, 31.0));
            float grain = NoiseP(float2(uv.x * 1.2 + rnd * 9.0, coord * 40.0));
            float gap = Band(f, -0.1, 0.06, fw) * fd;
            s.albedo = weathered * lerp(0.8, 1.15, rnd) * (0.75 + 0.35 * grain) * (1 - 0.7 * gap);
            float worn = Gs(NoiseP(uv * 0.2) - 0.5, 0.25);
            s.albedo = lerp(s.albedo, s.albedo * 1.25, worn * 0.4);
            s.ao *= 1 - 0.5 * gap;
            h = (grain - 0.5) * 0.002;
        }
        else if (k == 6)                   // fieldstone with mortar
        {
            float2 sp = uv / 0.32;
            float2 cell = floor(sp), fr = frac(sp);
            float d1 = 8, d2 = 8; float2 best = 0;
            for (int y = -1; y <= 1; y++)
                for (int x = -1; x <= 1; x++)
                {
                    float2 o = float2(x, y);
                    float2 pnt = o + Hash22(cell + o) * 0.8 + 0.1;
                    float dd = length(pnt - fr);
                    if (dd < d1) { d2 = d1; d1 = dd; best = cell + o; } else if (dd < d2) d2 = dd;
                }
            float edgeD = d2 - d1;
            float fwm = max(fwidth(sp.x), 1e-4);
            float mortar = saturate(1 - (edgeD - 0.06) / (fwm * 2.0 + 0.04));
            float tone = Hash12(best);
            float3 stone = s.albedo * lerp(0.7, 1.25, tone) * (0.85 + 0.3 * NoiseP(uv * 3.0));
            s.albedo = lerp(stone, float3(0.36, 0.34, 0.3), mortar);
            s.ao *= 1 - 0.35 * mortar;
            h = saturate(edgeD * 3.0) * 0.02;
            s.rough = 0.9;
        }
        else                               // glass: sky reflection by day, warm glow at night
        {
            float grime = NoiseP(uv * 2.0);
            if (va > 0.968 && va < 0.99)   // a window seen from inside: the bright day beyond, net-curtained
            {
                s.albedo = 0.02; s.rough = 0.1; s.f0 = 0.04;
                float curtain = 0.75 + 0.25 * NoiseP(float2(uv.x * 6.0, uv.y * 0.4));
                extra = (skyAmbient.rgb * 1.3 + groundAmbient.rgb * 0.9 + sunColor.rgb * 0.08) * curtain * (0.85 + 0.3 * grime);
                extra += float3(1.0, 0.75, 0.45) * 0.05 * sunColor.w;
                nightLit = 0;
                s.N = BumpN(s.N, P, 0);
                return float4(ApplyFog(ShadePBR(s, P, 1) + extra, P), 1);
            }
            if (va < 0.968)                // interior lamp glass / stove embers: always lit
            {
                s.albedo = albedo * 0.2; s.rough = 0.5;
                extra = albedo * 0.6;
                nightLit = 0;
                s.N = BumpN(s.N, P, 0);
                float shadowL = 1;
                float3 cl = ShadePBR(s, P, shadowL) + extra;
                return float4(ApplyFog(cl, P), 1);
            }
            s.albedo = albedo * 0.05;
            s.rough = 0.06 + 0.15 * grime; s.f0 = 0.05;
            float lit = Luma(albedo) > 0.15 ? 1.0 : 0.0;
            // lamplit interior: warm, uneven (furniture and curtains break it up) and soft at the edges of the
            // pane, instead of a flat sheet that clipped to white once the eye adapted to the dark
            float inner = 0.45 + 0.55 * NoiseP(uv * 0.55 + 7.3);
            float3 warm = albedo * lerp(float3(1, 1, 1), float3(1.0, 0.78, 0.5), 0.6);
            extra = warm * lit * (0.04 + sunColor.w * 1.25 * inner);
            nightLit = 0;
        }
        s.N = BumpN(s.N, P, h);
    }
    else                                   // default dielectric
    {
        s.rough = 0.75;
    }

    // snow on roofs, rails, rocks and wagons up in the high country (not on people)
    float snowable = (mid == 14 || mid == 2 || mid == 6 || mid == 0) ? 1.0 : 0.0;
    float snw = PropSnow(P, s.N.y) * snowable;
    s.albedo = lerp(s.albedo, kSnowAlbedo, snw); s.rough = lerp(s.rough, 0.55, snw); s.metal *= 1 - snw;
    float shadow = misc.w > 0.5 ? 1.0 : SunShadow(P, N);
    float3 c = ShadePBR(s, P, shadow) + extra;
    // emissive (windows, lanterns, campfire embers, muzzle flash)
    c += i.col.rgb * i.col.a * 4.0;
    // night-lit vertices (vertex alpha ~1): windows and lanterns glow after dusk
    if (nightLit > 0) c += i.col.rgb * (0.15 + sunColor.w * 3.5);
    // hit flash
    c = lerp(c, float3(1.2, 0.25, 0.15), i.prm.y);
    c = ApplyFog(c, P);
    return float4(c, 1);
}
