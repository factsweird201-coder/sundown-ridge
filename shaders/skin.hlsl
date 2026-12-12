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
    float2 fab : TEXCOORD7;     // x woven-fabric code, y metres per uv unit
    float extra_w : TEXCOORD8;  // < 0: a hair cap with strands drawn over it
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
    o.fab = v.extra.yz;
    o.extra_w = v.extra.w;
    if (fmod(floor(v.mat.w / 128.0), 2.0) >= 1.0)
    {
        // hair strand: both vertices of a point sit on the hair's centre line; spread them across the view direction.
        // Never thinner than a pixel; a hair finer than that keeps its true weight as partial coverage (tan.w), which
        // the pixel shader dithers and TAA resolves into a fine, soft strand
        float3 dir = normalize(t);
        float3 V = camPos.xyz - p;
        float dist = max(length(V), 1e-3);
        float3 sd = cross(dir, V / dist);
        float sl = length(sd);
        sd = sl > 1e-3 ? sd / sl : normalize(cross(dir, float3(0, 1, 0)) + 1e-4);
        float pix = 2.0 * dist * camFwd.w * screen.w;             // one pixel at this depth
        float hw = v.tan.w * (1.0 - 0.75 * v.uv.y * v.uv.y);      // tapers to a fine tip
        float hwp = max(hw, pix * 0.6);
        // under a hat (extra.w: the band's height in the bind pose, its front tipped up) the hair is pressed flat: gone
        if (v.extra.w > 0 && v.pos.y > v.extra.w + 0.13 * v.pos.z) hwp = 0;
        p += sd * (v.uv.x * 2.0 - 1.0) * hwp;
        o.wpos = p;
        o.tan = float4(dir, saturate(hw / max(hwp, 1e-6) * max(v.mat.y, 1.0)));   // mat.y: 1 / the share of hairs drawn (LOD)
    }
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

// trail mud: patchy, heaviest on the shins, the fronts of the knees and the boots; a dark wet core drying paler at the
// edges, flecks thrown higher up. Returns the amount (0..1) and its colour; lp: metres from the feet, +z forward.
float Mud(float3 lp, out float3 col)
{
    float big = SkinNoise(lp * 7.0 + 1.7), mid = SkinNoise(lp * 26.0 + 5.1), fine = SkinNoise(lp * 95.0 + 2.9);
    float low = saturate((0.72 - lp.y) / 0.62);                                  // rises from the ground
    float knee = exp(-pow((lp.y - 0.5) / 0.07, 2)) * saturate(lp.z * 25.0 + 0.3); // kneeling in it
    float n = big * 0.5 + mid * 0.35 + fine * 0.15;
    float m = smoothstep(0.5, 0.9, n + low * 0.36 + knee * 0.28 - 0.12) * (0.3 + 0.7 * low * low);
    float fleck = step(0.88, fine) * step(0.6, mid) * saturate((0.8 - lp.y) / 0.5) * 0.5;    // splashes thrown up
    float wet = smoothstep(0.62, 0.9, n + low * 0.25);                             // the thick, still-damp middle
    col = lerp(float3(0.2, 0.165, 0.12), float3(0.075, 0.062, 0.045), wet) * (0.85 + 0.3 * fine);
    return saturate(max(m, fleck));
}

// ---- woven fabric, drawn at true thread size in the garment's own uv space (uvm: metres); every detail fades out
// before it shrinks below a pixel (px: metres per pixel). Codes: 10 cotton shirt, 11 plaid flannel, 12 wool shirt;
// 20 wool trousers, 21 denim, 22 striped cassimere; 30 waxed-canvas duster, 31 leather jacket, 32 wool coat, 33 waistcoat.
float FabFade(float size, float px) { return saturate((size - px) / (size * 0.75)); }
// ribs along dir with pitch p: returns the height (0..1) and adds its slope to g (uv space, per unit of tilt)
float Rib(float2 uvm, float2 dir, float p, float amp, inout float2 g)
{
    float ph = dot(uvm, dir) * (6.2831853 / p);
    g += dir * cos(ph) * amp;
    return sin(ph) * 0.5 + 0.5;
}
void Fabric(inout Surf s, float code, float2 uvm, float px, float3 T, float3 B, float3 lp)
{
    float fam = floor(code / 10 + 0.01), typ = round(code - fam * 10);
    float2 g = 0;
    float n1 = SkinNoise(lp * 300.0), n2 = SkinNoise(lp * 35.0 + 4.4);
    if (fam < 1.5)                                                   // ---- shirts
    {
        if (typ < 0.5)                                               // cotton/linen: plain weave, slubby
        {
            float p = 0.0009, f = FabFade(p, px);
            float h = Rib(uvm, float2(1, 0), p, 0.16 * f, g) * Rib(uvm, float2(0, 1), p, 0.16 * f, g);
            s.albedo *= 1 + (h - 0.5) * 0.08 * f + (n1 - 0.5) * 0.06;
            s.rough = 0.88; s.sheen = 0.35;
        }
        else if (typ < 1.5)                                          // plaid flannel: dark bands both ways, a cream thread line, brushed nap
        {
            float rep = 0.066;
            float2 q = frac(uvm / rep);
            float soft = max(px / rep * 1.5, 0.012);
            float2 band = smoothstep(0.0, soft, q) * (1 - smoothstep(0.34, 0.34 + soft, q));
            float2 pin = 1 - smoothstep(0.0, max(px / rep * 1.5, 0.008), abs(q - 0.67) - 0.006);
            float2 mid = smoothstep(0.0, soft, abs(q - 0.17) - 0.05) ;
            float3 c = s.albedo * lerp(1.0, 0.5, band.x) * lerp(1.0, 0.5, band.y);
            c *= lerp(1.0, 1.25, (1 - mid.x) * band.x * 0.6) * lerp(1.0, 1.25, (1 - mid.y) * band.y * 0.6);
            float3 accent = lerp(s.albedo * 2.4 + 0.02, float3(0.42, 0.36, 0.26), 0.35);   // a lighter thread of the same cloth
            c = lerp(c, accent, saturate(max(pin.x, pin.y)) * 0.32);
            s.albedo = c * (0.95 + 0.1 * n1);
            float p = 0.0012, f = FabFade(p, px);
            Rib(uvm, normalize(float2(1, 1)), p, 0.12 * f, g);
            s.rough = 0.95; s.sheen = 0.75;
        }
        else                                                          // wool: twill, heathered fibres
        {
            float p = 0.0014, f = FabFade(p, px);
            Rib(uvm, normalize(float2(1, 1)), p, 0.18 * f, g);
            s.albedo *= 0.9 + 0.2 * n1;
            s.rough = 0.93; s.sheen = 0.6;
        }
    }
    else if (fam < 2.5)                                              // ---- trousers
    {
        if (typ > 0.5 && typ < 1.5)                                  // denim: steep twill, white weft showing, slubs, worn knees
        {
            float p = 0.0019, f = FabFade(p, px);
            float h = Rib(uvm, normalize(float2(1, 2.2)), p, 0.3 * f, g);
            float slub = SkinNoise(float3(uvm.x * 60.0, uvm.y * 1400.0, 0.3));
            s.albedo *= 1 + ((h - 0.5) * 0.3 + (slub - 0.5) * 0.18) * f;
            float knee = exp(-pow((lp.y - 0.5) / 0.08, 2)) * saturate(lp.z * 18.0) + 0.5 * exp(-pow((lp.y - 0.78) / 0.1, 2)) * saturate(lp.z * 14.0);
            float wear = saturate(knee * (0.4 + 0.8 * n2));
            s.albedo = lerp(s.albedo, Luma(s.albedo).xxx * 1.6 + 0.03, wear * 0.4);
            s.rough = 0.9; s.sheen = 0.2;
        }
        else                                                          // wool trousers (striped cassimere: fine lines down the leg)
        {
            float p = 0.0011, f = FabFade(p, px);
            Rib(uvm, normalize(float2(1, 1)), p, 0.15 * f, g);
            s.albedo *= 0.92 + 0.16 * n1;
            if (typ > 1.5)
            {
                float rep = 0.011, w = max(px * 1.2, 0.0006);
                float thin = 1 - smoothstep(0.0, w, abs(frac(uvm.x / rep) - 0.5) * rep - 0.0004);
                float wide = 1 - smoothstep(0.0, max(px * 1.2, 0.001), abs(frac(uvm.x / (rep * 4)) - 0.5) * rep * 4 - 0.0012);
                float vis = saturate(rep / max(px, 1e-5) * 0.25);
                s.albedo = lerp(s.albedo, s.albedo * 1.9 + 0.035, saturate(max(thin * 0.55, wide * 0.3)) * vis);
            }
            s.rough = 0.88; s.sheen = 0.45;
        }
    }
    else                                                              // ---- coats
    {
        if (typ < 0.5)                                               // waxed canvas: coarse plain weave, waxy patches and creases
        {
            float p = 0.0016, f = FabFade(p, px);
            float h = Rib(uvm, float2(1, 0), p, 0.26 * f, g) * Rib(uvm, float2(0, 1), p * 1.1, 0.26 * f, g);
            float wax = smoothstep(0.35, 0.75, n2);
            s.albedo *= (1 + (h - 0.5) * 0.12 * f) * lerp(1.0, 0.8, wax);
            s.rough = lerp(0.82, 0.5, wax); s.sheen = 0.15; s.f0 = 0.035;
        }
        else if (typ < 1.5)                                          // leather jacket: pebbled grain, darker oiled patches, scuffed lighter
        {
            float grain = SkinNoise(lp * 520.0), cell = SkinNoise(lp * 140.0 + 1.3);
            float scuff = smoothstep(0.62, 0.85, SkinNoise(lp * 22.0 + 7.1));
            s.albedo *= (0.85 + 0.25 * cell) * (0.95 + 0.1 * grain);
            s.albedo = lerp(s.albedo, Luma(s.albedo).xxx * 1.5 + 0.04, scuff * 0.35);
            g += float2(grain - 0.5, cell - 0.5) * 0.25;
            s.rough = lerp(0.42, 0.7, saturate(n2 + scuff * 0.5)); s.sheen = 0; s.f0 = 0.04; s.wrap = 0.05;
        }
        else if (typ < 2.5)                                          // wool coat: heavy twill, felted, heathered
        {
            float p = 0.0022, f = FabFade(p, px);
            Rib(uvm, normalize(float2(1, -1)), p, 0.13 * f, g);
            s.albedo *= 0.88 + 0.24 * n1;
            s.rough = 0.95; s.sheen = 0.7;
        }
        else                                                          // waistcoat: woven diamond figure, satin-bright on the motif
        {
            float rep = 0.012;
            float2 q = abs(frac(uvm / rep) - 0.5);
            float d = q.x + q.y;
            float vis = saturate(rep / max(px, 1e-5) * 0.2);
            float motif = (1 - smoothstep(0.26, 0.26 + max(px / rep * 2.0, 0.03), d)) * vis;
            s.albedo *= 1 + motif * 0.22 + (n1 - 0.5) * 0.06;
            float p = 0.0008, f = FabFade(p, px);
            Rib(uvm, normalize(float2(1, 1)), p, 0.1 * f, g);
            s.rough = lerp(0.8, 0.42, motif); s.sheen = lerp(0.3, 0.9, motif); s.f0 = 0.03;
        }
    }
    s.N = normalize(s.N - (T * g.x + B * g.y));
}

float4 SkinPS(SkinVOut i, bool front : SV_IsFrontFace) : SV_Target
{
    float2 fwUV = fwidth(i.uv);             // before any discard or branch (derivatives need uniform flow)
    float kind = i.mat.x;
    float flags = i.mat.w;
    float4 ta = tModA.Sample(sWrap, i.uv);
    if (fmod(floor(flags / 128.0), 2.0) >= 1.0)
    {
        // ---- a single hair. Coverage: the strand's soft cross profile x its sub-pixel weight, dithered (TAA blends it)
        float cov = ta.a * i.tan.w;
        float dth = frac(Hash12(i.pos.xy + frac(camPos.w * 7.31) * 113.0) + i.uv.y * 0.37);
        if (cov < 0.08 + dth * 0.85) discard;
        float rnd = saturate(length(i.nrm) - 1.0);                 // per hair: a few lighter, sun-bleached; a few darker
        float3 Ns = normalize(i.nrm);
        float3 Th = normalize(i.tan.xyz);
        float3 P = i.wpos;
        float3 V = normalize(camPos.xyz - P);
        float3 L = sunDir.xyz;
        // head hair: dyed (tint pre-divided by the map's mean luma); beard: the skin slot's tint is the hair colour, a < 0
        float3 col = i.tint.w > 0 ? i.tint.rgb * Luma(ta.rgb) : (i.tint.w < 0 ? i.tint.rgb * Luma(ta.rgb) * float3(1.0, 0.88, 0.78) : ta.rgb);   // beards run darker and redder than the hair
        col *= 0.85 + 0.32 * rnd;
        col = lerp(col, Luma(col).xxx * 1.15, step(0.93, rnd) * 0.5);      // the odd grey-white hair
        // deep in the hair the light is blocked by the hairs above: the roots sit in shade, the tips are lit
        float occ = lerp(0.55, 1.0, saturate(i.uv.y * 1.3 + 0.1));
        float shadow = misc.w > 0.5 ? 1.0 : SunShadow(P, Ns);
        float3 sun = sunColor.rgb * CloudShadow(P) * shadow * IndoorSun(P, 1.0);
        // diffuse around the strand (Kajiya-Kay), softened toward the scalp normal so the mass reads as a volume
        float tl = dot(Th, L), tv = dot(Th, V);
        float diff = lerp(saturate(dot(Ns, L) * 0.7 + 0.3), sqrt(saturate(1 - tl * tl)), 0.5);
        // Marschner-style lobes: R (white, shifted toward the root), TRT (hair-coloured, wider, toward the tip),
        // TT (light through the hair when it is behind: the bright rim of back-lit hair)
        float sinL = tl, sinV = tv;
        float cosD = cos(0.5 * (asin(clamp(sinL, -1, 1)) - asin(clamp(sinV, -1, 1))));
        float sh = sinL + sinV;
        float R = exp(-pow(sh + 0.12, 2) / 0.012) * cosD;
        float TRT = exp(-pow(sh - 0.2, 2) / 0.05) * cosD;
        float TT = pow(saturate(-dot(L, V)), 6.0) * saturate(1.0 - abs(sh) * 0.8);
        float3 spec = R * 0.45 + TRT * 0.75 * col + TT * 0.9 * col;
        float3 c = sun * (col * diff * occ + spec * occ);
        c += Ambient(Ns, 1.0) * col * occ * 0.9;
        c += SkyColor(reflect(-V, Ns)) * 0.03 * occ;
        c *= lerp(1.0, 0.7, Indoor(P) * 0.5);
        c = lerp(c, float3(1.2, 0.25, 0.15), i.mat.z);
        return float4(ApplyFog(c, P), 1);
    }
    if (fmod(flags, 2.0) >= 1.0)
    {
        // alpha-tested cards (hair, brows, lashes): dither the soft edge so it stays thin but not jagged
        float cut = (kind > 1.5 ? 0.18 : 0.5) + (Hash12(i.pos.xy) - 0.5) * 0.25;
        if (ta.a < cut) discard;
    }
    float shell = fmod(floor(flags / 16.0), 4.0);  // hair shells 1..3 over the cap: cut into tapering tufts
    float beardH = 0;                              // beard shells: how far up this strand reaches (0..1)
    if (shell > 0.5 && kind < 0.5)
    {
        // beard shells over the face: strands about a millimetre apart, as long as the growth (-tint.a: 0..1 stubble,
        // +1 for a grown beard) and the beard map allow; a stubble only reaches the first shell
        float grow = max(-i.tint.a, 0.0);
        float bm = tModB.Sample(sWrap, i.uv).a;
        float F = max(i.fab.y, 0.01) / 0.0011;
        float2 g = i.uv * F, c = floor(g);
        float dmin = 9.0, hsh = 0.0;
        [unroll] for (int dy = -1; dy <= 1; dy++)
        [unroll] for (int dx = -1; dx <= 1; dx++)
        {
            float2 o = float2(dx, dy), h2 = Hash22(c + o);
            float d = length(g - (c + o + h2 * 0.8 + 0.1));
            if (d < dmin) { dmin = d; hsh = h2.x; }
        }
        float edge = (SkinNoise(i.lpos * 160.0) - 0.5) * 0.35;
        float m = smoothstep(0.25, 0.75, bm + edge);
        float len = (saturate(grow) * 0.3 + saturate(grow - 1.0) * 0.7) * m * (0.55 + 0.45 * hsh);
        if (grow < 1.0 && hsh < 0.4) discard;                                   // stubble: not every follicle shows
        float lod = max(fwUV.x, fwUV.y) * F;
        float r = 0.5 * (1.0 - shell / 3.8) * saturate(2.4 - lod * 1.2) * lerp(0.6, 1.0, saturate(grow - 1.0));   // stubble: sparser, finer
        if (len < (shell - 0.5) / 3.0 || dmin > r) discard;
        beardH = shell / 3.0;
    }
    else if (shell > 0.5)
    {
        const float F = 110.0;                       // tufts per uv unit (clumps about half a centimetre apart)
        float2 g = i.uv * F, c = floor(g);
        float dmin = 9.0;
        [unroll] for (int dy = -1; dy <= 1; dy++)
        [unroll] for (int dx = -1; dx <= 1; dx++)
        {
            float2 o = float2(dx, dy);
            dmin = min(dmin, length(g - (c + o + Hash22(c + o) * 0.8 + 0.1)));
        }
        float lod = max(fwUV.x, fwUV.y) * F;         // shells fade out once a tuft is under a couple of pixels
        float r = 0.7 * (1.0 - shell / 3.6) * saturate(2.4 - lod * 1.4);
        if (dmin > r || ta.a < 0.5 + 0.08 * shell) discard;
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
    bool roughMap = kind < 0.5 && fmod(floor(flags / 64.0), 2.0) >= 1.0;   // the head map keeps roughness in alpha
    if (roughMap) s.rough = ta.a;
    float hairMask = 0;                     // skin maps carry where a beard grows in alpha
    if (fmod(floor(flags / 4.0), 2.0) >= 1.0)
    {
        float4 tb = tModB.Sample(sWrap, i.uv);
        hairMask = tb.a;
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
        s.rough = roughMap ? clamp(s.rough + (pore - 0.5) * 0.06, 0.1, 0.85) : clamp(s.rough + (pore - 0.5) * 0.18, 0.3, 0.8);
        s.f0 = 0.028;
        s.wrap = float3(0.4, 0.21, 0.13);           // light soaks into skin and comes back out redder past the shadow line
        s.N = normalize(s.N + (T * (SkinNoise(lp * 1400.0) - 0.5) + B * (SkinNoise(lp * 1400.0 + 7.7) - 0.5)) * 0.08);
        // stubble / short beard: tint.rgb = hair colour, -tint.a = stubble (0..1) + 1 for a grown-out beard
        float grow = max(-i.tint.a, 0.0);
        if (beardH > 0)
        {   // a beard strand: hair colour, darker at the root, catching light at the tips; dry, no skin glow
            float3 hc = i.tint.rgb;
            s.albedo = hc * (0.5 + 0.45 * beardH) + 0.01;
            s.rough = 0.62; s.wrap = 0.05; s.f0 = 0.04;
            s.ao *= 0.6 + 0.4 * beardH;
            s.N = normalize(s.N + (T * (SkinNoise(lp * 1800.0) - 0.5) + B * (SkinNoise(lp * 1800.0 + 3.3) - 0.5)) * 0.6);
        }
        else if (grow > 0.001 && kind < 0.5)
        {
            float amt = saturate(grow), beard = saturate(grow - 1.0);
            float edge = SkinNoise(lp * 160.0) - 0.5;                  // ragged growth line, not an airbrushed edge
            float m = smoothstep(0.2, 0.75, hairMask + edge * (0.45 - 0.2 * beard));
            float grain = SkinNoise(lp * 2200.0);                       // individual hairs
            float clump = SkinNoise(lp * 380.0 + 5.3);
            float h = m * saturate(amt * (0.35 + 0.75 * grain) + beard * (0.55 + 0.45 * clump));
            float3 hc = i.tint.rgb;
            s.albedo = lerp(s.albedo, s.albedo * 0.45 + hc * 0.7, saturate(h * (0.75 + 0.25 * beard)));
            s.rough = lerp(s.rough, 0.72, h);
            s.wrap *= 1 - 0.65 * h;                                     // hair doesn't glow like skin
            s.N = normalize(s.N + (T * (grain - 0.5) + B * (clump - 0.5)) * 0.35 * beard * m);
        }
    }
    else if (kind < 1.5)                    // eyes: wet cornea
    {
        s.rough = 0.05; s.f0 = 0.03; s.wrap = 0.2; s.ao = 0.9;
        // sclera: never paper white; ivory, a little pink with fine vessels toward the corners
        float wht = saturate((Luma(s.albedo) - 0.35) * 3.0);
        float ves = SkinNoise(lp * 900.0);
        s.albedo = lerp(s.albedo, s.albedo * float3(0.93, 0.84, 0.78) * (0.94 + 0.06 * ves), wht);
    }
    else if (kind < 2.5)                    // hair cards: strand-aligned (Kajiya-Kay) highlights
    {
        s.rough = 0.55; s.wrap = 0.25; s.ao = lerp(0.55, 1.0, ta.a);
        if (i.extra_w < 0) { s.albedo *= 0.55; s.ao *= 0.6; }   // strands drawn over this cap: it is the shadowed hair beneath
        if (fmod(floor(flags / 8.0), 2.0) < 1.0)
        {   // head hair: dark at the roots, the tufts' tips lighter and catching the light
            s.ao *= 0.68 + 0.1 * shell;
            s.albedo *= 0.9 + 0.08 * shell;
        }
        if (fmod(floor(flags / 8.0), 2.0) >= 1.0) { s.f0 = 0.02; s.specOcc = 0.5; s.rough = 0.62; }   // coarse horse hair: duller
        float3 V = normalize(camPos.xyz - P);
        float3 Hh = normalize(sunDir.xyz + V);
        float3 Ts = fmod(floor(flags / 8.0), 2.0) >= 1.0 ? T : B;    // strand direction on the card
        Ts = normalize(Ts + N * (SkinNoise(lp * 300.0) - 0.5) * 0.6);
        float th = dot(Ts, Hh);
        float k1 = pow(sqrt(saturate(1 - th * th)), 80.0);
        extra = sunColor.rgb * CloudShadow(P) * SunShadow(P, N) * saturate(dot(N, sunDir.xyz) + 0.25) * (k1 * 0.05 + k1 * 0.15 * s.albedo);
    }
    else if (kind < 3.5)                    // cloth: woven detail, soft sheen, trail dust up from the ground, wear and grime
    {
        if (i.fab.x > 0.5) Fabric(s, i.fab.x, i.uv * i.fab.y, max(fwUV.x, fwUV.y) * i.fab.y, T, B, lp);
        float f = SkinNoise(lp * 700.0);
        float stain = SkinNoise(lp * 9.0 + 2.3), mott = SkinNoise(lp * 40.0 + 0.7);
        s.albedo *= (0.92 + 0.16 * f) * (0.86 + 0.24 * stain);
        float dust = saturate((0.62 - lp.y) / 0.5) * (0.45 + 0.55 * mott);              // hems, cuffs and lower legs
        dust += 0.25 * saturate(N.y) * mott;                                            // settles on shoulders and folds
        s.albedo = lerp(s.albedo, float3(0.36, 0.31, 0.25) * (0.8 + 0.3 * f), saturate(dust) * 0.42);
        s.albedo = lerp(s.albedo, Luma(s.albedo).xxx, 0.12 + 0.18 * stain);             // sun-faded
        float3 mudc; float mud = Mud(lp, mudc) * saturate((0.75 - lp.y) / 0.2);
        s.albedo = lerp(s.albedo, mudc, mud * 0.7);
        dust = saturate(dust + mud);
        if (i.fab.x > 0.5) { s.rough = lerp(s.rough, 0.95, saturate(dust)); s.sheen *= 1 - saturate(dust); }
        else { s.rough = lerp(0.8, 0.95, saturate(dust)); s.sheen = 0.5 * (1 - saturate(dust)); }
        if (i.fab.x < 30.5 || i.fab.x > 31.5) s.wrap = 0.12;
    }
    else if (kind < 4.5)                    // leather boots: scuffs, dust on the toes and soles
    {
        float sc = SkinNoise(lp * 120.0);
        s.rough = lerp(0.42, 0.75, sc);
        float dust = saturate(1 - lp.y / 0.12) * (0.5 + 0.5 * sc) + 0.35 * saturate(N.y) * sc;   // soles, welts, toe tops
        s.albedo = lerp(s.albedo, float3(0.32, 0.27, 0.20), saturate(dust) * 0.5);
        float3 mudc; float mud = Mud(lp + float3(0, 0.08, 0), mudc);
        s.albedo = lerp(s.albedo, mudc, mud * 0.9);
        s.rough = lerp(s.rough, 0.95, saturate(dust * 0.5 + mud));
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
    if (kind < 1.5 && beardH <= 0)                  // skin and eyes
    {
        // character fill: the bounce off sunlit ground, a hat's underside and everything around keeps a face readable
        // in shade, the way film lights one; the plain sky term alone leaves a face under a brim near black
        float3 V = normalize(camPos.xyz - P);
        float facing = saturate(dot(s.N, V) * 0.6 + 0.4);
        float inShade = 1 - shadow * saturate(dot(s.N, sunDir.xyz) * 2.0 + 0.3);
        float3 fill = (sunColor.rgb * 0.07 + Ambient(float3(0, 1, 0), 1) * 0.3) * (1 - Indoor(P) * 0.6);
        c += s.albedo * fill * facing * inShade * s.ao;
    }
    c = lerp(c, float3(1.2, 0.25, 0.15), i.mat.z);
    c = ApplyFog(c, P);
    return float4(c, 1);
}
