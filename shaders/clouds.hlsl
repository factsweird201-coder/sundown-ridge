// ===================================================================== volumetric clouds
// CloudsPS raymarches a cumulus layer on a curved earth at half resolution and accumulates it over
// frames (each frame jitters the ray start). CloudCompositePS lays it over the scene at full resolution
// with a depth-aware upsample.
//   CloudsPS:          tA = scene depth -> raw (rgb in-scatter, a transmittance) + distances (x cloud km, y scene km)
//   CloudResolvePS:    temporal accumulation with variance clipping
//   CloudCompositePS:  tA = scene depth, tB = clouds, tC = cloud distances

static const float kEarthR = 6360000.0;

float SceneDistance(float2 uv, float z)
{
    if (z >= 0.99999) return 1e9;
    float2 ndc = uv * float2(2, -2) + float2(-1, 1);
    float4 p = mul(float4(ndc, z, 1), invViewProj);
    return length(p.xyz / p.w - camPos.xyz);
}

// distance along d to the sphere of radius r around the earth centre (camera is inside it)
float ShellExit(float3 ro, float3 d, float r)
{
    float b = dot(ro, d);
    float c = dot(ro, ro) - r * r;
    float disc = b * b - c;
    return disc < 0 ? -1 : -b + sqrt(disc);
}

float HG(float mu, float g) { float g2 = g * g; return (1 - g2) / (4 * PI * pow(max(1 + g2 - 2 * g * mu, 1e-4), 1.5)); }

struct CloudOut { float4 c : SV_Target0; float4 d : SV_Target1; };

CloudOut CloudsPS(FSOut i)
{
    CloudOut o;
    float2 uv = i.uv;
    float3 d = ViewRay(uv);
    float z = tA.SampleLevel(sPoint, uv, 0).r;
    float sceneD = SceneDistance(uv, z);

    float3 ro = float3(0, kEarthR + camPos.y, 0);
    float t0 = ShellExit(ro, d, kEarthR + kCloudBase);
    float t1 = ShellExit(ro, d, kEarthR + kCloudTop);
    float tMax = min(min(t1, 90000.0), sceneD);
    float3 S = 0;
    float T = 1;
    float cloudD = -1;
    if (camPos.y < kCloudBase && t0 > 0 && t0 < tMax)
    {
        float span = tMax - t0;
        int N = (int)lerp(72.0, 40.0, saturate(d.y * 2.5));
        float ds = span / N;
        float jit = frac(Hash12(i.pos.xy) + camPos.w * 7.31);
        float3 L = sunDir.xyz;
        float mu = dot(d, L);
        // two-lobe phase: strong forward silver lining plus soft back scatter
        float ph0 = lerp(HG(mu, 0.75), HG(mu, -0.2), 0.35);
        float ph1 = lerp(HG(mu, 0.4), HG(mu, -0.1), 0.35);
        float ph2 = HG(mu, 0.1);
        float3 sunL = sunColor.rgb * (4.0 * PI * 0.55);
        float3 moonL = float3(0.5, 0.6, 0.85) * moonDir.w * 0.35;
        // the ground fill light is boosted at night for playability; clouds take the real (dark) sky instead
        float nightK = lerp(1.0, 0.28, sunColor.w);
        float3 skyTop = skyAmbient.rgb * 1.25 * nightK, skyBot = (groundAmbient.rgb * 0.55 + skyAmbient.rgb * 0.25) * nightK;
        [loop] for (int k = 0; k < N; k++)
        {
            float t = t0 + (k + jit) * ds;
            float3 p = camPos.xyz + d * t;
            float alt = length(ro + d * t) - kEarthR;
            float dens = CloudDensity3D(p, alt, true);
            if (dens > 0.002)
            {
                // light march toward the sun with growing steps (cone-ish), no detail noise
                float od = 0, st = 45.0;
                float3 lp = p;
                float la = alt;
                [unroll] for (int j = 0; j < 6; j++)
                {
                    lp += L * st; la += L.y * st;
                    od += CloudDensity3D(lp, la, j < 2) * st;
                    st *= 1.85;
                }
                float sig = 0.045;
                float odL = od * sig;
                // multiple-scattering octaves (Wrenninge): energy keeps leaking deeper into the cloud
                float ms = exp(-odL) * ph0 + 0.5 * exp(-odL * 0.5) * ph1 + 0.25 * exp(-odL * 0.25) * ph2;
                float powder = 1.0 - exp(-dens * 8.0);
                float h = saturate((alt - kCloudBase) / (kCloudTop - kCloudBase));
                float3 amb = lerp(skyBot, skyTop, h) * (0.6 + 0.4 * h);
                float3 Li = sunL * ms * lerp(0.6, 1.0, powder) + amb + moonL * (ph1 * 4.0 + 0.2);
                float se = dens * sig;
                float tr = exp(-se * ds);
                S += T * Li * (1 - tr);           // energy-conserving integration (Hillaire)
                T *= tr;
                if (cloudD < 0 && T < 0.85) cloudD = t;
                if (T < 0.01) break;
            }
        }
        if (cloudD < 0 && T < 0.999) cloudD = t0 + span * 0.5;
        // aerial perspective: far clouds sink into the haze of the sky behind them
        float far = cloudD > 0 ? cloudD : t0;
        float haze = 1 - exp(-far / 38000.0);
        float3 sky = SkyColor(d);
        S = lerp(S, sky * (1 - T), haze * 0.85);
        // thin out right at the horizon where the slab gets very long
        float hor = saturate(d.y * 25.0 + 0.3);
        S *= hor; T = lerp(1, T, hor);
    }
    float cdKm = cloudD > 0 ? cloudD * 0.001 : 60.0;
    float sdKm = min(sceneD, 1e6) * 0.001;
    o.c = float4(S, T);
    o.d = float4(cdKm, sdKm, 0, 0);
    return o;
}

// tA = raw clouds, tB = distances, tC = history; dp0..dp3 = previous viewProj rows
float4 CloudResolvePS(FSOut i) : SV_Target
{
    float2 uv = i.uv;
    float2 size;
    tA.GetDimensions(size.x, size.y);
    int2 px = int2(i.pos.xy);
    float4 cur = tA.Load(int3(px, 0));
    // neighbourhood statistics (variance clipping) of the raw, jittered march
    float4 m1 = 0, m2 = 0;
    [loop] for (int k = 0; k < 9; k++)
    {
        int2 o2 = int2(k % 3, k / 3) - 1;
        float4 v = tA.Load(int3(min(max(px + o2, 0), int2(size) - 1), 0));
        m1 += v; m2 += v * v;
    }
    m1 /= 9; m2 /= 9;
    float4 sd = sqrt(max(m2 - m1 * m1, 0));
    float4 lo = m1 - sd * 1.5, hi = m1 + sd * 1.5;
    float4 res = m1 * 0.5 + cur * 0.5;     // spatially softened when there is no history
    if (lightInfo.w > 0.5)
    {
        float cdKm = tB.Load(int3(px, 0)).x;
        float3 d = ViewRay(uv);
        float3 wp = camPos.xyz + d * (cdKm * 1000.0);
        float4 pc = mul(float4(wp, 1), float4x4(dp0, dp1, dp2, dp3));
        float2 puv = pc.xy / pc.w * float2(0.5, -0.5) + 0.5;
        if (pc.w > 0 && all(puv > 0.001) && all(puv < 0.999))
        {
            float4 h = clamp(tC.SampleLevel(sClamp, puv, 0), lo, hi);
            res = lerp(cur, h, 0.9);
        }
    }
    if (IsBad4(res)) res = float4(0, 0, 0, 1);
    return float4(max(res.rgb, 0), saturate(res.a));
}

float4 CloudCompositePS(FSOut i) : SV_Target
{
    float2 uv = i.uv;
    float z = tA.SampleLevel(sPoint, uv, 0).r;
    float sdKm = min(SceneDistance(uv, z), 1e6) * 0.001;
    float2 size;
    tB.GetDimensions(size.x, size.y);
    float2 tc = uv * size - 0.5;
    float2 b = floor(tc), f = tc - b;
    float4 sum = 0; float wsum = 0;
    [unroll] for (int k = 0; k < 4; k++)
    {
        int2 o2 = int2(k & 1, k >> 1);
        int2 p = clamp(int2(b) + o2, 0, int2(size) - 1);
        float wb = (o2.x ? f.x : 1 - f.x) * (o2.y ? f.y : 1 - f.y);
        float2 dd = tC.Load(int3(p, 0)).xy;
        float ws = 1.0 / (1e-3 + abs(dd.y - sdKm) / max(sdKm, 0.05));
        float w = wb * ws + 1e-5;
        sum += tB.Load(int3(p, 0)) * w;
        wsum += w;
    }
    float4 c = sum / wsum;
    return float4(c.rgb, 1 - c.a);
}
