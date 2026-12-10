// ===================================================================== particles
// Camera-facing (or velocity-stretched) quads from a StructuredBuffer.
// type (params.y): 0 soft glow, 1 smoke/dust (lit, noisy), 2 spark/tracer, 3 rain, 4 leaf/feather (lit, opaque-ish), 5 snowflake (lit, soft)

struct Particle     // per-instance stream
{
    float4 posSize : PART0;     // xyz, w size (m)
    float4 color : PART1;       // rgba (premultiplied-ish intensity in rgb)
    float4 dirLen : PART2;      // xyz stretch axis, w stretch length
    float4 params : PART3;      // x rotation, y type, z age 0..1, w seed
};

struct VOut
{
    float4 pos : SV_Position;
    float2 uv : TEXCOORD0;
    float4 col : TEXCOORD1;
    float4 prm : TEXCOORD2;
    float3 wpos : TEXCOORD3;
};

VOut ParticleVS(uint vid : SV_VertexID, Particle p)
{
    uint k = vid % 6;
    float2 corners[6] = { float2(-1, -1), float2(1, -1), float2(1, 1), float2(-1, -1), float2(1, 1), float2(-1, 1) };
    float2 c = corners[k];
    float3 P = p.posSize.xyz;
    float3 toCam = normalize(camPos.xyz - P);
    float3 right, up;
    if (p.dirLen.w > 0.0)
    {
        float3 axis = normalize(p.dirLen.xyz);
        right = normalize(cross(axis, toCam)) * p.posSize.w;
        up = axis * (p.dirLen.w * 0.5);
        P += axis * (p.dirLen.w * -0.5 * 0.0);
    }
    else
    {
        float3 r0 = normalize(cross(float3(0, 1, 0), toCam) + float3(1e-4, 0, 0));
        float3 u0 = cross(toCam, r0);
        float cs = cos(p.params.x), sn = sin(p.params.x);
        right = (r0 * cs + u0 * sn) * p.posSize.w;
        up = (u0 * cs - r0 * sn) * p.posSize.w;
    }
    float3 w = P + right * c.x + up * c.y;
    VOut o;
    o.pos = mul(float4(w, 1), viewProj);
    o.uv = c;
    float type = p.params.y;
    float4 col = p.color;
    if (type > 0.5 && type < 1.5 || type > 3.5)
    {
        // lit smoke/dust/leaves: ambient + sun, with fog
        float3 lit = skyAmbient.rgb * 0.9 + sunColor.rgb * (0.35 + 0.4 * saturate(dot(-toCam, sunDir.xyz)));
        col.rgb *= lit;
        col.rgb = ApplyFog(col.rgb, w);
    }
    o.col = col;
    o.prm = p.params;
    o.wpos = w;
    return o;
}

float4 ParticlePS(VOut i) : SV_Target
{
    float type = i.prm.y;
    float r = length(i.uv);
    float a;
    if (type < 0.5) a = pow(saturate(1 - r), 2.2);
    else if (type < 1.5)
    {
        float n = NoiseP(i.uv * 0.35 + i.prm.w * 7.0 + i.prm.z * 0.15);
        a = saturate((1 - r) * 1.6 - (1 - n) * 0.9);
        a *= a;
    }
    else if (type < 2.5) a = saturate(1 - abs(i.uv.x)) * saturate(1 - abs(i.uv.y) * 0.8);
    else if (type < 3.5) a = saturate(1 - abs(i.uv.x) * 1.2) * 0.6;
    else if (type < 4.5) a = step(r, 0.9);
    else a = pow(saturate(1 - r), 1.4);   // snowflake
    if (a <= 0.003) discard;
    return float4(i.col.rgb, i.col.a * a);
}
