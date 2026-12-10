// ===================================================================== grass
// Fully GPU-placed grass clumps on a camera-centred grid. The clump mesh's
// vertex y (0..1) is the bend weight; colour a = tip factor.
// dp0: x,y grid origin (snapped), z cell size, w grid N
// dp1: x fade start, y fade end, z density 0..1, w flower mode

struct VIn { float3 pos : POSITION; float3 nrm : NORMAL; float4 col : COLOR; };
struct VOut
{
    float4 pos : SV_Position;
    float3 wpos : TEXCOORD0;
    float3 nrm : TEXCOORD1;
    float4 col : TEXCOORD2;
};

VOut GrassVS(VIn v, uint inst : SV_InstanceID)
{
    VOut o;
    float N = dp0.w;
    float2 cell = float2(fmod((float)inst, N), floor((float)inst / N));
    float2 base = dp0.xy + (cell - N * 0.5) * dp0.z;
    float2 rnd = Hash22(base * 0.731 + dp1.w * 17.0);
    float2 xz = base + (rnd - 0.5) * dp0.z * 1.6;
    float h = TerrainHeight(xz);
    float4 bio = BiomeAt(xz);
    float3 Nt = TerrainNormal(xz, worldInfo.w);
    float dist = length(xz - camPos.xz);

    // where does grass grow?
    float n = FbmTex(xz / 40.0);
    float grow = saturate(1 - bio.r * 1.6) * saturate((Nt.y - 0.78) * 8.0) * saturate((h - worldInfo.z - 0.4) * 2.0);
    grow *= saturate(1 - bio.a * 2.5) * saturate((SnowLineAt(float3(xz.x, h, xz.y)) - 20.0 - h) / 50.0);
    grow *= saturate(0.35 + n * 1.2 + bio.b * 0.6) * saturate(1 - bio.g * 0.55);
    if (dp1.w > 0.5) grow *= saturate((bio.b - 0.25) * 3.0) * step(0.86, Hash12(base * 3.17));   // flowers: meadows only, sparse
    float keep = step(Hash12(base * 1.37), dp1.z * grow * 1.15);
    float fade = saturate((dp1.y - dist) / (dp1.y - dp1.x));
    // blades right at the camera become huge flat slabs: shrink them away inside ~2.5 m
    float camD = length(float3(xz.x, h + 0.4, xz.y) - camPos.xyz);
    float nearFade = saturate((camD - 1.0) / 1.8);
    float scale = keep * fade * nearFade * (0.6 + 0.8 * rnd.y) * (0.5 + grow * 0.7) * (dp1.w > 0.5 ? 1.0 : (0.75 + bio.b * 0.6));

    float ang = rnd.x * 6.2831;
    float cs = cos(ang), sn = sin(ang);
    // distant clumps spread a little wider so thin blades keep their pixel coverage
    // (and drop their inner blades), which stops far grass from flickering
    float far = saturate((dist - 18.0) / 60.0);
    float3 lp = v.pos * scale;
    lp.xz *= 1.0 + far * 0.9;
    if (far > 0.3 + 0.6 * Hash12(base * 2.13) && v.col.b * 16.0 < 4.0) lp = 0;   // thin out clump by clump, no ring
    float3 p = float3(lp.x * cs - lp.z * sn, lp.y, lp.x * sn + lp.z * cs);

    // ---- wind: gusts travel downwind as broad waves, ripples ride on top, each blade
    // flutters with its own phase and stiffness, and the blade bends along an arc
    // (length preserved) instead of shearing sideways.
    float2 wd = normalize(windInfo.xy + float2(1e-4, 0));
    float strength = groundAmbient.w;
    float tw = windInfo.z;
    float gust = tNoise.SampleLevel(sWrap, xz * 0.011 - wd * tw * 0.055, 0).r;
    gust = saturate((gust - 0.32) * 2.3);
    gust *= gust;
    float ripple = tNoise.SampleLevel(sWrap, xz * 0.07 - wd * tw * 0.3, 0).g - 0.5;
    float swirl = (tNoise.SampleLevel(sWrap, xz * 0.02 + tw * 0.01, 0).b - 0.5) * 0.9;
    float2 bdir = float2(wd.x * cos(swirl) - wd.y * sin(swirl), wd.x * sin(swirl) + wd.y * cos(swirl));
    float ph = v.col.r * 6.2831 + rnd.x * 6.2831;
    float stiff = lerp(0.75, 1.25, v.col.g);
    float flutter = (sin(tw * 6.5 + ph) * 0.05 + sin(tw * 10.7 + ph * 1.7) * 0.025) * (1 - far);   // far blades are sub-pixel: fluttering them only sparkles
    ripple *= 1 - far * 0.7;
    float theta = 0.08 + 0.22 * strength + gust * (0.25 + 0.75 * strength) * (0.7 + 0.5 * windInfo.w) + ripple * 0.3 * (0.3 + strength) + flutter * (0.5 + strength);
    theta = clamp(theta / stiff, -0.25, 1.3);
    float tb = v.col.a;
    float bendA = theta * tb;                      // the arc curls more toward the tip
    float hgt = p.y;
    p.xz += bdir * hgt * sin(bendA) * 0.9;
    p.y = hgt * cos(bendA);
    float3 w = float3(xz.x, h, xz.y) + p;
    o.wpos = w;
    o.nrm = normalize(lerp(Nt, float3(sn, 0.4, -cs), 0.35) + float3(bdir.x, 0, bdir.y) * bendA * 0.4);

    // colour from the same biome logic as the terrain (dry gold <-> lush green)
    float3 dry = lerp(float3(0.46, 0.38, 0.18), float3(0.36, 0.35, 0.16), n);
    float3 lush = lerp(float3(0.17, 0.27, 0.08), float3(0.25, 0.33, 0.11), rnd.y);
    float3 col = lerp(dry, lush, saturate(bio.b * 1.3));
    col *= 0.8 + 0.4 * rnd.x;
    float tip = v.col.a;
    // each blade varies a little in hue; some tips are bleached dry
    float bh = Hash12(base * 5.3 + v.col.r * 7.0);
    col *= lerp(float3(0.92, 1.0, 0.9), float3(1.08, 0.98, 0.86), bh);
    col = lerp(col, float3(0.62, 0.52, 0.30), tip * tip * saturate(bh * 1.6 - 0.6) * (1 - bio.b * 0.7));
    col = lerp(col * lerp(0.38, 0.68, far), col * lerp(1.12, 0.98, far), tip);   // base-to-tip contrast fades out with distance
    col *= 1.0 + gust * 0.16 * tip;       // gust waves read as light rolling across the field
    if (dp1.w > 0.5)
    {
        float k = Hash12(base * 9.1);
        float3 fl = k < 0.33 ? float3(0.45, 0.25, 0.75) : (k < 0.6 ? float3(0.95, 0.75, 0.15) : (k < 0.8 ? float3(0.85, 0.22, 0.12) : float3(0.9, 0.9, 0.85)));
        col = lerp(float3(0.15, 0.25, 0.08), fl, step(0.7, v.pos.y));
    }
    o.col = float4(col, tip);
    o.pos = mul(float4(w, 1), viewProj);
    if (scale < 0.02) o.pos = float4(0, 0, -1, 1);   // cull: outside clip volume
    return o;
}

float4 GrassPS(VOut i, bool front : SV_IsFrontFace) : SV_Target
{
    float3 P = i.wpos;
    float3 N = normalize(i.nrm);
    float3 V = normalize(camPos.xyz - P);
    float shadow = SunShadow(P, float3(0, 1, 0));
    float3 c = ShadeSurface(i.col.rgb, N, P, shadow, 0.55 + 0.45 * i.col.a, 12.0, 0.05, 0.5);
    // translucency when looking towards the sun (golden backlit grass)
    float back = pow(saturate(dot(-V, sunDir.xyz)), 3.0);
    c += i.col.rgb * sunColor.rgb * back * shadow * CloudShadow(P) * 0.9 * i.col.a;
    c = ApplyFog(c, P);
    return float4(c, 1);
}
