// ===================================================================== water
// Lakes and rivers at a single water level. Per-pixel waves, planar
// reflection (tA) or sky reflection, depth-based colour and shore foam.
// dp0: x reflections on, y,z,w unused

struct VIn { float3 pos : POSITION; float3 nrm : NORMAL; float4 col : COLOR; };
struct VOut { float4 pos : SV_Position; float3 wpos : TEXCOORD0; };

VOut WaterVS(VIn v)
{
    VOut o;
    float3 w = float3(camPos.x + v.pos.x, worldInfo.z, camPos.z + v.pos.z);
    o.wpos = w;
    o.pos = mul(float4(w, 1), viewProj);
    return o;
}

// Analytic directional waves.  Each wave is faded out once it gets shorter than a few
// pixels (footprint filtering) and its slope energy moves into the glint roughness,
// so distant water turns into a soft sheen instead of sparkling noise.
static const int kWaves = 8;
static const float kLambda[kWaves] = {9.0, 5.7, 3.6, 2.3, 1.45, 0.92, 0.58, 0.37};
static const float kAngle[kWaves] = {0.0, 0.62, -0.5, 1.1, -0.95, 0.35, -0.28, 1.45};
static const float kSteep[kWaves] = {0.05, 0.048, 0.045, 0.04, 0.036, 0.032, 0.03, 0.026};

float2 WaveSlope(float2 xz, float t, float footprint, float amp, out float lostVar)
{
    float2 wd = normalize(windInfo.xy + float2(1e-4, 0));
    float2 g = 0;
    lostVar = 0;
    [unroll] for (int i = 0; i < kWaves; i++)
    {
        float ca = cos(kAngle[i]), sa = sin(kAngle[i]);
        float2 d = float2(wd.x * ca - wd.y * sa, wd.x * sa + wd.y * ca);
        float k = 6.2831853 / kLambda[i];
        float w = sqrt(9.81 * k);
        float s = kSteep[i] * amp;
        float keep = saturate((kLambda[i] / max(footprint, 1e-4) - 2.5) / 3.0);
        g += d * (s * keep * cos(dot(d, xz) * k - w * t + i * 1.7));
        lostVar += (1 - keep) * 0.5 * s * s;
    }
    return g;
}

float4 WaterPS(VOut i) : SV_Target
{
    float3 P = i.wpos;
    float footprint = max(length(ddx(P)), length(ddy(P)));
    float terrain = TerrainHeight(P.xz);
    float depth = worldInfo.z - terrain;
    if (depth < -0.05) discard;
    float3 toCam = camPos.xyz - P;
    float dist = length(toCam);
    float3 V = toCam / dist;
    float t = camPos.w;

    // wind strength + slowly drifting calm/rough patches ("cat's paws")
    float patch = NoiseP(P.xz / 55.0 + windInfo.xy * t * 0.004);
    float amp = (0.35 + 0.9 * groundAmbient.w) * (0.55 + 0.9 * patch) * (0.8 + 0.4 * windInfo.w);
    amp *= saturate(depth * 1.5 + 0.2);                       // shallows are calmer
    float lostVar;
    float2 g = WaveSlope(P.xz, t, footprint, amp, lostVar);
    // fine ripples from the mipmapped noise (fade naturally with distance)
    float e = 0.03;
    float2 ruv = P.xz / 1.6 + windInfo.xy * t * 0.05;
    float r0 = NoiseP(ruv), rx = NoiseP(ruv + float2(e, 0)), rz = NoiseP(ruv + float2(0, e));
    g += float2(rx - r0, rz - r0) / e * 0.012 * amp;
    float3 N = normalize(float3(-g.x, 1, -g.y));

    float NdV = saturate(dot(N, V));
    float fres = 0.02 + 0.98 * pow(1 - NdV, 5.0);
    float3 R = reflect(-V, N);
    float3 refl;
    if (dp0.x > 0.5)
    {
        float2 suv = i.pos.xy * screen.zw;
        // distortion shrinks with distance (it is a world-space slope seen through perspective), so far
        // water reflects as a calm mirror instead of breaking into horizontal scanlines
        float2 off = float2(N.x, -abs(N.z) * 1.6) * 0.045 / (1.0 + dist / 35.0);
        suv += off;
        // two taps along the vertical smear soften the reflection like real wind-stirred water
        float3 r1 = tA.SampleLevel(sClamp, suv, 0).rgb;
        float3 r2 = tA.SampleLevel(sClamp, suv + float2(0, 0.004 + 0.01 * amp / (1.0 + dist / 120.0)), 0).rgb;
        refl = lerp(r1, r2, 0.4);
    }
    else refl = SkyColor(R);

    // sun glint: GGX with roughness grown by the filtered-out wave slopes
    float rough = clamp(0.035 + sqrt(2.0 * lostVar) * 1.2 + footprint * 0.002, 0.035, 0.45);
    float a2 = rough * rough;
    float3 L = sunDir.xyz;
    float3 H = normalize(V + L);
    float NdH = saturate(dot(N, H)), NdL = saturate(dot(N, L));
    float dd = NdH * NdH * (a2 - 1) + 1;
    float D = a2 / (3.14159 * dd * dd);
    float FH = 0.02 + 0.98 * pow(1 - saturate(dot(V, H)), 5.0);
    float spec = min(D * FH * NdL * 0.25, 24.0);
    float3 specC = sunColor.rgb * spec * CloudShadow(P) * saturate(sunDir.y * 6.0);
    float ma2 = 0.02 + a2;
    float3 Hm = normalize(V + moonDir.xyz);
    float dm = saturate(dot(N, Hm)); dm = dm * dm * (ma2 - 1) + 1;
    specC += float3(0.6, 0.7, 1.0) * moonDir.w * min(ma2 / (3.14159 * dm * dm) * 0.02, 3.0);

    // water body: absorption along the view path, lit by sky and sun
    float path = depth / max(V.y, 0.12);
    float3 deep = float3(0.008, 0.03, 0.036);
    float3 shallow = float3(0.05, 0.12, 0.095);
    float3 body = lerp(shallow, deep, saturate(path / 7.0)) * (skyAmbient.rgb * 1.2 + sunColor.rgb * 0.25 * saturate(sunDir.y));
    float3 c = lerp(body, refl, fres) + specC;

    // shore foam: broken bands that drift with the lapping water
    float band = sin(depth * 14.0 - t * 1.3 + NoiseP(P.xz / 3.0) * 6.0) * 0.5 + 0.5;
    float foamN = NoiseP(P.xz / 2.1 + t * 0.03) * NoiseGP(P.xz / 5.3 - t * 0.02);
    float foam = saturate(1 - depth / 0.7) * saturate(foamN * 3.0 - 0.3) * (0.5 + 0.5 * band) * 0.85;
    c = lerp(c, (skyAmbient.rgb + sunColor.rgb * saturate(sunDir.y)) * 0.8, foam);

    float trans = exp(-path * 0.75);
    float alpha = saturate(lerp(1 - trans, 1, fres) + 0.06);
    alpha = max(alpha, foam);
    c = ApplyFog(c, P);
    return float4(c, alpha);
}
