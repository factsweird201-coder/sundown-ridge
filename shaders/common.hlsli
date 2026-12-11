// ===================================================================== common
// Shared constants, resources, atmosphere, shadows, fog and lighting.
// Conventions: left-handed, +Y up, row vectors (mul(v, M)), metres.

cbuffer Frame : register(b0)
{
    row_major float4x4 viewProj;
    row_major float4x4 invViewProj;
    row_major float4x4 view;
    row_major float4x4 shadowVP0;
    row_major float4x4 shadowVP1;
    row_major float4x4 shadowVP2;
    float4 cascadeSplits;   // x,y,z far distance per cascade, w = 1/atlas width
    float4 camPos;          // xyz, w = time (s)
    float4 sunDir;          // xyz towards sun, w = sky sun intensity
    float4 sunColor;        // rgb direct sun radiance, w = night factor 0..1
    float4 skyAmbient;      // rgb sky irradiance (up), w = cloud coverage 0..1
    float4 groundAmbient;   // rgb bounce irradiance, w = wind strength
    float4 fogParams;       // x density, y height falloff, z base height, w sun inscatter
    float4 screen;          // w, h, 1/w, 1/h
    float4 worldInfo;       // x world size (m), y 1/world size, z water level, w terrain texel (m)
    float4 moonDir;         // xyz, w moon intensity
    float4 windInfo;        // xy direction, z wind phase, w gust 0..1
    float4 misc;            // x exposure, y cloud scroll, z rain 0..1, w reflection pass flag
    float4 camFwd;          // xyz camera forward, w tan(fov/2)
    float4 lightPos[16];    // xyz pos, w radius
    float4 lightCol[16];    // rgb colour*intensity, w unused
    float4 lightInfo;       // x count
    float4 indoorA;         // walk-in building: centre xz, cos/sin yaw
    float4 indoorB;         // half extents xz (inner walls), floor y, ceiling y (x <= 0: none)
    float4 indoorC;         // doorway half width, doorway top (above the base), side windows per wall, their spacing
    float4 indoorD;         // side window half width, sill and head heights (above the base), indoor ambient
};

// 0 outdoors .. 1 inside the walk-in building the camera/player is in (switching within the wall's thickness)
float Indoor(float3 P)
{
    // branchless on purpose: an early return here broke the WGSL translation of the skinned shader
    float2 d = P.xz - indoorA.xy;
    float2 l = float2(d.x * indoorA.z - d.y * indoorA.w, d.x * indoorA.w + d.y * indoorA.z);
    float2 e = indoorB.xy - abs(l);
    float k = saturate((min(e.x, e.y) + 0.11) * 12.0);   // 1 on the inner wall faces, 0 by the outer ones (0.14 m out)
    return k * step(indoorB.z - 0.3, P.y) * step(P.y, indoorB.w + 0.2) * step(1e-4, indoorB.x);
}

// Sun indoors: the shadow map is too coarse for thin walls and ceilings, so inside the building the sun
// only gets in where its ray leaves through the doorway (where the map still decides: porch roof, people)
// or a side window (the glass would block the map, so these are taken as clear).
float IndoorSun(float3 P, float shadow)
{
    float ind = Indoor(P);
    if (ind <= 0) return shadow;
    float c = indoorA.z, s = indoorA.w;
    float2 d = P.xz - indoorA.xy;
    float2 l = float2(d.x * c - d.y * s, d.x * s + d.y * c);
    float3 L = sunDir.xyz;
    float2 Ll = float2(L.x * c - L.z * s, L.x * s + L.z * c);
    float y = P.y - indoorB.z;                           // height above the foundation base
    float open = 0;
    if (Ll.y < -1e-3)                                    // through the front wall: the doorway
    {
        float t = (-indoorB.y - l.y) / Ll.y;
        float x = l.x + Ll.x * t, yy = y + L.y * t;
        float door = step(abs(x), indoorC.x - 0.02) * step(0.3, yy) * step(yy, indoorC.y - 0.05);
        open = max(open, door * shadow);
    }
    if (abs(Ll.x) > 1e-3 && indoorC.z > 0.5)             // through a side wall: its row of windows
    {
        float wx = Ll.x > 0 ? indoorB.x : -indoorB.x;
        float t = (wx - l.x) / Ll.x;
        float z = l.y + Ll.y * t, yy = y + L.y * t;
        float n = indoorC.z, z0 = -(n - 1) * 0.5 * indoorC.w;
        float win = 0;
        [unroll] for (int k = 0; k < 3; k++)
            win += step(k + 0.5, n) * step(abs(z - (z0 + k * indoorC.w)), indoorD.x - 0.02);
        win *= step(indoorD.y + 0.03, yy) * step(yy, indoorD.z - 0.03);
        open = max(open, saturate(win) * 0.9);
    }
    return lerp(shadow, open, ind);
}

cbuffer Draw : register(b1)
{
    float4 dp0;
    float4 dp1;
    float4 dp2;
    float4 dp3;
    float4 dp4;
};

Texture2D<float>  tHeight : register(t1);   // terrain height (m)
Texture2D<float4> tBiome  : register(t2);   // r desert, g forest, b wet/meadow, a road
Texture2D<float>  tShadow : register(t3);   // cascade atlas
Texture2D<float4> tNoise  : register(t4);   // tileable value noise, 4 octaves in rgba
Texture2D<float4> tSkyLut : register(t5);   // sky-view LUT (azimuth x elevation)
Texture2D<float4> tA      : register(t6);
Texture2D<float4> tB      : register(t7);
Texture2D<float4> tC      : register(t8);
Texture2DArray<float4> tMatA : register(t9);   // photoscanned materials: sRGB albedo, a = AO
Texture2DArray<float4> tMatB : register(t10);  // normal xy (DirectX), roughness, metal
Texture2D<float4> tModA   : register(t11);     // per-draw model albedo (alpha = coverage)
Texture2D<float4> tModB   : register(t12);     // per-draw model normal xy, roughness, spare
Texture3D<float4> tCloudNoise : register(t14);  // tiling cloud noise: r Perlin-Worley, gba Worley octaves
Texture2DArray<float4> tFoliage : register(t15);   // foliage cards: 0 conifer, 1 green leaves, 2 gold leaves, 3 oak

SamplerState sWrap   : register(s0);
SamplerState sClamp  : register(s1);
SamplerComparisonState sShadow : register(s2);
SamplerState sPoint  : register(s3);

static const float PI = 3.14159265;

// ------------------------------------------------------------------ helpers
float Luma(float3 c) { return dot(c, float3(0.2126, 0.7152, 0.0722)); }
// NaN/Inf test by bit pattern (this compiler has no isnan/isinf)
bool IsBad(float x) { return (asuint(x) & 0x7f800000u) == 0x7f800000u; }
bool IsBad3(float3 v) { return IsBad(v.x) || IsBad(v.y) || IsBad(v.z); }
bool IsBad4(float4 v) { return IsBad3(v.xyz) || IsBad(v.w); }
float Hash12(float2 p) { float3 p3 = frac(float3(p.xyx) * 0.1031); p3 += dot(p3, p3.yzx + 33.33); return frac((p3.x + p3.y) * p3.z); }
float Hash13(float3 p) { p = frac(p * 0.1031); p += dot(p, p.zyx + 31.32); return frac((p.x + p.y) * p.z); }
float2 Hash22(float2 p) { float3 p3 = frac(float3(p.xyx) * float3(0.1031, 0.1030, 0.0973)); p3 += dot(p3, p3.yzx + 33.33); return frac((p3.xx + p3.yz) * p3.zy); }
float Noise(float2 uv) { return tNoise.SampleLevel(sWrap, uv, 0).r; }
float NoiseG(float2 uv) { return tNoise.SampleLevel(sWrap, uv, 0).g; }
// Pixel-shader variants: mipmapped, anisotropic lookups so distant detail averages out
// instead of shimmering as the camera moves.
float NoiseP(float2 uv) { return tNoise.Sample(sWrap, uv).r; }
float NoiseGP(float2 uv) { return tNoise.Sample(sWrap, uv).g; }
// the snow line: high in the south, coming right down in the winter country north of the Sawtooth
// (kept in step with World::SnowLine)
float SnowLineAt(float3 P) { return 520.0 - 640.0 * saturate((P.z - 1250.0) / 1000.0) + worldInfo.x; }
// snow lying on props in the high country: on upward faces, patchy at its edge, never indoors
float PropSnow(float3 P, float ny)
{
    float snowLine = SnowLineAt(P) - 50.0 + NoiseP(P.xz * 0.004) * 70.0;
    float alt = saturate((P.y - snowLine) / 55.0);
    float up = saturate(ny * 2.4 - 0.9);
    float patchy = saturate(NoiseP(P.xz * 0.9 + P.y * 0.3) * 1.6 - 0.1);
    return alt * up * lerp(0.7, 1.0, patchy) * (1.0 - Indoor(P));
}
static const float3 kSnowAlbedo = float3(0.80, 0.83, 0.88);
float FbmTexP(float2 uv)
{
    float4 a = tNoise.Sample(sWrap, uv);
    float4 b = tNoise.Sample(sWrap, uv * 4.03 + 0.37);
    return a.r * 0.5 + a.g * 0.25 + b.r * 0.15 + b.g * 0.1;
}
float FbmTex(float2 uv)
{
    float4 a = tNoise.SampleLevel(sWrap, uv, 0);
    float4 b = tNoise.SampleLevel(sWrap, uv * 4.03 + 0.37, 0);
    return a.r * 0.5 + a.g * 0.25 + b.r * 0.15 + b.g * 0.1;
}

float TerrainHeight(float2 xz)
{
    float2 uv = xz * worldInfo.y + 0.5;
    return tHeight.SampleLevel(sClamp, uv, 0);
}
float4 BiomeAt(float2 xz) { return tBiome.SampleLevel(sClamp, xz * worldInfo.y + 0.5, 0); }
float3 TerrainNormal(float2 xz, float e)
{
    float hL = TerrainHeight(xz - float2(e, 0)), hR = TerrainHeight(xz + float2(e, 0));
    float hD = TerrainHeight(xz - float2(0, e)), hU = TerrainHeight(xz + float2(0, e));
    return normalize(float3(hL - hR, 2.0 * e, hD - hU));
}

// ------------------------------------------------------------------ atmosphere
static const float kRe = 6360e3;
static const float kRa = 6420e3;
static const float3 kBetaR = float3(5.8e-6, 13.5e-6, 33.1e-6);
static const float kBetaM = 21e-6;
static const float kHr = 7994.0;
static const float kHm = 1200.0;

float2 RaySphere(float3 ro, float3 rd, float r)
{
    float b = dot(ro, rd), c = dot(ro, ro) - r * r, d = b * b - c;
    if (d < 0) return float2(-1, -1);
    d = sqrt(d);
    return float2(-b - d, -b + d);
}

// Single-scattering sky radiance along rd (raymarched; used to build the LUT).
float3 AtmosphereScatter(float3 rd, float3 L, float sunI)
{
    float3 ro = float3(0, kRe + 300.0 + max(camPos.y, 0.0), 0);
    float tMax = RaySphere(ro, rd, kRa).y;
    float2 g = RaySphere(ro, rd, kRe);
    if (g.x > 0) tMax = g.x;
    const int N = 14, NL = 5;
    float ds = tMax / N;
    float odR = 0, odM = 0;
    float3 sumR = 0, sumM = 0;
    [loop] for (int i = 0; i < N; i++)
    {
        float3 p = ro + rd * (ds * (i + 0.5));
        float h = length(p) - kRe;
        float hr = exp(-h / kHr) * ds, hm = exp(-h / kHm) * ds;
        odR += hr; odM += hm;
        float tl = RaySphere(p, L, kRa).y;
        float dsl = tl / NL, odlR = 0, odlM = 0;
        bool lit = true;
        [loop] for (int j = 0; j < NL; j++)
        {
            float3 q = p + L * (dsl * (j + 0.5));
            float hl = length(q) - kRe;
            if (hl < 0) { lit = false; break; }
            odlR += exp(-hl / kHr) * dsl; odlM += exp(-hl / kHm) * dsl;
        }
        if (lit)
        {
            float3 tau = kBetaR * (odR + odlR) + kBetaM * 1.1 * (odM + odlM);
            float3 att = exp(-tau);
            sumR += att * hr; sumM += att * hm;
        }
    }
    float mu = dot(rd, L);
    float phR = 3.0 / (16.0 * PI) * (1 + mu * mu);
    const float gg = 0.76;
    float phM = 3.0 / (8.0 * PI) * ((1 - gg * gg) * (1 + mu * mu)) / ((2 + gg * gg) * pow(max(1 + gg * gg - 2 * gg * mu, 1e-4), 1.5));
    return sunI * (sumR * kBetaR * phR + sumM * kBetaM * phM);
}

float2 SkyLutUV(float3 d)
{
    float az = atan2(d.z, d.x) / (2 * PI) + 0.5;
    float el = asin(clamp(d.y, -1, 1));
    float v = 0.5 + 0.5 * sign(el) * sqrt(abs(el) / (PI * 0.5));
    return float2(az, 1 - v);
}
float3 SkyLutDir(float2 uv)
{
    float az = (uv.x - 0.5) * 2 * PI;
    float v = (1 - uv.y) * 2 - 1;
    float el = sign(v) * v * v * (PI * 0.5);
    return float3(cos(el) * cos(az), sin(el), cos(el) * sin(az));
}
float3 SkyColor(float3 d)
{
    d.y = max(d.y, 0.0);   // below the horizon mirror the horizon colour
    return tSkyLut.SampleLevel(sClamp, SkyLutUV(normalize(d)), 0).rgb;
}

// ------------------------------------------------------------------ clouds
static const float kCloudHeight = 1800.0;
float CloudDensity(float2 xz)
{
    float2 uv = (xz + windInfo.xy * misc.y) / 5200.0;
    float n = tNoise.SampleLevel(sWrap, uv, 0).r * 0.55 + tNoise.SampleLevel(sWrap, uv * 2.7 + 0.31, 0).g * 0.3 +
              tNoise.SampleLevel(sWrap, uv * 7.1 + 0.73, 0).b * 0.15;
    float cov = skyAmbient.w;
    return saturate((n - (1.0 - cov) * 0.75 - 0.08) * 3.0);
}
// ---- volumetric cumulus (lightInfo.z = 1 when the volumetric clouds are on)
// fair-weather cumulus: a ~1.5 km deep layer (the old 2.6 km slab stood clouds up like smoke columns)
static const float kCloudBase = 1700.0, kCloudTop = 3250.0;
float Remap(float v, float a, float b, float c, float d) { return c + (v - a) / (b - a) * (d - c); }
float2 CloudWind() { return windInfo.xy * misc.y; }
// x coverage 0..1, y cloud type (0 low puffy .. 1 towering)
float2 CloudWeather(float2 xz)
{
    float2 uv = (xz + CloudWind()) / 14000.0;
    float n = tNoise.SampleLevel(sWrap, uv, 0).r * 0.6 + tNoise.SampleLevel(sWrap, uv * 2.3 + 0.37, 0).g * 0.4;
    float cov = skyAmbient.w;
    float c = saturate(Remap(n, 0.62 - cov * 0.55, 0.95 - cov * 0.25, 0, 1));
    float type = tNoise.SampleLevel(sWrap, uv * 0.7 + 0.61, 0).b;
    return float2(c, saturate(type * 1.4 - 0.2 + cov * 0.4));
}
// rounded bases, billowing tops; towers reach further up
float CloudHeightGrad(float h, float type)
{
    float top = lerp(0.45, 1.0, type * type * type);
    return saturate(Remap(h, 0.0, 0.1, 0, 1)) * saturate(Remap(h, top * 0.45, top, 1, 0));
}
float CloudDensity3D(float3 p, float alt, bool detail)
{
    float h = (alt - kCloudBase) / (kCloudTop - kCloudBase);
    if (h <= 0 || h >= 1) return 0;
    float2 w = CloudWeather(p.xz);
    if (w.x < 0.01) return 0;
    float3 q = p + float3(CloudWind().x, 0, CloudWind().y) * 1.0;
    q.y -= camPos.w * 0.0;
    float4 n = tCloudNoise.SampleLevel(sWrap, q * float3(1.0 / 6800.0, 1.0 / 1900.0, 1.0 / 6800.0), 0);   // broad heaps, not columns
    float fbm = n.g * 0.625 + n.b * 0.25 + n.a * 0.125;
    float shape = Remap(n.r, -(1 - fbm), 1, 0, 1);
    float d = saturate(Remap(shape * CloudHeightGrad(h, w.y), 1 - w.x, 1, 0, 1));
    if (detail && d > 0)
    {
        float3 dq = q * float3(1.0 / 700.0, 1.0 / 520.0, 1.0 / 700.0) + float3(0, camPos.w * 0.004, 0);
        float4 dn = tCloudNoise.SampleLevel(sWrap, dq, 0);
        float dfbm = dn.g * 0.625 + dn.b * 0.25 + dn.a * 0.125;
        float erode = lerp(dfbm, 1 - dfbm, saturate(h * 6.0));   // wispy underside, cauliflower tops
        d = saturate(Remap(d, erode * 0.38, 1, 0, 1));
    }
    return d * saturate(h * 8.0) * lerp(1.0, 1.6, h);
}
// Fraction of sunlight reaching P through the clouds.
float CloudShadow(float3 P)
{
    float3 L = sunDir.xyz;
    float sy = max(L.y, 0.08);
    if (lightInfo.z > 0.5)
    {
        float od = 0;
        [unroll] for (int k = 0; k < 3; k++)
        {
            float a = kCloudBase + (kCloudTop - kCloudBase) * (0.15 + 0.25 * k);
            float3 q = P + L / sy * (a - P.y);
            od += CloudDensity3D(q, a, false);
        }
        return lerp(0.25, 1.0, exp(-od * 1.6));
    }
    float t = (kCloudHeight - P.y) / sy;
    float2 xz = P.xz + L.xz * t;
    return 1.0 - CloudDensity(xz) * 0.75;
}

float CloudShadowSoft() { return lerp(1.0, 0.35, saturate(skyAmbient.w * 1.2 - 0.2)); }

// ------------------------------------------------------------------ shadows
float ShadowCascade(float3 P, float4x4 m, float idx, float bias)
{
    float4 c = mul(float4(P, 1), m);
    float2 uv = c.xy * float2(0.5, -0.5) + 0.5;
    if (any(uv < 0.001) || any(uv > 0.999) || c.z > 1) return -1;
    float u = (uv.x + idx) / 3.0;
    float texel = cascadeSplits.w;
    float z = c.z - bias;
    // rotated-disc PCF: the kernel turns per pixel (TAA resolves the noise), so far cascades get soft
    // penumbrae instead of the square texel blocks that showed on trees and cliffs
    float ang = Hash12(P.xz * 7.31 + P.y * 3.7) * 6.2831853;
    float cs = cos(ang), sn = sin(ang);
    float rad = 1.3 + idx * 0.6;
    float s = tShadow.SampleCmpLevelZero(sShadow, float2(u, uv.y), z) * 0.2;
    [unroll] for (int k = 0; k < 5; k++)
    {
        float a = k * 1.2566371;
        float2 o = float2(cos(a), sin(a)) * (k & 1 ? rad : rad * 0.55);
        o = float2(o.x * cs - o.y * sn, o.x * sn + o.y * cs) * texel;
        s += tShadow.SampleCmpLevelZero(sShadow, float2(u + o.x, uv.y + o.y * 3.0), z) * 0.16;
    }
    return s;
}
float SunShadow(float3 P, float3 N)
{
    float d = dot(P - camPos.xyz, camFwd.xyz);
    // normal offset grows with the cascade texel size (~distance); faces turned away from a low
    // sun get extra push along the light so they don't stripe with acne
    float ndl = saturate(dot(N, sunDir.xyz));
    float off = 0.05 + d * 0.0032;
    float3 Pb = P + N * off * (1.0 + 1.5 * (1.0 - ndl)) + sunDir.xyz * off * 0.6;
    // pick the cascade, then cross-fade into the next one over the last 15% of its range so the
    // resolution change never shows as a line across the ground
    float s = -1, bl = 0, s2 = -1;
    if (d < cascadeSplits.x)
    {
        s = ShadowCascade(Pb, shadowVP0, 0, 0.0004);
        bl = saturate((d - cascadeSplits.x * 0.85) / (cascadeSplits.x * 0.15));
        if (bl > 0.001) s2 = ShadowCascade(Pb, shadowVP1, 1, 0.0006);
    }
    if (s < 0 && d < cascadeSplits.y)
    {
        s = ShadowCascade(Pb, shadowVP1, 1, 0.0006);
        bl = saturate((d - cascadeSplits.y * 0.88) / (cascadeSplits.y * 0.12));
        if (bl > 0.001) s2 = ShadowCascade(Pb, shadowVP2, 2, 0.0010);
    }
    if (s < 0 && d < cascadeSplits.z) { s = ShadowCascade(Pb, shadowVP2, 2, 0.0010); bl = 0; }
    if (s < 0) s = 1;
    if (s2 >= 0) s = lerp(s, s2, bl);
    float fade = saturate((d - cascadeSplits.z * 0.85) / (cascadeSplits.z * 0.15));
    return lerp(s, 1, fade);
}

// ------------------------------------------------------------------ lighting
float3 Ambient(float3 N, float ao)
{
    float up = N.y * 0.5 + 0.5;
    // the open sky is blue, but shade also catches warm bounce from sunlit ground and haze:
    // pull the sky term a little toward neutral so cloud shadows don't turn lilac
    float3 sky = lerp(skyAmbient.rgb, Luma(skyAmbient.rgb) * float3(1.04, 1.0, 0.9), 0.3);
    return lerp(groundAmbient.rgb, sky, up) * ao;
}

float3 PointLights(float3 P, float3 N, float3 albedo)
{
    float3 sum = 0;
    int n = (int)lightInfo.x;
    [loop] for (int i = 0; i < n; i++)
    {
        float3 d = lightPos[i].xyz - P;
        float dist = length(d);
        float r = lightPos[i].w;
        if (dist < r)
        {
            float att = saturate(1 - dist / r); att *= att;
            // w: 0 anywhere, 1 only inside the walk-in building, 2 only outside it (walls cast no light shadows)
            float zone = lightCol[i].w;
            if (zone > 0.5) { float ind = Indoor(P); att *= zone < 1.5 ? ind : 1 - ind; }
            sum += lightCol[i].rgb * att * saturate(dot(N, d / dist) * 0.8 + 0.2);
        }
    }
    return sum * albedo;
}

float3 ShadeSurface(float3 albedo, float3 N, float3 P, float shadow, float ao, float specPow, float specAmt, float wrap)
{
    float3 L = sunDir.xyz;
    float3 V = normalize(camPos.xyz - P);
    float ndl = saturate((dot(N, L) + wrap) / (1 + wrap));
    float cs = CloudShadow(P);
    float3 direct = sunColor.rgb * ndl * shadow * cs;
    float3 H = normalize(L + V);
    float spec = pow(saturate(dot(N, H)), specPow) * specAmt * ndl * shadow * cs;
    float3 moon = moonDir.w * float3(0.55, 0.65, 1.0) * saturate(dot(N, moonDir.xyz));
    float3 c = albedo * (direct + Ambient(N, ao) + moon) + sunColor.rgb * spec;
    c += PointLights(P, N, albedo);
    return c;
}

// Physically based shading for close-up materials (people, gear, buildings).
// GGX specular + Schlick Fresnel, sky-reflected specular ambient, per-channel
// wrap (skin subsurface: red light bleeds past the terminator) and cloth sheen.
struct Surf
{
    float3 albedo;
    float3 N;
    float rough;    // perceptual roughness 0..1
    float f0;       // reflectance at normal incidence (0.04 dielectric)
    float3 wrap;    // diffuse wrap per channel
    float sheen;    // grazing-angle fabric/fuzz sheen
    float ao;       // ambient occlusion
    float specOcc;  // extra specular occlusion (cavities)
    float metal;    // 0..1: albedo tints specular
};
Surf MakeSurf(float3 albedo, float3 N)
{
    Surf s; s.albedo = albedo; s.N = N; s.rough = 0.6; s.f0 = 0.04; s.wrap = 0.0; s.sheen = 0; s.ao = 1; s.specOcc = 1; s.metal = 0;
    return s;
}
float GGX_D(float ndh, float a) { float a2 = a * a; float d = ndh * ndh * (a2 - 1) + 1; return a2 / (PI * d * d + 1e-6); }
float SmithV(float ndl, float ndv, float a) { float k = a * 0.5; return 0.25 / ((ndl * (1 - k) + k) * (ndv * (1 - k) + k) + 1e-5); }
float3 ShadePBR(Surf s, float3 P, float shadow)
{
    shadow = IndoorSun(P, shadow);
    float3 L = sunDir.xyz;
    float3 V = normalize(camPos.xyz - P);
    float3 N = s.N;
    float ndv = saturate(dot(N, V)) + 1e-3;
    float ndlRaw = dot(N, L);
    float ndl = saturate(ndlRaw);
    float3 ndlW = saturate((ndlRaw + s.wrap) / (1 + s.wrap));
    float cs = CloudShadow(P);
    float3 sun = sunColor.rgb * cs;
    // shadows soften with wrap so the subsurface terminator stays warm
    float3 shW = lerp(shadow.xxx, sqrt(shadow).xxx, saturate(s.wrap * 2.0));
    float a = max(s.rough * s.rough, 0.02);
    float3 H = normalize(L + V);
    float ndh = saturate(dot(N, H)), vdh = saturate(dot(V, H));
    float3 F0 = lerp(s.f0.xxx, s.albedo, s.metal);
    float3 F = F0 + (1 - F0) * pow(saturate(1 - vdh), 5.0);
    float3 spec = GGX_D(ndh, a) * SmithV(ndl, ndv, a) * F * ndl * PI;   // x PI: diffuse here is albedo*E (no 1/PI)
    float3 kd = (1 - s.metal) * (1 - F0);
    float3 diffuse = s.albedo * kd * ndlW * shW;
    // fabric sheen: soft rim that brightens at grazing angles
    float sheenT = s.sheen * pow(saturate(1 - ndv), 4.0) * (0.35 + 0.65 * saturate(ndlRaw + 0.4));
    float3 direct = sun * (diffuse + (spec * shadow + s.albedo * sheenT * shadow));
    // ambient: hemisphere diffuse + sky reflection for specular
    float3 amb = Ambient(N, s.ao) * s.albedo * kd;
    float3 R = reflect(-V, N);
    float3 Fa = F0 + (max(1 - s.rough, F0) - F0) * pow(saturate(1 - ndv), 5.0);
    float3 env = SkyColor(float3(R.x, max(R.y, 0.03), R.z));
    env = lerp(env, Ambient(R, 1), saturate(s.rough * 1.2));          // rough surfaces see a blurred sky
    float horizon = saturate(1 + dot(R, N) * 1.2); horizon *= horizon;
    float3 specAmb = env * Fa * s.ao * s.specOcc * horizon * (1 - s.rough * 0.7);
    float3 moon = moonDir.w * float3(0.55, 0.65, 1.0) * saturate(dot(N, moonDir.xyz)) * s.albedo;
    // indoors the sky is only seen through the door and windows: the roof's shadow handles the sun,
    // the hemisphere light and sky reflections drop to a dim bounce
    float ind = Indoor(P);
    amb *= lerp(1.0, indoorD.w + 0.1 * (1 - sunColor.w), ind);   // indoorD.w: how much sky the doors and windows let in
    specAmb *= lerp(1.0, 0.12, ind);
    moon *= 1 - ind;
    float3 c = direct + amb + specAmb + moon;
    c += PointLights(P, N, s.albedo);
    return c;
}

// Aerial perspective, two media:
//  * Rayleigh air (scale height 8 km): wavelength-dependent, turns distant land blue and lowers its contrast
//  * Mie haze (valley fog, fogParams) plus a thin dust layer: grey extinction, forward-scattering glow towards the sun
float HeightOD(float y0, float dy, float dist, float H)
{
    float k = dy / H;
    float od = exp(-y0 / H) * dist;
    return abs(k) > 1e-4 ? od * (1 - exp(-k)) / k : od;
}
float3 ApplyFog(float3 c, float3 P)
{
    float3 d = P - camPos.xyz;
    float dist = length(d);
    float3 V = d / max(dist, 1e-3);
    float rain = misc.z;
    float y0 = camPos.y - fogParams.z;
    // optical depths
    float odR = HeightOD(max(y0, 0), d.y, dist, 8000.0);
    float odFog = fogParams.x * HeightOD(y0, d.y, dist, 1.0 / fogParams.y);
    float odDust = (3.0e-5 + rain * 6e-5) * HeightOD(max(y0, 0), d.y, dist, 1400.0);
    float3 betaR = float3(5.8e-6, 13.5e-6, 33.1e-6) * 2.2;
    float3 Tr = exp(-betaR * odR);
    float odM = odFog * 0.55 + odDust;
    float Tm = exp(-odM);
    // in-scatter
    float3 hz = SkyColor(float3(V.x, max(V.y, 0.0) * 0.3 + 0.035, V.z));
    float mu = dot(V, sunDir.xyz);
    float g = 0.72, g2 = g * g;
    float hg = (1 - g2) / pow(max(1 + g2 - 2 * g * mu, 1e-3), 1.5);   // HG * 4pi
    float sunVis = saturate(sunDir.y * 8.0 + 0.2) * CloudShadowSoft();
    float3 mieCol = lerp(hz, Luma(hz).xxx, 0.35) * 0.9 + sunColor.rgb * hg * 0.022 * sunVis * fogParams.w;
    float3 rayCol = hz * 1.05;
    float3 col = c * Tr * Tm + rayCol * (1 - Tr) * Tm + mieCol * (1 - Tm);
    return lerp(col, lerp(col, Luma(col).xxx, 0.5), saturate(rain * (1 - Tm)));
}

// Instance record shared by mesh-style passes (StructuredBuffer at t0).
// Per-instance vertex stream (input slot 1).
struct Instance
{
    float4 r0 : INST0;      // world transform rows (3x4): world = float3(dot(r0,p), dot(r1,p), dot(r2,p))
    float4 r1 : INST1;
    float4 r2 : INST2;
    float4 color : INST3;   // rgb tint, a = emissive amount
    float4 params : INST4;  // x wind sway, y hit flash, z fade (dither alpha), w material
};

// ------------------------------------------------------------------ fullscreen
struct FSOut { float4 pos : SV_Position; float2 uv : TEXCOORD0; };
FSOut FullscreenVS(uint id : SV_VertexID)
{
    FSOut o;
    float2 uv = float2((id << 1) & 2, id & 2);
    o.uv = uv;
    o.pos = float4(uv * float2(2, -2) + float2(-1, 1), 0, 1);
    return o;
}
float3 ViewRay(float2 uv)
{
    float2 ndc = uv * float2(2, -2) + float2(-1, 1);
    float4 a = mul(float4(ndc, 0.0, 1), invViewProj);
    float4 b = mul(float4(ndc, 1.0, 1), invViewProj);
    return normalize(b.xyz / b.w - a.xyz / a.w);
}
