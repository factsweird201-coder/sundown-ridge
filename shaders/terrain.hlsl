// ===================================================================== terrain
// Quadtree patches (one shared 33x33 grid + skirts) displaced by the height
// texture. All surface detail is computed per pixel from the height field,
// the biome map and procedural noise.

struct VIn { float3 pos : POSITION; float3 nrm : NORMAL; float4 col : COLOR; };
struct VOut
{
    float4 pos : SV_Position;
    float3 wpos : TEXCOORD0;
    float  skirt : TEXCOORD1;
};

float3 PatchWorld(VIn v, float4 p, out float skirt)
{
    float2 xz = p.xy + v.pos.xz * p.z;
    float h = TerrainHeight(xz);
    skirt = v.pos.y;
    h -= v.pos.y * (2.0 + p.z * 0.02);
    return float3(xz.x, h, xz.y);
}

VOut TerrainVS(VIn v, float4 patch : PATCH)
{
    VOut o;
    float sk;
    o.wpos = PatchWorld(v, patch, sk);
    o.skirt = sk;
    o.pos = mul(float4(o.wpos, 1), viewProj);
    return o;
}

float4 TerrainShadowVS(VIn v, float4 patch : PATCH) : SV_Position
{
    float sk;
    float3 w = PatchWorld(v, patch, sk);
    float4x4 m = float4x4(dp0, dp1, dp2, dp3);
    return mul(float4(w, 1), m);
}

float3 DetailNormalPlane(float2 xz, float3 N, float3 T, float3 B, float dist, float rockiness)
{
    // perturb with multi-scale noise gradients (fade out with distance)
    float e = 0.02;
    float2 uv1 = xz / 37.0, uv2 = xz / 6.3, uv3 = xz / 1.7;
    float a1 = NoiseP(uv1), b1 = NoiseP(uv1 + float2(e, 0)), c1 = NoiseP(uv1 + float2(0, e));
    float a2 = NoiseGP(uv2), b2 = NoiseGP(uv2 + float2(e, 0)), c2 = NoiseGP(uv2 + float2(0, e));
    float2 g = float2(b1 - a1, c1 - a1) * (0.8 + rockiness * 1.5) + float2(b2 - a2, c2 - a2) * (0.35 + rockiness) * saturate(1 - dist / 220.0);
    float a3 = NoiseP(uv3), b3 = NoiseP(uv3 + float2(e, 0)), c3 = NoiseP(uv3 + float2(0, e));
    g += float2(b3 - a3, c3 - a3) * 0.25 * saturate(1 - dist / 60.0);
    return normalize(N - (T * g.x + B * g.y) * 2.2 * saturate(1.2 - dist / 2500.0));
}
// cliffs take their bumps in the plane of the face: noise looked up in x/z alone is constant down a
// vertical wall and smeared every cliff into long vertical streaks
float3 DetailNormal(float3 P, float3 N, float dist, float rockiness)
{
    float steep = saturate((1 - N.y) * 2.4 - 0.5);
    float3 res = 0;
    if (steep < 0.99)
    {
        float3 T = normalize(float3(1, 0, 0) - N * N.x), B = normalize(cross(T, N));
        res += DetailNormalPlane(P.xz, N, T, B, dist, rockiness) * (1 - steep);
    }
    if (steep > 0.01)
    {
        float2 hz = normalize(N.xz + float2(1e-4, 0));
        float3 T = float3(-hz.y, 0, hz.x);                 // along the face, level
        float3 B = normalize(cross(N, T));                 // up the face
        float2 fuv = float2(dot(P.xz, float2(-hz.y, hz.x)), P.y * 1.3);
        res += DetailNormalPlane(fuv, N, T, B, dist, rockiness) * steep;
    }
    return normalize(res);
}

// Curvature of the height field (m): > 0 in gullies and hollows, < 0 on ridges and spurs.
float TerrainCurv(float2 xz, float y, float r)
{
    float h = TerrainHeight(xz + float2(r, 0)) + TerrainHeight(xz - float2(r, 0)) + TerrainHeight(xz + float2(0, r)) + TerrainHeight(xz - float2(0, r));
    return h * 0.25 - y;
}

static float gCurv = 0;   // set by TerrainPS before TerrainAlbedo

// snow holds on ledges, benches and gentle couloirs; steep faces stay bare dark rock with only ragged
// streaks of snow caught in their gullies. The edge where snow gives way to rock is broken up by a
// noise in the plane of the face, so the line is wind-scoured and ragged instead of blobby.
float SnowCover(float3 P, float slope, float n1)
{
    float snowLine = SnowLineAt(P) + n1 * 90.0;
    float alt = P.y - snowLine;
    float above = saturate(alt / 70.0);
    float br = NoiseP(float2(P.x + P.z, P.y * 1.6) / 9.0) * 0.6 + NoiseGP(P.xz / 23.0) * 0.4;
    // the steepest slope snow can lie on: a little steeper high up where it is colder and stickier
    float limit = 0.30 + min(max(alt, 0.0) / 1600.0, 0.10) + (br - 0.5) * 0.22;
    float hold = saturate((limit - slope) * 8.0);
    float couloir = saturate(gCurv * 0.16 - 0.25) * saturate((0.62 - slope) * 4.0) * saturate((alt + 60.0) / 120.0);
    float spur = saturate(-gCurv * 0.25);
    return saturate(above * hold + couloir * saturate(br * 1.6 - 0.2)) * (1.0 - spur * 0.85);
}

float3 TerrainAlbedo(float3 P, float3 N, float4 bio, float dist, out float rockW, out float spec)
{
    float slope = 1 - N.y;
    float n1 = FbmTexP(P.xz / 90.0), n2 = NoiseP(P.xz / 13.0), n3 = NoiseGP(P.xz / 3.1);
    float desert = bio.r, forest = bio.g, meadow = bio.b, road = bio.a;
    float water = worldInfo.z;

    // --- base ground colours
    float3 prairie = lerp(float3(0.37, 0.31, 0.16), float3(0.26, 0.28, 0.13), n1);           // golden dry grass
    float3 lush = lerp(float3(0.12, 0.17, 0.075), float3(0.19, 0.22, 0.10), n2);             // green meadow
    float3 grass = lerp(prairie, lush, saturate(meadow * 1.2));
    // macro variation: sun-cured gold drifts and darker damp swales across the meadows, so open
    // slopes read as natural grassland instead of a flat lawn
    float macro = FbmTexP(P.xz / 260.0 + 3.7), macro2 = FbmTexP(P.xz / 75.0 + 9.1);
    grass = lerp(grass, prairie * float3(1.12, 1.0, 0.82), saturate(macro * 1.8 - 0.75) * 0.7);
    grass *= 0.82 + 0.3 * macro2;
    // mid-scale clumping (replaces the tiled scan detail in the middle distance)
    float clump = FbmTexP(P.xz / 21.0 + 1.3);
    grass *= 0.86 + 0.28 * clump;
    grass = lerp(grass, grass * float3(1.1, 1.0, 0.78), saturate(clump * 2.0 - 1.1));
    float3 floorF = lerp(float3(0.13, 0.12, 0.07), float3(0.20, 0.16, 0.09), n2);            // needles / forest floor
    grass = lerp(grass, floorF, saturate(forest * 1.3 - 0.2));
    float3 sand = lerp(float3(0.62, 0.42, 0.27), float3(0.70, 0.52, 0.34), n2);              // desert sand
    float3 ground = lerp(grass, sand, saturate(desert * 1.4 - 0.15));
    ground *= 0.85 + 0.3 * n3;

    // --- rock (layered sandstone in the badlands, granite elsewhere)
    // cliff faces: sample noise in a vertical plane so it doesn't smear into streaks
    float2 vuv = float2(P.x + P.z, P.y * 1.4);
    float vn1 = FbmTexP(vuv / 70.0), vn2 = NoiseP(vuv / 9.0);
    float steep = saturate(slope * 2.2 - 0.4);
    float rn1 = lerp(n1, vn1, steep), rn2 = lerp(n2, vn2, steep);
    // irregular sedimentary bands: a 1D noise lookup along height (warped by the cliff noise), so beds
    // vary in thickness instead of repeating like a sine; it fades to its mean before it can alias
    float bandU = P.y / 23.0 + rn1 * 0.9;
    // sample the 1D band lookup at the mip matching its screen-space rate: sampling mip 0 aliased
    // into fine horizontal contour lines across every slope
    float2 nsz; tNoise.GetDimensions(nsz.x, nsz.y);
    float fwB = fwidth(bandU) * nsz.x;
    float lod1 = log2(max(fwB * 0.25, 1e-4)) + 0.5, lod2 = log2(max(fwB * 1.1, 1e-4)) + 0.5;
    float baa = saturate(1 - fwidth(bandU) * 3.0);
    float strata = lerp(0.5, tNoise.SampleLevel(sWrap, float2(bandU * 0.25, 0.37), max(lod1, 0)).r, baa);
    float strata2 = lerp(0.5, tNoise.SampleLevel(sWrap, float2(bandU * 1.1, 0.71), max(lod2, 0)).g, baa);
    float3 redRock = lerp(float3(0.52, 0.25, 0.13), float3(0.72, 0.42, 0.24), saturate(strata * 1.6 - 0.3)) * (0.88 + 0.18 * strata2);
    // granite: large-scale tone shifts (lichen-dark to pale feldspar), darker in eroded gullies,
    // pale on weathered ridges and spurs
    float tone = FbmTexP(P.xz / 380.0);
    float3 greyRock = lerp(float3(0.17, 0.16, 0.15), float3(0.40, 0.37, 0.33), saturate(rn2 * 0.7 + tone * 0.6 - 0.1));
    greyRock = lerp(greyRock, greyRock * float3(1.08, 0.98, 0.86), saturate(tone * 2.0 - 1.0));   // iron staining
    greyRock *= saturate(1.0 - gCurv * 0.10) * (1.0 + saturate(-gCurv * 0.08)) * (0.92 + 0.12 * strata2);
    // high-country granite is dark and wet with melt, so bare faces stand out against the snow
    float alpine = saturate((P.y - SnowLineAt(P) + 40.0) / 160.0);
    greyRock *= lerp(1.0, 0.62, alpine);
    // fissures, slabs and lichen-dark seams on the face: structure that still reads at range, where the
    // scan detail and detail normals have faded and a smooth face looked like moulded plastic
    float fis = NoiseP(vuv / 13.0) * 0.55 + NoiseGP(vuv / 4.3) * 0.3 + NoiseP(vuv / 41.0) * 0.15;
    greyRock *= lerp(1.0, 0.45 + 0.85 * fis, saturate(alpine + 0.35) * steep);
    greyRock = lerp(greyRock, Luma(greyRock).xxx * float3(0.94, 0.98, 1.05), alpine * 0.65);   // cold, blue-grey stone
    float3 rock = lerp(greyRock, redRock, saturate(desert * 1.6 - 0.2));
    rockW = saturate((slope - 0.28 + (rn2 - 0.5) * 0.18) * 7.0);
    float3 c = lerp(ground, rock, rockW);

    // --- snow on high ground, clinging less to steep faces
    float snow = SnowCover(P, slope, n1);
    // old wind-packed snow varies: brighter fresh drifts, greyer crust, cooler in hollows
    float drift = FbmTexP(P.xz / 40.0 + 5.3);
    float3 snowC = float3(0.80, 0.83, 0.88) * (0.90 + 0.14 * drift);
    snowC = lerp(snowC, snowC * float3(0.90, 0.95, 1.04), saturate(gCurv * 0.08));
    c = lerp(c, snowC, snow);

    // --- wet banks and lake bed
    float shore = saturate(1 - (P.y - water) / 2.5);
    c = lerp(c, c * float3(0.55, 0.52, 0.48), shore * 0.8);
    float under = saturate((water - P.y) / 3.0);
    c = lerp(c, float3(0.20, 0.18, 0.13), under * 0.7);

    // --- dirt roads with wheel ruts
    float rx = n3 * 30.0, raa = saturate(1 - fwidth(rx) / 2.5);
    float ruts = 1 - 0.18 * lerp(0.32, saturate(sin(rx)), raa * raa);
    float3 roadC = lerp(float3(0.42, 0.33, 0.22), float3(0.50, 0.40, 0.27), n2) * ruts;
    c = lerp(c, roadC, saturate(road * 1.5) * (1 - rockW * 0.7) * (1 - snow));

    // --- distant forests read as darker canopy
    c = lerp(c, float3(0.07, 0.11, 0.05) * (0.8 + 0.4 * n1), saturate(forest - 0.25) * saturate((dist - 500.0) / 900.0) * (1 - snow) * (1 - rockW * 0.5) * 0.85);

    spec = snow * 0.14 + shore * 0.3;
    return c;
}

// ---- photoscanned layers (tMatA/tMatB layers 7..15, see tools/convert_textures.py)
// Each layer is sampled as a detail ratio against its own average colour and multiplied onto the
// procedural biome colour, so the macro palette (golden prairie, red badlands) stays art-directed
// while the micro surface is real soil, stones, needles and rock.
struct TLayer { float3 alb; float2 n; float rough; float ao; };
static const float3 kLayerAvg[9] = {
    float3(0.451, 0.387, 0.188),   // 7  aerial_grass_rock
    float3(0.530, 0.488, 0.423),   // 8  dry_ground_01
    float3(0.251, 0.226, 0.213),   // 9  aerial_mud_1
    float3(0.499, 0.336, 0.204),   // 10 cliff_side
    float3(0.320, 0.310, 0.124),   // 11 rocky_terrain_02
    float3(0.400, 0.249, 0.184),   // 12 red_laterite_soil_stones
    float3(0.649, 0.649, 0.657),   // 13 snow_02
    float3(0.578, 0.441, 0.308),   // 14 gravelly_sand
    float3(0.530, 0.397, 0.267)};  // 15 forest_leaves_04
float3 LayerAvgLin(int layer)
{
    float3 a = 0.5;
    [unroll] for (int k = 0; k < 9; k++) if (layer == k + 7) a = kLayerAvg[k];
    return pow(a, 2.2);
}
TLayer SampleLayer(int layer, float2 uv, float2 gx, float2 gy)
{
    TLayer t;
    // explicit LOD (array SampleGrad is not accepted by this compiler); slight anisotropy bias
    // explicit LOD has no anisotropic filtering, so it must follow the long axis of the footprint:
    // the old geometric-mean LOD under-filtered foreshortened slopes into horizontal moire stripes
    float3 tdim; tMatA.GetDimensions(tdim.x, tdim.y, tdim.z);
    float2 dx = gx * tdim.x, dy = gy * tdim.y;
    float lmax = max(dot(dx, dx), dot(dy, dy)), lmin = min(dot(dx, dx), dot(dy, dy));
    float lod = 0.5 * log2(max(max(lmax * 0.45, lmin), 1e-8));
    float4 a = tMatA.SampleLevel(sWrap, float3(uv, layer), lod);
    float4 b = tMatB.SampleLevel(sWrap, float3(uv, layer), lod);
    t.alb = a.rgb / LayerAvgLin(layer);
    t.n = b.xy * 2 - 1;
    t.rough = b.z;
    t.ao = a.a;
    return t;
}
void AddLayer(inout TLayer acc, TLayer t, float w)
{
    acc.alb += t.alb * w; acc.n += t.n * w; acc.rough += t.rough * w; acc.ao += t.ao * w;
}
// two tiling scales cross-faded with distance hide repetition up close and far away
TLayer GroundLayer(int layer, float2 xz, float tile, float dist)
{
    float2 uv = xz / tile;
    float2 gx = ddx(uv), gy = ddy(uv);
    float far = saturate((dist - 60.0) / 140.0);
    TLayer r = (TLayer)0;
    if (far < 0.999) AddLayer(r, SampleLayer(layer, uv, gx, gy), 1 - far);
    if (far > 0.001)
    {
        float2 uv2 = uv * 0.23 + 0.37;
        AddLayer(r, SampleLayer(layer, uv2, gx * 0.23, gy * 0.23), far);
    }
    return r;
}
// triplanar for cliffs: X and Z projections plus a top projection
TLayer RockLayer(int layer, float3 P, float3 N, float tile, out float3 nW)
{
    float3 bw = pow(abs(N), 4.0); bw /= dot(bw, 1);
    // the scan's horizontal bedding repeats every tile in height, which lined up into contour stripes
    // across whole mountainsides: warp the vertical coordinate with low-frequency noise and shear it
    // per region so neighbouring faces never share the same phase
    float warp = (FbmTexP(P.xz / 61.0) - 0.5) * tile * 2.6 + (NoiseP(P.xz / 17.0) - 0.5) * tile * 0.8;
    float shear = (NoiseGP(P.xz / 140.0) - 0.5) * 0.9;
    float py = P.y + warp;
    float2 ux = float2(P.z, py + P.z * shear) / tile, uy = P.xz / tile, uz = float2(P.x, py + P.x * shear) / tile;
    TLayer r = (TLayer)0;
    nW = 0;
    if (bw.x > 0.02) { TLayer t = SampleLayer(layer, ux, ddx(ux), ddy(ux)); AddLayer(r, t, bw.x);
                       nW += float3(0, -t.n.y, t.n.x * sign(N.x)) * bw.x; }
    if (bw.y > 0.02) { TLayer t = SampleLayer(layer, uy, ddx(uy), ddy(uy)); AddLayer(r, t, bw.y);
                       nW += float3(t.n.x, 0, -t.n.y) * bw.y; }
    if (bw.z > 0.02) { TLayer t = SampleLayer(layer, uz, ddx(uz), ddy(uz)); AddLayer(r, t, bw.z);
                       nW += float3(-t.n.x * sign(N.z), -t.n.y, 0) * bw.z; }
    return r;
}

float4 TerrainPS(VOut i) : SV_Target
{
    float3 P = i.wpos;
    if (misc.w > 0.5 && P.y < worldInfo.z - 0.2) discard;   // planar reflection clip
    float dist = length(P - camPos.xyz);
    float texel = worldInfo.w;
    float3 Ng = TerrainNormal(P.xz, texel);
    float4 bio = BiomeAt(P.xz);
    // compare against the heightfield itself: P.y is interpolated across coarse distant triangles,
    // and that error traced the mesh rows as stripes
    float hTrue = TerrainHeight(P.xz);
    gCurv = TerrainCurv(P.xz, hTrue, 6.0) + TerrainCurv(P.xz, hTrue, 18.0) * 0.5;
    float rockW, spec;
    float3 albedo = TerrainAlbedo(P, Ng, bio, dist, rockW, spec);
    float3 N = DetailNormal(P, Ng, dist, rockW);
    float texAO = 1, specPow = 24.0;
    if (lightInfo.y > 0.5 && dist < 2600.0)
    {
        float slope = 1 - Ng.y;
        float n2 = NoiseP(P.xz / 13.0), n1 = FbmTexP(P.xz / 90.0);
        float desert = saturate(bio.r * 1.4 - 0.15), forest = saturate(bio.g * 1.3 - 0.2), road = saturate(bio.a * 1.5);
        float water = worldInfo.z;
        float shore = saturate(1 - (P.y - water) / 2.5);
        float snow = SnowCover(P, slope, n1);
        // ground weights
        float wGrass = (1 - desert) * (1 - forest);
        float dryPatch = smoothstep(0.55, 0.75, n2 + n1 * 0.3) * (1 - bio.b);
        float wDry = wGrass * dryPatch * 0.8;
        wGrass -= wDry;
        float wForest = forest * (1 - desert);
        float sandMix = smoothstep(0.4, 0.7, n2);
        float wDesert = desert * (1 - sandMix * 0.6);
        float wSand = desert * sandMix * 0.6;
        float wMud = shore;
        float wScree = saturate((slope - 0.16) * 8.0) * (1 - rockW);
        TLayer g = (TLayer)0;
        float gsum = 0;
        float wRoad = road * (1 - rockW * 0.7) * (1 - snow);
        // normalised blend of the ground layers (each skipped when it does not contribute)
        float ws[7] = {wGrass, wDry, wForest, wDesert, wSand + wRoad, wMud, wScree};
        int   ls[7] = {7, 8, 15, 12, 14, 9, 11};
        float tl[7] = {4.5, 5.0, 3.2, 5.0, 3.5, 4.0, 6.0};
        [loop] for (int k = 0; k < 7; k++)
        {
            float w = saturate(ws[k]);
            if (w > 0.02) { AddLayer(g, GroundLayer(ls[k], P.xz, tl[k], dist), w); gsum += w; }
        }
        g.alb /= max(gsum, 1e-3); g.n /= max(gsum, 1e-3); g.rough /= max(gsum, 1e-3); g.ao /= max(gsum, 1e-3);
        if (gsum < 0.02) { g.alb = 1; g.n = 0; g.rough = 0.9; g.ao = 1; }
        float3 nGround = float3(g.n.x, 0, -g.n.y);
        // cliffs
        if (rockW > 0.02)
        {
            float3 nR;
            TLayer r = RockLayer(10, P, Ng, 9.0, nR);
            // height-aware blend: rock pokes through the soil along its own bright, raised areas
            float hR = Luma(r.alb) * r.ao, hG = Luma(g.alb) * g.ao;
            float rw = saturate((rockW - 0.5) * 2.0 + (hR - hG) * 0.6 + 0.5);
            rw = smoothstep(0.0, 1.0, rw);
            r.alb = lerp(1.0, r.alb, 0.75);   // the scan's bedding is strong: keep it as a texture, not stripes
            g.alb = lerp(g.alb, r.alb, rw); g.rough = lerp(g.rough, r.rough, rw); g.ao = lerp(g.ao, r.ao, rw);
            nGround = lerp(nGround, nR, rw);
        }
        if (snow > 0.02)
        {
            TLayer sn = GroundLayer(13, P.xz, 3.0, dist);
            g.alb = lerp(g.alb, sn.alb, snow); g.rough = lerp(g.rough, sn.rough, snow); g.ao = lerp(g.ao, 1, snow);
            nGround = lerp(nGround, float3(sn.n.x, 0, -sn.n.y), snow);
        }
        // detail fades into the procedural colour far away (it averages to 1 anyway)
        float fade = saturate(1.0 - (dist - 1400.0) / 1200.0);
        // the tiling scan repeats visibly across distant slopes: its contrast falls off with distance
        // on soil (rock keeps its texture, it reads as structure rather than a grid)
        float tileFade = lerp(lerp(1.0, 0.12, saturate((dist - 35.0) / 240.0)), 1.0, rockW);
        float3 gr = clamp(g.alb, 0.0, 3.0);
        // soil scans carry their own hue (lilac grit, blue-grey pebbles) that read as purple blotches on the
        // golden ground: keep their light and shade but mostly drop their colour; rock and snow keep theirs
        float alpineR = saturate((P.y - SnowLineAt(P) + 40.0) / 160.0) * rockW * (1 - desert);
        gr = lerp(Luma(gr).xxx, gr, lerp(0.3, 1.0, saturate(max(rockW, snow) * 1.5)) * (1 - alpineR * 0.75));
        float3 ratio = lerp(1.0, gr, fade * tileFade);
        // keep the rock and snow scans' own colours, tint the soil toward the biome palette
        albedo *= ratio;
        texAO = lerp(1.0, lerp(1.0, g.ao, 0.8), fade);
        float nStr = saturate(1.0 - dist / 260.0) * 1.3;
        N = normalize(N + nGround * nStr);
        float rough = lerp(0.9, g.rough, fade);
        specPow = lerp(8.0, 64.0, saturate(1.0 - rough));
        spec = max(spec, (1.0 - rough) * 0.25);
    }
    // cheap cavity AO from the height field
    float hAvg = (TerrainHeight(P.xz + float2(12, 0)) + TerrainHeight(P.xz - float2(12, 0)) + TerrainHeight(P.xz + float2(0, 12)) + TerrainHeight(P.xz - float2(0, 12))) * 0.25;
    float ao = saturate(1 - (hAvg - hTrue) * 0.035) * 0.75 + 0.25;
    ao *= saturate(1.0 - gCurv * 0.045 * rockW) * 0.85 + 0.15;   // deep shade in eroded channels
    ao *= 1 - bio.g * 0.25;   // forest canopy occlusion
    ao *= texAO;
    float shadow = misc.w > 0.5 ? 1.0 : SunShadow(P, Ng);
    float3 c = ShadeSurface(albedo, N, P, shadow, ao, specPow, spec, 0.1);
    c = ApplyFog(c, P);
    return float4(c, 1);
}
