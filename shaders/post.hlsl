// ===================================================================== post
// Bloom chain, god rays, cinematic composite (ACES + grade) and FXAA.

// dp0: xy source texel size, z first pass (threshold) flag
float4 BloomDownPS(FSOut i) : SV_Target
{
    float2 t = dp0.xy, uv = i.uv;
    float3 a = tA.SampleLevel(sClamp, uv + t * float2(-2, -2), 0).rgb;
    float3 b = tA.SampleLevel(sClamp, uv + t * float2(0, -2), 0).rgb;
    float3 c = tA.SampleLevel(sClamp, uv + t * float2(2, -2), 0).rgb;
    float3 d = tA.SampleLevel(sClamp, uv + t * float2(-2, 0), 0).rgb;
    float3 e = tA.SampleLevel(sClamp, uv, 0).rgb;
    float3 f = tA.SampleLevel(sClamp, uv + t * float2(2, 0), 0).rgb;
    float3 g = tA.SampleLevel(sClamp, uv + t * float2(-2, 2), 0).rgb;
    float3 h = tA.SampleLevel(sClamp, uv + t * float2(0, 2), 0).rgb;
    float3 k = tA.SampleLevel(sClamp, uv + t * float2(2, 2), 0).rgb;
    float3 l = tA.SampleLevel(sClamp, uv + t * float2(-1, -1), 0).rgb;
    float3 m = tA.SampleLevel(sClamp, uv + t * float2(1, -1), 0).rgb;
    float3 n = tA.SampleLevel(sClamp, uv + t * float2(-1, 1), 0).rgb;
    float3 o = tA.SampleLevel(sClamp, uv + t * float2(1, 1), 0).rgb;
    float3 s = e * 0.125 + (a + c + g + k) * 0.03125 + (b + d + f + h) * 0.0625 + (l + m + n + o) * 0.125;
    if (dp0.z > 0.5)
    {
        s = min(s, 60.0);                     // tame fireflies
        float br = max(s.r, max(s.g, s.b));
        float knee = 0.6, thr = 1.0 * misc.x; // threshold relative to exposure
        float soft = clamp(br - thr + knee, 0, 2 * knee); soft = soft * soft / (4 * knee + 1e-4);
        s *= max(soft, br - thr) / max(br, 1e-4);
    }
    return float4(s, 1);
}

// dp0: xy source texel size, z radius scale
float4 BloomUpPS(FSOut i) : SV_Target
{
    float2 t = dp0.xy * dp0.z, uv = i.uv;
    float3 s = tA.SampleLevel(sClamp, uv, 0).rgb * 4.0;
    s += (tA.SampleLevel(sClamp, uv + float2(t.x, 0), 0).rgb + tA.SampleLevel(sClamp, uv - float2(t.x, 0), 0).rgb +
          tA.SampleLevel(sClamp, uv + float2(0, t.y), 0).rgb + tA.SampleLevel(sClamp, uv - float2(0, t.y), 0).rgb) * 2.0;
    s += tA.SampleLevel(sClamp, uv + t, 0).rgb + tA.SampleLevel(sClamp, uv - t, 0).rgb +
         tA.SampleLevel(sClamp, uv + float2(t.x, -t.y), 0).rgb + tA.SampleLevel(sClamp, uv + float2(-t.x, t.y), 0).rgb;
    return float4(s / 16.0, 1);
}

// God rays: radial blur of bright sky pixels towards the sun.
// tA = HDR scene, tB = depth. dp0: xy sun uv, z strength, w samples scale
float4 GodRaysPS(FSOut i) : SV_Target
{
    // occlusion rays: the light source is open sky near the sun, dimmed by the volumetric cloud
    // transmittance (tC alpha), so bright cloud texture never smears into streaks
    float2 uv = i.uv;
    float2 delta = (dp0.xy - uv) / 48.0;
    float sum = 0;
    float decay = 1.0, w = 0;
    float2 p = uv + delta * Hash12(i.pos.xy);
    float useClouds = dp0.w;
    [loop] for (int s = 0; s < 48; s++)
    {
        float dpt = tB.SampleLevel(sClamp, p, 0).r;
        float sky = step(0.99999, dpt);
        float T = useClouds > 0.5 ? tC.SampleLevel(sClamp, p, 0).a : 1.0;
        float r = length((p - dp0.xy) * float2(screen.x / screen.y, 1));
        float glow = pow(saturate(1 - r * 1.25), 3.0) + 2.0 * exp(-r * 40.0);
        sum += sky * T * T * glow * decay;
        w += decay;
        decay *= 0.97;
        p += delta;
    }
    return float4((sum / w * dp0.z * 6.0).xxx, 1);
}

float3 ACES(float3 x)
{
    // Narkowicz ACES filmic fit
    const float a = 2.51, b = 0.03, c = 2.43, d = 0.59, e = 0.14;
    return saturate((x * (a * x + b)) / (x * (c * x + d) + e));
}

// tA = HDR, tB = bloom, tC = god rays
// dp0: x bloom, y vignette, z grain, w letterbox (0..1)
// dp1: x saturation, y contrast, z warmth, w godray strength
// dp2: x damage, y steady-hand (sepia), z fade to black, w photo exposure offset (stops)
float4 CompositePS(FSOut i) : SV_Target
{
    float2 uv = i.uv;
    float3 hdr = tA.SampleLevel(sClamp, uv, 0).rgb;
    if (dp3.x > 0)
    {
        // contrast-limited sharpen to restore the detail the temporal resolve softens
        float2 ts; tA.GetDimensions(ts.x, ts.y); ts = 1.0 / ts;
        float3 n0 = tA.SampleLevel(sClamp, uv + float2(ts.x, 0), 0).rgb, n1 = tA.SampleLevel(sClamp, uv - float2(ts.x, 0), 0).rgb;
        float3 n2 = tA.SampleLevel(sClamp, uv + float2(0, ts.y), 0).rgb, n3 = tA.SampleLevel(sClamp, uv - float2(0, ts.y), 0).rgb;
        float3 mn = min(min(n0, n1), min(n2, n3)), mx = max(max(n0, n1), max(n2, n3));
        float3 sh = hdr + (hdr - (n0 + n1 + n2 + n3) * 0.25) * dp3.x * 2.0;
        hdr = clamp(sh, min(mn, hdr), max(mx, hdr));
    }
    float3 bloom = tB.SampleLevel(sClamp, uv, 0).rgb;
    float3 rays = tC.SampleLevel(sClamp, uv, 0).rgb;
    float3 c = hdr + bloom * dp0.x + rays * dp1.w * sunColor.rgb / max(Luma(sunColor.rgb), 0.05) * 0.25;
    c *= misc.x * exp2(dp2.w);
    // night vision (Purkinje shift): dim scenes lose colour and lean blue, lamplight stays warm
    float nightV = sunColor.w * saturate(1.0 - Luma(c) * 1.5) * (1 - Indoor(camPos.xyz));   // not under a roof full of lamps
    c = lerp(c, Luma(c) * float3(0.62, 0.86, 1.28), nightV * 0.75);
    // white balance / warmth
    c *= float3(1.0 + dp1.z * 0.06, 1.0, 1.0 - dp1.z * 0.08);
    // hue-preserving filmic: per-channel ACES skews bright oranges to yellow and washes skies out,
    // so blend it with a luminance-scaled version that keeps the chroma of sunsets and red rock
    float lin = max(Luma(c), 1e-5);
    float3 perCh = ACES(c);
    float3 byLum = c * (ACES(lin.xxx).x / lin);
    float hiMix = saturate(ACES(lin.xxx).x * 1.3 - 0.15);       // highlights still roll off to white
    c = lerp(byLum, perCh, 0.5 + 0.5 * hiMix);
    c = saturate(c);
    c = pow(max(c, 0), 1.0 / 2.2);
    // filmic S-curve around mid grey: deeper shadows, gently compressed highlights
    float3 sc = c * c * (3.0 - 2.0 * c);
    c = lerp(c, sc, saturate((dp1.y - 1.0) * 2.5));
    c = (c - 0.5) * (1.0 + (dp1.y - 1.0) * 0.4) + 0.5;
    float l = Luma(c);
    // vibrance: boosts muted colours more than already-saturated ones
    float chroma = max(c.r, max(c.g, c.b)) - min(c.r, min(c.g, c.b));
    c = lerp(l.xxx, c, dp1.x * (1.0 + 0.35 * (1.0 - saturate(chroma * 2.5))));
    // split tone: cool shadows, warm highlights (cinematic western look)
    c += lerp(float3(-0.010, 0.004, 0.012), float3(0.030, 0.012, -0.024), smoothstep(0.15, 0.8, l)) * 0.9;
    // steady hand: warm sepia, high contrast, vignette
    float sh = dp2.y;
    float3 sep = float3(l * 1.08, l * 0.92, l * 0.68);
    c = lerp(c, sep * 1.05, sh * 0.75);
    // vignette
    float2 v = uv - 0.5;
    float vig = 1 - dot(v, v) * (dp0.y + sh * 1.5);
    c *= saturate(vig);
    // damage: red pulse at the edges
    c = lerp(c, float3(0.5, 0.02, 0.0), saturate(dot(v, v) * 3.2) * dp2.x);
    // film grain
    float gr = Hash12(uv * screen.xy + frac(camPos.w * 13.7) * 1000.0) - 0.5;
    c += gr * dp0.z * (0.5 + sh);
    // letterbox (photo / cinematic)
    float bar = dp0.w * 0.12;
    if (uv.y < bar || uv.y > 1 - bar) c = 0;
    c *= 1 - dp2.z;
    c = saturate(c);
    return float4(c, Luma(c));   // luma in alpha for FXAA
}

// ------------------------------------------------------------------ temporal AA
static const float kZNear = 0.25, kZFar = 9000.0;
float ViewZ(float z) { return kZNear * kZFar / (kZFar - z * (kZFar - kZNear)); }
float3 ToYCoCg(float3 c) { return float3(dot(c, float3(0.25, 0.5, 0.25)), dot(c, float3(0.5, 0, -0.5)), dot(c, float3(-0.25, 0.5, -0.25))); }
float3 FromYCoCg(float3 c) { return float3(c.x + c.y - c.z, c.x + c.z, c.x - c.y - c.z); }
// NaN/Inf/negative guard: one bad pixel would otherwise live in the history forever and spread
float3 Sane(float3 c) { return IsBad3(c) ? 0.0 : clamp(c, 0.0, 6.0e4); }
float3 TmFwd(float3 c) { c = Sane(c); return c / (1.0 + max(c.r, max(c.g, c.b))); }       // reversible, tames HDR fireflies
float3 TmInv(float3 c) { c = clamp(c, 0.0, 0.995); return c / (1.0 - max(c.r, max(c.g, c.b))); }

// tA = scene HDR, tB = depth, tC = history (rgb, a = view depth) at OUTPUT resolution;
// dp0..dp3 = current NDC -> previous clip (zero = no history), dp4.xy = this frame's jitter in scene pixels.
// When the scene is rendered below the output size this is also the upscaler: each frame's jittered
// samples land at different sub-pixel spots, so the history rebuilds full-resolution detail.
float4 TaaPS(FSOut i) : SV_Target
{
    float2 size; tA.GetDimensions(size.x, size.y);
    float2 osize; tC.GetDimensions(osize.x, osize.y);
    int2 hi = int2(size) - 1, ohi = int2(osize) - 1;
    bool up = osize.x > size.x + 0.5 || osize.y > size.y + 0.5;
    // where this output pixel sits in the jittered scene image
    float2 ip = i.uv * size + float2(dp4.x, -dp4.y) - 0.5;
    int2 px = up ? min(max(int2(floor(ip + 0.5)), 0), hi) : int2(i.pos.xy);
    float3 m1 = 0, m2 = 0, curY = 0, curF = 0;
    float zBest = 1; int2 oBest = 0;
    float wSum = 0, wMax = 0;
    [loop] for (int k = 0; k < 9; k++)
    {
        int2 o = int2(k % 3, k / 3) - 1;
        int2 q = min(max(px + o, 0), hi);
        float3 c = ToYCoCg(TmFwd(tA.Load(int3(q, 0)).rgb));
        if (k == 4) curY = c;
        m1 += c; m2 += c * c;
        // jitter-aware reconstruction filter: each scene sample weighted by its distance (in scene
        // pixels) from this output pixel's true position, a tight Gaussian ~ Blackman-Harris
        float2 dq = float2(q) - ip;
        float w = exp(-2.9 * dot(dq, dq));
        curF += c * w; wSum += w; wMax = max(wMax, w);
        float z = tB.Load(int3(q, 0)).r;
        if (z < zBest) { zBest = z; oBest = o; }
    }
    curF /= max(wSum, 1e-4);
    float3 curB = up ? curF : curY;
    float zc = tB.Load(int3(px, 0)).r;
    float vzc = ViewZ(zc);
    m1 /= 9; m2 /= 9;
    float3 sd = sqrt(max(m2 - m1 * m1, 0));
    float4x4 M = float4x4(dp0, dp1, dp2, dp3);
    // reproject the nearest depth in the neighbourhood so edges of near objects carry their history
    float2 uvB = (float2(px + oBest) + 0.5) / size;
    float2 ndc = uvB * float2(2, -2) + float2(-1, 1);
    float4 pc = mul(float4(ndc, zBest, 1), M);
    float3 res = curB;
    if (pc.w > 1e-6)
    {
        float2 puv = pc.xy / pc.w * float2(0.5, -0.5) + 0.5;
        puv += i.uv - uvB;
        if (all(puv > 0) && all(puv < 1))
        {
            float3 h = ToYCoCg(TmFwd(tC.SampleLevel(sClamp, puv, 0).rgb));
            // disocclusion: reproject this pixel's own depth and require the history texel there to match it
            float2 ndcC = i.uv * float2(2, -2) + float2(-1, 1);
            float4 pcC = mul(float4(ndcC, zc, 1), M);
            float2 puvC = pcC.xy / pcC.w * float2(0.5, -0.5) + 0.5;
            float expect = pcC.w * vzc;
            float hz = tC.Load(int3(min(max(int2(puvC * osize), 0), ohi), 0)).a;
            if (IsBad(hz)) hz = -1;
            float expectB = pc.w * ViewZ(zBest);
            float rel = min(abs(hz - expect) / max(expect, 0.3), abs(hz - expectB) / max(expectB, 0.3));
            float ok = saturate(1.0 - (rel - 0.05) * 8.0);
            // variance clipping toward the neighbourhood mean (a little looser where the neighbourhood is
            // busy, e.g. grass, so the history is not thrown away every frame)
            float3 e = sd * 1.25 + 1e-4;
            float3 v = h - m1;
            float3 a = abs(v / e);
            float ma = max(a.x, max(a.y, a.z));
            if (ma > 1) h = m1 + v / ma;
            if (up)
            {
                // new detail comes in where a scene sample landed close to this pixel; the faster the
                // image moves the less the history is trusted (characters carry no motion vectors)
                float speed = length((puv - i.uv) * osize);
                float alpha = clamp(0.06 + 0.12 * wMax, 0.06, 0.2);
                alpha = lerp(alpha, 0.45, saturate(speed / 24.0));
                res = lerp(lerp(curF, h, ok), curF, alpha);
            }
            else res = lerp(curY, h, 0.9 * ok);
        }
    }
    return float4(Sane(TmInv(FromYCoCg(res))), vzc);
}

// ------------------------------------------------------------------ ambient occlusion
float3 WorldFromDepth(float2 uv, float z)
{
    float2 ndc = uv * float2(2, -2) + float2(-1, 1);
    float4 p = mul(float4(ndc, z, 1), invViewProj);
    return p.xyz / p.w;
}
// half res. tA = depth. dp0.x = frame index. Out: r = visibility, g = view depth
float4 AoPS(FSOut i) : SV_Target
{
    // read exact full-res texels: a half-res pixel centre sits on the boundary between two of them, and
    // point-sampling there rounds differently row to row on some GPUs, which broke the reconstructed
    // normal and striped flat ground with false occlusion
    float2 fs; tA.GetDimensions(fs.x, fs.y);
    int2 hi = int2(fs) - 1;
    int2 pc = min(int2(i.pos.xy) * 2, hi);
    float2 t = 1.0 / fs;
    float2 uv = (float2(pc) + 0.5) * t;
    float z = tA.Load(int3(pc, 0)).r;
    if (z >= 0.99999) return float4(1, kZFar, 0, 0);
    float vz = ViewZ(z);
    if (vz > 160.0) return float4(1, vz, 0, 0);
    float3 P = WorldFromDepth(uv, z);
    int2 qr = min(pc + int2(1, 0), hi), ql = max(pc - int2(1, 0), 0), qd = min(pc + int2(0, 1), hi), qu = max(pc - int2(0, 1), 0);
    float3 Pr = WorldFromDepth((float2(qr) + 0.5) * t, tA.Load(int3(qr, 0)).r);
    float3 Pl = WorldFromDepth((float2(ql) + 0.5) * t, tA.Load(int3(ql, 0)).r);
    float3 Pd = WorldFromDepth((float2(qd) + 0.5) * t, tA.Load(int3(qd, 0)).r);
    float3 Pu = WorldFromDepth((float2(qu) + 0.5) * t, tA.Load(int3(qu, 0)).r);
    float3 dx = dot(Pr - P, Pr - P) < dot(P - Pl, P - Pl) ? Pr - P : P - Pl;
    float3 dy = dot(Pd - P, Pd - P) < dot(P - Pu, P - Pu) ? Pd - P : P - Pu;
    float3 cn = cross(dy, dx);
    if (dot(cn, cn) < 1e-12) return float4(1, vz, 0, 0);
    float3 N = normalize(cn);
    float3 toCam = camPos.xyz - P;
    if (dot(N, toCam) < 0) N = -N;
    float3 T = normalize(abs(N.y) < 0.95 ? cross(float3(0, 1, 0), N) : cross(float3(1, 0, 0), N));
    float3 B = cross(N, T);
    float R = 1.4;
    float rot = frac(52.9829189 * frac(dot(i.pos.xy + dp0.x * float2(5.588, 3.913), float2(0.06711056, 0.00583715)))) * 6.2831853;
    float occ = 0;
    [loop] for (int k = 0; k < 12; k++)
    {
        float fk = (k + 0.5) / 12.0;
        float ang = k * 2.3999632 + rot;
        float ct = sqrt(1.0 - fk), st = sqrt(fk);          // cosine-weighted hemisphere
        float3 dir = (T * cos(ang) + B * sin(ang)) * st + N * ct;
        float sc = lerp(0.12, 1.0, frac(fk * 7.0 + rot * 0.159));
        float3 S = P + dir * (R * sc) + N * 0.04;
        float4 c = mul(float4(S, 1), viewProj);
        if (c.w <= 0) continue;
        float2 suv = c.xy / c.w * float2(0.5, -0.5) + 0.5;
        if (any(suv < 0) || any(suv > 1)) continue;
        float svz = ViewZ(tA.Load(int3(min(int2(suv * fs), hi), 0)).r);
        float dz = c.w - svz;
        if (dz > 0.03) occ += saturate(R * 1.5 / max(vz - svz, 1e-3));   // range check fades distant occluders
    }
    float vis = saturate(1.0 - occ / 12.0 * 1.3);
    vis = pow(vis, 1.5);
    vis = lerp(vis, 1.0, saturate((vz - 90.0) / 70.0));
    return float4(vis, vz, 0, 0);
}
// full res, premultiplied over the lit scene. tA = depth, tB = AO. dp0.x strength
float4 AoApplyPS(FSOut i) : SV_Target
{
    float2 uv = i.uv;
    float z = tA.SampleLevel(sPoint, uv, 0).r;
    if (z >= 0.99999) return 0;
    float vz = ViewZ(z);
    float2 size; tB.GetDimensions(size.x, size.y);
    float2 tc = uv * size - 0.5;
    int2 b = int2(floor(tc));
    float sum = 0, ws = 0;
    [loop] for (int k = 0; k < 16; k++)
    {
        int2 o = int2(k & 3, k >> 2) - 1;
        int2 q = min(max(b + o, 0), int2(size) - 1);
        float2 a = tB.Load(int3(q, 0)).rg;
        float2 dd = float2(q) + 0.5 - (tc + 0.5);
        float w = exp(-dot(dd, dd) * 0.5) / (1e-3 + abs(a.g - vz) / max(vz, 0.1));
        sum += a.r * w; ws += w;
    }
    float vis = sum / max(ws, 1e-5);
    return float4(0, 0, 0, (1 - vis) * dp0.x);
}

// FXAA 3.11-style (quality preset ~12). tA = LDR with luma in alpha. dp0.xy texel.
float4 FxaaPS(FSOut i) : SV_Target
{
    float2 uv = i.uv, t = dp0.xy;
    float4 cM = tA.SampleLevel(sClamp, uv, 0);
    float lM = cM.a;
    float lN = tA.SampleLevel(sClamp, uv + float2(0, -t.y), 0).a;
    float lS = tA.SampleLevel(sClamp, uv + float2(0, t.y), 0).a;
    float lE = tA.SampleLevel(sClamp, uv + float2(t.x, 0), 0).a;
    float lW = tA.SampleLevel(sClamp, uv + float2(-t.x, 0), 0).a;
    float mx = max(lM, max(max(lN, lS), max(lE, lW)));
    float mn = min(lM, min(min(lN, lS), min(lE, lW)));
    float range = mx - mn;
    if (range < max(0.0312, mx * 0.125)) return float4(cM.rgb, 1);
    float lNW = tA.SampleLevel(sClamp, uv + float2(-t.x, -t.y), 0).a;
    float lNE = tA.SampleLevel(sClamp, uv + float2(t.x, -t.y), 0).a;
    float lSW = tA.SampleLevel(sClamp, uv + float2(-t.x, t.y), 0).a;
    float lSE = tA.SampleLevel(sClamp, uv + float2(t.x, t.y), 0).a;
    float edgeH = abs(lNW + lNE - 2 * lN) + 2 * abs(lW + lE - 2 * lM) + abs(lSW + lSE - 2 * lS);
    float edgeV = abs(lNW + lSW - 2 * lW) + 2 * abs(lN + lS - 2 * lM) + abs(lNE + lSE - 2 * lE);
    bool horz = edgeH >= edgeV;
    float l1 = horz ? lN : lW, l2 = horz ? lS : lE;
    float g1 = abs(l1 - lM), g2 = abs(l2 - lM);
    float step_ = horz ? t.y : t.x;
    float lAvg;
    if (g1 >= g2) { step_ = -step_; lAvg = 0.5 * (l1 + lM); } else lAvg = 0.5 * (l2 + lM);
    float gScaled = 0.25 * max(g1, g2);
    float2 cur = uv;
    if (horz) cur.y += step_ * 0.5; else cur.x += step_ * 0.5;
    float2 off = horz ? float2(t.x, 0) : float2(0, t.y);
    float2 p1 = cur - off, p2 = cur + off;
    float e1 = tA.SampleLevel(sClamp, p1, 0).a - lAvg, e2 = tA.SampleLevel(sClamp, p2, 0).a - lAvg;
    bool d1 = abs(e1) >= gScaled, d2 = abs(e2) >= gScaled;
    const float Q[8] = { 1.0, 1.5, 2.0, 2.0, 2.0, 4.0, 8.0, 8.0 };
    [loop] for (int k = 0; k < 8 && !(d1 && d2); k++)
    {
        if (!d1) { p1 -= off * Q[k]; e1 = tA.SampleLevel(sClamp, p1, 0).a - lAvg; d1 = abs(e1) >= gScaled; }
        if (!d2) { p2 += off * Q[k]; e2 = tA.SampleLevel(sClamp, p2, 0).a - lAvg; d2 = abs(e2) >= gScaled; }
    }
    float dist1 = horz ? uv.x - p1.x : uv.y - p1.y;
    float dist2 = horz ? p2.x - uv.x : p2.y - uv.y;
    bool dir1 = dist1 < dist2;
    float dmin = min(dist1, dist2), len = dist1 + dist2;
    bool centerSmaller = lM < lAvg;
    bool correct = ((dir1 ? e1 : e2) < 0.0) != centerSmaller;
    float pixOff = correct ? (-dmin / len + 0.5) : 0.0;
    float lA = (2 * (lN + lS + lE + lW) + lNW + lNE + lSW + lSE) / 12.0;
    float sub = saturate(abs(lA - lM) / range);
    sub = (-2 * sub + 3) * sub * sub;
    pixOff = max(pixOff, sub * sub * 0.75);
    float2 fuv = uv;
    if (horz) fuv.y += pixOff * step_; else fuv.x += pixOff * step_;
    return float4(tA.SampleLevel(sClamp, fuv, 0).rgb, 1);
}

// Plain textured copy (used for upscaling / debug). tA, dp0.xy uv scale
float4 CopyPS(FSOut i) : SV_Target { return tA.SampleLevel(sClamp, i.uv, 0); }
