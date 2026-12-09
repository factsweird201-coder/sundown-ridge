// ===================================================================== sky
// SkyLutPS: renders the sky-view LUT (single scattering) each frame.
// SkyPS: full-screen sky with sun, moon, stars and a lit cloud layer.

float4 SkyLutPS(FSOut i) : SV_Target
{
    float3 d = SkyLutDir(i.uv);
    float3 c = AtmosphereScatter(d, sunDir.xyz, sunDir.w);
    // night sky base + moon-lit scattering (cheap approximation)
    float night = sunColor.w;
    float3 nightSky = float3(0.0025, 0.0045, 0.010) * (1.2 - 0.6 * saturate(d.y));
    nightSky += float3(0.01, 0.014, 0.025) * moonDir.w * pow(saturate(dot(d, moonDir.xyz) * 0.5 + 0.5), 3.0);
    c += nightSky * night;
    return float4(c, 1);
}

float3 Stars(float3 d)
{
    float3 p = d * 260.0;
    float3 cell = floor(p);
    float h = Hash13(cell);
    float3 f = frac(p) - 0.5;
    float star = 0;
    if (h > 0.985)
    {
        float r = length(f - (Hash13(cell + 7.1) - 0.5) * 0.6);
        float tw = 0.6 + 0.4 * sin(camPos.w * (2.0 + h * 5.0) + h * 40.0);
        star = smoothstep(0.12, 0.0, r) * (h - 0.985) * 66.0 * tw;
    }
    // Milky-way-ish band
    float bd = dot(d, normalize(float3(0.3, 0.45, 0.84))) * 4.0;
    float band = exp(-bd * bd);
    float neb = FbmTex(float2(atan2(d.z, d.x), d.y) * 0.6) * band;
    return star * float3(1.0, 0.95, 0.85) + neb * float3(0.020, 0.022, 0.03);
}

float4 SkyPS(FSOut i) : SV_Target
{
    float3 d = ViewRay(i.uv);
    float3 c = SkyColor(d);
    float night = sunColor.w;
    float3 L = sunDir.xyz;

    // sun disk (limb darkened) with transmittance-tinted colour
    float mu = dot(d, L);
    float disk = smoothstep(0.99985, 0.99993, mu);
    c += sunColor.rgb * disk * 22.0 * saturate(d.y * 40 + 1);
    // moon
    float mm = dot(d, moonDir.xyz);
    float moon = smoothstep(0.99955, 0.99965, mm);
    float crater = 0.85 + 0.15 * Noise(d.xz * 60.0);
    c += float3(0.9, 0.92, 1.0) * moon * crater * 1.6 * saturate(night * 1.5) * saturate(d.y * 30);
    c += float3(0.05, 0.06, 0.09) * pow(saturate(mm), 400.0) * night;
    // stars
    if (night > 0.01 && d.y > 0) c += Stars(d) * night * saturate(d.y * 6) * (1 - skyAmbient.w * 0.8);

    // flat cloud layer: reflections and the low setting (the main view raymarches volumetric clouds)
    if (d.y > 0.003 && (lightInfo.z < 0.5 || misc.w > 0.5))
    {
        float t = (kCloudHeight - camPos.y) / d.y;
        float3 P = camPos.xyz + d * t;
        float dens = CloudDensity(P.xz);
        if (dens > 0.001)
        {
            float2 toSun = normalize(L.xz + 1e-4) * 140.0;
            float occl = CloudDensity(P.xz + toSun) * 0.6 + CloudDensity(P.xz + toSun * 2.5) * 0.4;
            float light = exp(-occl * 2.2);
            float phase = 0.6 + 1.6 * pow(saturate(mu), 8.0) + 0.5 * pow(saturate(mu), 2.0);
            float3 sunLit = sunColor.rgb * light * phase * 0.9;
            float3 amb = skyAmbient.rgb * (0.55 + 0.45 * (1 - dens)) * 1.15;
            float3 cc = amb + sunLit;
            // silver lining at thin edges facing the sun
            cc += sunColor.rgb * pow(saturate(mu), 12.0) * (1 - dens) * 2.5;
            cc += float3(0.02, 0.025, 0.035) * moonDir.w * night;
            float fade = saturate(1 - t / 42000.0) * saturate(d.y * 12.0);
            float a = saturate(dens * 1.4) * fade;
            // distant clouds dissolve into the sky colour
            cc = lerp(cc, c, saturate(t / 42000.0) * 0.7);
            c = lerp(c, cc, a);
        }
    }
    return float4(c, 1);
}
