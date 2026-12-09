// ===================================================================== skinned characters
// MPFB (MakeHuman) characters exported by tools/make_humans.py. GPU skinning with up to 4 bones per
// vertex; the palettes (t13) hold world-space 3x4 bone matrices as rows of float4. Per-draw textures:
// tModA = sRGB albedo (alpha = coverage), tModB = tangent-space normal (OpenGL y-up).

#ifdef WEB
StructuredBuffer<float4> tPalette : register(t13);   // WebGPU has no typed buffers
#else
Buffer<float4> tPalette : register(t13);   // all of this frame's bone palettes
#endif

struct SkinVIn
{
    float3 pos : POSITION;
    float3 nrm : NORMAL;
    float2 uv : TEXCOORD0;
    float4 tan : TANGENT;
    uint4 j : BLENDINDICES;
    float4 w : BLENDWEIGHT;
    float4 mat : TEXCOORD1;     // per draw: x kind, y roughness, z flash, w flags (1 alpha test, 4 has normal map, 8 strands run along u)
    float4 tint : TEXCOORD2;    // rgb tint, a = amount (0 keeps the texture colour)
    float4 extra : TEXCOORD3;   // x = first palette row of this character
};
struct SkinVOut
{
    float4 pos : SV_Position;
    float3 wpos : TEXCOORD0;
    float3 nrm : TEXCOORD1;
    float4 tan : TEXCOORD2;
    float2 uv : TEXCOORD3;
    float4 mat : TEXCOORD4;
    float4 tint : TEXCOORD5;
    float3 lpos : TEXCOORD6;    // bind-pose position (stable procedural detail)
};

void Skin(SkinVIn v, out float3 p, out float3 n, out float3 t)
{
    float4 r0 = 0, r1 = 0, r2 = 0;
    uint base = (uint)v.extra.x;
    [unroll] for (int k = 0; k < 4; k++)
    {
        uint b = base + v.j[k] * 3;
        float w = v.w[k];
        r0 += tPalette.Load(b) * w; r1 += tPalette.Load(b + 1) * w; r2 += tPalette.Load(b + 2) * w;
    }
    float4 p4 = float4(v.pos, 1);
    p = float3(dot(r0, p4), dot(r1, p4), dot(r2, p4));
    n = float3(dot(r0.xyz, v.nrm), dot(r1.xyz, v.nrm), dot(r2.xyz, v.nrm));
    t = float3(dot(r0.xyz, v.tan.xyz), dot(r1.xyz, v.tan.xyz), dot(r2.xyz, v.tan.xyz));
}

SkinVOut SkinVS(SkinVIn v)
{
    SkinVOut o;
    float3 p, n, t;
    Skin(v, p, n, t);
    o.wpos = p;
    o.nrm = n;
    o.tan = float4(t, v.tan.w);
    o.uv = v.uv;
    o.mat = v.mat;
    o.tint = v.tint;
    o.lpos = v.pos;
    o.pos = mul(float4(p, 1), viewProj);
    return o;
}

struct SkinSOut { float4 pos : SV_Position; float2 uv : TEXCOORD0; float flags : TEXCOORD1; };
SkinSOut SkinShadowVS(SkinVIn v)
{
    float3 p, n, t;
    Skin(v, p, n, t);
    SkinSOut o;
    o.pos = mul(float4(p, 1), float4x4(dp0, dp1, dp2, dp3));
    o.uv = v.uv;
    o.flags = v.mat.w;
    return o;
}
void SkinShadowPS(SkinSOut i)
{
    if (fmod(i.flags, 2.0) >= 1.0 && tModA.Sample(sWrap, i.uv).a < 0.5) discard;
}

float SkinNoise(float3 p) { return tNoise.Sample(sWrap, p.xy * 0.37 + p.z * 0.61).r * 0.5 + tNoise.Sample(sWrap, p.zy * 0.41 - p.x * 0.53).g * 0.5; }

float4 SkinPS(SkinVOut i, bool front : SV_IsFrontFace) : SV_Target
{
    float kind = i.mat.x;
    float flags = i.mat.w;
    float4 ta = tModA.Sample(sWrap, i.uv);
    if (fmod(flags, 2.0) >= 1.0)
    {
        // alpha-tested cards (hair, brows, lashes): dither the soft edge so it stays thin but not jagged
        float cut = (kind > 1.5 ? 0.18 : 0.5) + (Hash12(i.pos.xy) - 0.5) * 0.25;
        if (ta.a < cut) discard;
    }
    float3 N = normalize(i.nrm);
    if (!front) N = -N;
    float3 T = normalize(i.tan.xyz - N * dot(i.tan.xyz, N));
    float3 B = cross(N, T) * (i.tan.w < 0 ? -1.0 : 1.0);
    if (!front) B = -B;
    float3 P = i.wpos;
    float3 albedo = ta.rgb;
    // outfit colour: re-tint the texture by its luminance, keeping folds, seams and weave
    if (i.tint.a > 0)
    {
        float l = Luma(albedo);
        float3 dyed = i.tint.rgb * l;   // tint arrives pre-divided by the texture's mean luminance
        albedo = lerp(albedo, dyed, i.tint.a);
    }
    Surf s = MakeSurf(albedo, N);
    s.rough = i.mat.y;
    if (fmod(floor(flags / 4.0), 2.0) >= 1.0)
    {
        float4 tb = tModB.Sample(sWrap, i.uv);
        float3 tn = float3(tb.xy * 2 - 1, 0);
        tn.z = sqrt(saturate(1 - dot(tn.xy, tn.xy)));
        s.N = normalize(T * tn.x + B * tn.y + N * tn.z);
        s.rough = sqrt(saturate(s.rough * s.rough + tb.z));   // filtered normal variance widens the lobe
    }
    float3 extra = 0;
    float3 lp = i.lpos;
    if (kind < 0.5)                         // skin: subsurface wrap, oily T-zone, pore-scale breakup
    {
        float pore = SkinNoise(lp * 900.0);
        float mott = SkinNoise(lp * 60.0 + 3.1);
        s.albedo *= 0.94 + 0.12 * mott;
        s.rough = clamp(s.rough + (pore - 0.5) * 0.18, 0.3, 0.8);
        s.f0 = 0.028;
        s.wrap = float3(0.34, 0.18, 0.12);
        s.N = normalize(s.N + (T * (SkinNoise(lp * 1400.0) - 0.5) + B * (SkinNoise(lp * 1400.0 + 7.7) - 0.5)) * 0.08);
    }
    else if (kind < 1.5)                    // eyes: wet cornea
    {
        s.rough = 0.05; s.f0 = 0.03; s.wrap = 0.2; s.ao = 0.9;
    }
    else if (kind < 2.5)                    // hair cards: strand-aligned (Kajiya-Kay) highlights
    {
        s.rough = 0.55; s.wrap = 0.25; s.ao = lerp(0.55, 1.0, ta.a);
        if (fmod(floor(flags / 8.0), 2.0) >= 1.0) { s.f0 = 0.02; s.specOcc = 0.5; s.rough = 0.62; }   // coarse horse hair: duller
        float3 V = normalize(camPos.xyz - P);
        float3 Hh = normalize(sunDir.xyz + V);
        float3 Ts = fmod(floor(flags / 8.0), 2.0) >= 1.0 ? T : B;    // strand direction on the card
        Ts = normalize(Ts + N * (SkinNoise(lp * 300.0) - 0.5) * 0.6);
        float th = dot(Ts, Hh);
        float k1 = pow(sqrt(saturate(1 - th * th)), 80.0);
        extra = sunColor.rgb * CloudShadow(P) * SunShadow(P, N) * saturate(dot(N, sunDir.xyz) + 0.25) * (k1 * 0.05 + k1 * 0.15 * s.albedo);
    }
    else if (kind < 3.5)                    // cloth: soft sheen and fibre breakup
    {
        float f = SkinNoise(lp * 700.0);
        s.albedo *= 0.92 + 0.16 * f;
        s.sheen = 0.5; s.wrap = 0.12;
    }
    else if (kind < 4.5)                    // leather boots: scuffs, dust on the toes and soles
    {
        float sc = SkinNoise(lp * 120.0);
        s.rough = lerp(0.42, 0.75, sc);
        float dust = saturate(1 - lp.y / 0.07) * (0.5 + 0.5 * sc);
        s.albedo = lerp(s.albedo, float3(0.30, 0.25, 0.19), dust * 0.35);
        s.rough = lerp(s.rough, 0.9, dust * 0.5);
    }
    else if (kind < 5.5) { }                // teeth: plain
    else if (kind < 6.5)                    // horse coat: short glossy hair, dust up the lower legs, hair-flow breakup
    {
        float fine = SkinNoise(lp * 520.0);
        float grain = SkinNoise(float3(lp.x * 900.0, lp.y * 140.0, lp.z * 140.0));
        s.albedo *= 0.9 + 0.12 * fine + 0.06 * grain;
        s.rough = clamp(s.rough + (fine - 0.5) * 0.12, 0.35, 0.85);
        s.f0 = 0.035; s.sheen = 0.35; s.wrap = float3(0.16, 0.12, 0.1);
        float dust = saturate((0.55 - lp.y) / 0.4) * (0.55 + 0.45 * SkinNoise(lp * 40.0));
        s.albedo = lerp(s.albedo, float3(0.36, 0.30, 0.23), dust * 0.45);
        s.rough = lerp(s.rough, 0.92, dust * 0.7);
        s.sheen *= 1 - dust;
    }
    else                                    // iron shoes: worn bright on the contact face
    {
        s.metal = 1; s.f0 = 0.5;
        s.albedo = lerp(float3(0.30, 0.29, 0.28), s.albedo, 0.3);
        s.rough = 0.4 + 0.25 * SkinNoise(lp * 300.0);
    }
    float shadow = misc.w > 0.5 ? 1.0 : SunShadow(P, N);
    float3 c = ShadePBR(s, P, shadow) + extra;
    c = lerp(c, float3(1.2, 0.25, 0.15), i.mat.z);
    c = ApplyFog(c, P);
    return float4(c, 1);
}
