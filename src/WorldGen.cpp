// World generation: town, camps, homesteads, vistas, vegetation, map.
#include "World.h"
#include "Interiors.h"
#include "Renderer.h"

void World::Generate(u32 s, const std::function<void(float, const char*)>& progress) {
    seed = s;
    Rng rng(seed);
    progress(0.05f, "Raising the mountains");
    GenerateHeight(rng);

    // Town: on the prairie south of the river, on reasonably flat ground.
    progress(0.35f, "Founding Harlow's Rest");
    townCenter = Vec3(-160, 0, 90);
    townYaw = 0.12f;
    float th = Height(townCenter.x, townCenter.z);
    th = std::max(th, kWaterLevel + 6);
    townCenter.y = th;
    FlattenArea(townCenter, 150, 90, th);
    towns.clear();
    {
        Town T; T.name = "Harlow's Rest"; T.store = "Harlow's General Store"; T.saloon = "The Lucky Spur Saloon"; T.hotel = "Grand Frontier Hotel";
        T.center = townCenter; T.yaw = townYaw; T.radius = 175; T.halfLen = 130; T.theme = 0;
        towns.push_back(T);
    }
    ChooseTownSites();

    progress(0.45f, "Cutting the wagon roads");
    CarveRiverAndRoads(rng);
    FlattenArea(townCenter, 140, 40, th);
    for (size_t t = 1; t < towns.size(); t++) FlattenArea(towns[t].center, 92, 30, towns[t].center.y);

    progress(0.6f, "Painting the land");
    ComputeBiomes();

    progress(0.7f, "Building the town");
    props.clear(); places.clear();
    curTown = 0;
    PlaceTown(rng);
    for (size_t t = 1; t < towns.size(); t++) { curTown = (int)t; PlaceSmallTown(rng, (int)t); }
    curTown = -1;
    PlacePlaces(rng);
    PlaceHighRoad(rng);
    progress(0.8f, "Planting forests");
    PlaceVegetation(rng);
    IndexProps();
    progress(0.92f, "Drawing the map");
    BuildMap();
    LOG("World: %zu props, %zu places, %zu road segments", props.size(), places.size(), roads.size());
}

static float FaceYaw(Vec2 f) { return atan2f(-f.x, -f.y); }

// grass must not grow through floors: mark the footprint as bare ground in the biome map
void World::ClearGround(const Vec3& p, float yaw, float hw, float hd) {
    float c = cosf(yaw), sn = sinf(yaw), cell = kWorldSize / kBiomeRes;
    float r = sqrtf(hw * hw + hd * hd) + cell;
    for (float z = p.z - r; z <= p.z + r; z += cell * 0.5f)
        for (float x = p.x - r; x <= p.x + r; x += cell * 0.5f) {
            float dx = x - p.x, dz = z - p.z, lx = dx * c - dz * sn, lz = dx * sn + dz * c;
            if (fabsf(lx) > hw || fabsf(lz) > hd) continue;
            int bx = (int)((x + kWorldSize * 0.5f) / cell), bz = (int)((z + kWorldSize * 0.5f) / cell);
            if (bx < 0 || bz < 0 || bx >= kBiomeRes || bz >= kBiomeRes) continue;
            biome[(size_t)bz * kBiomeRes + bx] |= 0xFFu << 24;
        }
}

// The building mesh draws the hollow shell; collision comes from the walls and the furniture.
void World::AddWalkIn(Prop pr, int type, float w, float d, float h) {
    pr.box = Vec2(0, 0); pr.collide = 0;
    AddProp(pr);
    const Vec3 p = pr.pos;
    Interior in; in.pos = p; in.yaw = pr.yaw; in.w = w; in.d = d; in.h = h; in.type = type;
    in.s = GetInteriorShape(type, w, d, h);
    in.fz = in.s.frontOuter; in.ceil = in.s.ceil;
    in.prop = (int)props.size() - 1;
    in.town = curTown;
    interiors.push_back(in);
    const InteriorShape& S = in.s;
    const InteriorLayout L = GetInteriorLayout(type, w, d, h);
    float c = cosf(pr.yaw), sn = sinf(pr.yaw);
    auto collider = [&](float lx, float lz, float yawL, float hx, float hz, float height) {
        Prop q; q.mesh = -1; q.kind = PK_BUILDING; q.yaw = pr.yaw + yawL; q.box = Vec2(hx, hz); q.height = height; q.bound = std::max(hx, hz);
        q.pos = Vec3(p.x + lx * c + lz * sn, p.y, p.z - lx * sn + lz * c); q.drawDist = 0;
        AddProp(q);
    };
    auto rect = [&](float x0, float z0, float x1, float z1, float height) { collider((x0 + x1) * 0.5f, (z0 + z1) * 0.5f, 0, (x1 - x0) * 0.5f, (z1 - z0) * 0.5f, height); };
    const float t = S.wallT, out = type == INT_CABIN ? 0.17f : 0.0f;   // log ends stand proud of the wall line
    const float fi = -d * 0.5f + t, hw = w * 0.5f + out, hd = d * 0.5f + out;
    rect(-hw, d * 0.5f - t, hw, hd, h + 2);
    rect(-hw, -hd, -w * 0.5f + t, hd, h + 2);
    rect(w * 0.5f - t, -hd, hw, hd, h + 2);
    const bool falseFront = type <= INT_BANK;   // its facade slab stands 0.2 in front of the wall
    float z0 = falseFront ? S.frontOuter : -hd, x0 = falseFront ? -w * 0.5f - 0.1f : -hw;
    rect(x0, z0, -S.doorHalf, fi, h + 4);
    rect(S.doorHalf, z0, -x0, fi, h + 4);
    if (type == INT_CHURCH) {   // the bell tower either side of the passage
        rect(-1.8f, -11.0f, -S.doorHalf, -7.4f, h + 2);
        rect(S.doorHalf, -11.0f, 1.8f, -7.4f, h + 2);
    }
    for (const Furn& f : L.furn)
        if (FurnSolid(f.k)) collider(f.x, f.z, f.yaw, f.sx + 0.04f, f.sz + 0.04f, S.floor + std::min(f.h, 2.6f));
    ClearGround(p, pr.yaw, w * 0.5f + 4.0f, d * 0.5f + 4.0f + (type == INT_CHURCH ? 2.0f : 0.0f));
}

// Open-fronted stable: only the posts, the back wall and the hay bales block you.
void World::AddOpenShed(const Prop& pr0) {
    Prop pr = pr0; pr.box = Vec2(0, 0); pr.collide = 0;
    AddProp(pr);
    float c = cosf(pr.yaw), sn = sinf(pr.yaw);
    auto collider = [&](float lx, float lz, float hx, float hz, float height) {
        Prop q; q.mesh = -1; q.kind = PK_BUILDING; q.yaw = pr.yaw; q.box = Vec2(hx, hz); q.height = height; q.bound = std::max(hx, hz);
        q.pos = Vec3(pr.pos.x + lx * c + lz * sn, pr.pos.y, pr.pos.z - lx * sn + lz * c); q.drawDist = 0;
        AddProp(q);
    };
    for (int i = 0; i < 4; i++) for (int j = 0; j < 2; j++) collider(-6 + i * 4.0f, -3 + j * 6.0f, 0.16f, 0.16f, 4);
    collider(0, 2.9f, 6.0f, 0.12f, 2.4f);
    for (int k = 0; k < 5; k++) collider(-5 + k * 2.5f, 1.5f, 0.52f, 0.42f, 0.8f);
    ClearGround(pr.pos, pr.yaw, 7, 4);
}

void World::PlaceTown(Rng& rng) {
    Vec3 A(cosf(townYaw), 0, -sinf(townYaw)), N(sinf(townYaw), 0, cosf(townYaw));
    Vec3 c = townCenter;
    auto at = [&](float along, float side) { Vec3 p = c + A * along + N * side; p.y = Height(p.x, p.z); return p; };
    auto building = [&](int mesh, float along, int sideSign, float w, float d, float h, int interior) {
        float off = 9.0f + 2.8f + d * 0.5f;
        Vec3 p = at(along, sideSign * off);
        Vec2 face = Vec2(-N.x * sideSign, -N.z * sideSign);
        Prop pr; pr.mesh = mesh; pr.pos = p; pr.yaw = FaceYaw(face); pr.kind = PK_BUILDING; pr.material = mesh == m.stable ? MAT_WOOD : MAT_BUILDING;
        pr.box = Vec2(w * 0.5f + 0.2f, d * 0.5f + 0.2f); pr.height = h + 2; pr.drawDist = 2600; pr.bound = std::max(w, d) * 0.8f + h;
        if (mesh == m.stable) AddOpenShed(pr);
        else if (interior) AddWalkIn(pr, interior, w, d, h);
        else AddProp(pr);
        return p;
    };
    struct B { int mesh; float along; int side; float w, d, h; int interior; };
    B list[] = {
        {m.hotel, -92, 1, 11, 14, 8, INT_HOTEL}, {m.store, -66, 1, 9, 12, 5, INT_STORE}, {m.bank, -44, 1, 9, 11, 5, INT_BANK}, {m.saloon, -16, 1, 12, 16, 8, INT_SALOON},
        {m.house[0], 10, 1, 7, 6, 4, INT_CABIN}, {m.store, 32, 1, 9, 12, 5, INT_STORE}, {m.house[1], 58, 1, 9, 7, 4, INT_HOUSE},
        {m.house[1], -90, -1, 9, 7, 4, INT_HOUSE}, {m.sheriff, -64, -1, 8, 10, 5, INT_SHERIFF}, {m.stable, -38, -1, 13, 7, 4, 0}, {m.hotel, -10, -1, 11, 14, 8, INT_HOTEL},
        {m.house[0], 16, -1, 7, 6, 4, INT_CABIN}, {m.bank, 38, -1, 9, 11, 5, INT_BANK}, {m.barn, 70, -1, 12, 16, 9, INT_BARN},
    };
    interiors.clear();
    for (auto& b : list) building(b.mesh, b.along, b.side, b.w, b.d, b.h, b.interior);
    // church at the east end, facing back down the street
    {
        Vec3 p = at(132, 0);
        Prop pr; pr.mesh = m.church; pr.pos = p; pr.yaw = FaceYaw(Vec2(-A.x, -A.z)); pr.kind = PK_BUILDING; pr.material = MAT_BUILDING;
        pr.box = Vec2(5.3f, 9.3f); pr.height = 12; pr.drawDist = 3000; pr.bound = 20;
        AddWalkIn(pr, INT_CHURCH, 10, 18, 12);
    }
    auto prop = [&](int mesh, Vec3 p, float yaw, float collide, PropKind k, float dd = 500, float mat = MAT_WOOD) {
        Prop pr; pr.mesh = mesh; pr.pos = p; pr.yaw = yaw; pr.collide = collide; pr.kind = k; pr.drawDist = dd; pr.material = mat; pr.height = 3; pr.bound = 3;
        AddProp(pr);
    };
    float streetYaw = FaceYaw(Vec2(A.x, A.z));
    // water tower, windmill, well, bounty board
    { Vec3 p = at(-40, 40); Prop pr; pr.mesh = m.waterTower; pr.pos = p; pr.collide = 2.6f; pr.height = 12; pr.kind = PK_BUILDING; pr.drawDist = 3000; pr.bound = 12; pr.material = MAT_WOOD; AddProp(pr); }
    { Vec3 p = at(24, -42); Prop pr; pr.mesh = m.windmillBase; pr.pos = p; pr.collide = 1.8f; pr.height = 10; pr.kind = PK_BUILDING; pr.drawDist = 2600; pr.bound = 12; pr.material = MAT_METAL; AddProp(pr); windmillPropIndex = (int)props.size() - 1; }
    prop(m.well, at(82, 0), 0, 1.0f, PK_SMALL, 900, MAT_ROCK);
    prop(m.bounty, at(-64, -9.5f), streetYaw + PI * 0.5f + PI, 0.4f, PK_SMALL, 600);
    places.push_back({"Harlow's Rest", c, 170, 0});
    towns[0].board = at(-64, -8.2f); towns[0].stable = at(-38, -10.6f);
    // lamps, barrels, crates, hitches, troughs, wagons
    for (float a = -105; a <= 110; a += 26) {
        prop(m.lamp, at(a, 9.6f), FaceYaw(Vec2(-N.x, -N.z)), 0.15f, PK_SMALL, 700);
        prop(m.lamp, at(a + 13, -9.6f), FaceYaw(Vec2(N.x, N.z)), 0.15f, PK_SMALL, 700);
    }
    for (int i = 0; i < 26; i++) {
        float a = rng.Range(-100, 100);
        int sd = rng.Chance(0.5f) ? 1 : -1;
        Vec3 p = at(a, sd * rng.Range(10.2f, 11.2f));
        prop(rng.Chance(0.55f) ? m.barrel : m.crate, p, rng.Range(0, TAU), 0.45f, PK_SMALL, 350);
    }
    for (int i = 0; i < 4; i++) prop(m.trough, at(-80 + i * 52.0f, (i & 1) ? 7.8f : -7.8f), streetYaw, 0.8f, PK_SMALL, 400);
    prop(m.wagon, at(96, 5), streetYaw + 0.3f, 1.6f, PK_SMALL, 900);
    prop(m.wagon, at(-118, -4), streetYaw - 0.2f, 1.6f, PK_SMALL, 900);
    for (int i = 0; i < 4; i++) prop(m.bench, at(-80 + i * 40.0f, i & 1 ? 12.4f : -12.4f), FaceYaw(Vec2((i & 1 ? -1 : 1) * N.x, (i & 1 ? -1 : 1) * N.z)), 0, PK_SMALL, 300);
    // corral fences behind the barn
    Vec3 corral = at(78, -40);
    for (int i = 0; i < 12; i++) {
        float a = i * TAU / 12, a2 = (i + 1) * TAU / 12;
        Vec3 p(corral.x + cosf(a) * 15, 0, corral.z + sinf(a) * 15);
        p.y = Height(p.x, p.z);
        Vec2 dir(cosf(a2) * 15 - cosf(a) * 15, sinf(a2) * 15 - sinf(a) * 15);
        float yaw = atan2f(dir.x, dir.y);
        prop(m.fence, p, yaw, 0, PK_SMALL, 450);
    }
    spawnPoint = at(150, -14);
    // signpost at the edge of town
    prop(m.signpost, at(-140, 11), streetYaw, 0.2f, PK_SMALL, 500);
}

// Three smaller towns out along the roads: the flattest ground near each rough site.
void World::ChooseTownSites() {
    struct Def { const char* name; const char* store; const char* saloon; const char* hotel; Vec2 c; int theme; float search, maxH; int from; };
    const Vec2 passEnd = PassPoint(1.0f);
    const Def defs[] = {
        {"Elk Pass", "Timberline Mercantile", "The Antler Saloon", "Elk Pass Lodge", Vec2(-60, 1250), 2, 300, 330, 0},
        {"Copper Gulch", "Gulch Supply & Assay", "The Rusty Nail", "Miner's Rest Hotel", Vec2(40, -1350), 1, 300, 330, 0},
        {"Riverbend", "Riverbend Dry Goods", "The Paddlewheel", "Bend House Hotel", Vec2(-1350, -120), 3, 300, 330, 0},
        {"Whitepine", "Whitepine Outfitters", "The Frozen Spur", "Summit House", passEnd, 4, 90, 900, 1},
        {"Sweetwater", "Sweetwater Provisions", "The Golden Calf", "Sweetwater Inn", Vec2(2500, 650), 0, 320, 380, 0},
        {"Bitter Springs", "Bitter Springs Trading Post", "The Sidewinder", "Adobe House", Vec2(1150, -2750), 1, 320, 380, 2},
    };
    Rng rng(seed * 7 + 3);
    for (const Def& d : defs) {
        Vec3 best(d.c.x, Height(d.c.x, d.c.y), d.c.y); float bestScore = -1e9f;
        for (int i = 0; i < 700; i++) {
            float a = rng.Range(0, TAU), r = sqrtf(rng.F()) * d.search;
            float x = d.c.x + cosf(a) * r, z = d.c.y + sinf(a) * r;
            if (fabsf(x) > kPlayHalf - 260 || fabsf(z) > kPlayHalf - 260) continue;
            float h = Height(x, z);
            if (h < kWaterLevel + 7 || h > d.maxH) continue;
            float spread = 0;   // how far the ground strays from h over the town's footprint
            for (int k = 0; k < 16; k++) {
                float ka = k * TAU / 16, kr = (k & 1) ? 45.0f : 85.0f;
                spread = std::max(spread, fabsf(Height(x + cosf(ka) * kr, z + sinf(ka) * kr) - h));
            }
            float score = -spread - r * 0.012f;
            if (score > bestScore) { bestScore = score; best = Vec3(x, h, z); }
        }
        Town T; T.name = d.name; T.store = d.store; T.saloon = d.saloon; T.hotel = d.hotel; T.theme = d.theme;
        T.center = best; T.radius = 115; T.halfLen = 80;
        Vec3 fromC = towns[std::min((size_t)d.from, towns.size() - 1)].center;
        Vec2 dir = Normalize(Vec2(best.x - fromC.x, best.z - fromC.z));   // the street lines up with the road in
        if (d.theme == 4) dir = Normalize(passEnd - PassPoint(0.93f));
        T.yaw = atan2f(-dir.y, dir.x);
        FlattenArea(best, 95, 70, best.y);
        towns.push_back(T);
    }
}

// A small town: one street of false fronts, a sheriff, a few homes, its own livery and bounty board.
void World::PlaceSmallTown(Rng& rng, int t) {
    Town& T = towns[t];
    Vec3 A(cosf(T.yaw), 0, -sinf(T.yaw)), N(sinf(T.yaw), 0, cosf(T.yaw));
    auto at = [&](float along, float side) { return TownAt(t, along, side); };
    auto building = [&](int mesh, float along, int sideSign, float w, float d, float h, int interior) {
        float off = 9.0f + 2.8f + d * 0.5f;
        Vec3 p = at(along, sideSign * off);
        Vec2 face = Vec2(-N.x * sideSign, -N.z * sideSign);
        Prop pr; pr.mesh = mesh; pr.pos = p; pr.yaw = FaceYaw(face); pr.kind = PK_BUILDING; pr.material = mesh == m.stable ? MAT_WOOD : MAT_BUILDING;
        pr.box = Vec2(w * 0.5f + 0.2f, d * 0.5f + 0.2f); pr.height = h + 2; pr.drawDist = 2600; pr.bound = std::max(w, d) * 0.8f + h;
        if (mesh == m.stable) AddOpenShed(pr);
        else if (interior) AddWalkIn(pr, interior, w, d, h);
        else AddProp(pr);
        return p;
    };
    auto prop = [&](int mesh, Vec3 p, float yaw, float collide, PropKind k, float dd = 500, float mat = MAT_WOOD) {
        Prop pr; pr.mesh = mesh; pr.pos = p; pr.yaw = yaw; pr.collide = collide; pr.kind = k; pr.drawDist = dd; pr.material = mat; pr.height = 3; pr.bound = 3;
        AddProp(pr);
    };
    struct B { int mesh; float along; int side; float w, d, h; int interior; };
    std::vector<B> list;
    switch (T.theme) {
    case 1:   // Copper Gulch: dusty, a bank for the assay money, cabins for the miners
        list = {{m.saloon, -36, 1, 12, 16, 8, INT_SALOON}, {m.store, -10, 1, 9, 12, 5, INT_STORE}, {m.bank, 14, 1, 9, 11, 5, INT_BANK},
                {m.house[0], 38, 1, 7, 6, 4, INT_CABIN}, {m.house[0], 56, 1, 7, 6, 4, INT_CABIN},
                {m.sheriff, -34, -1, 8, 10, 5, INT_SHERIFF}, {m.hotel, -8, -1, 11, 14, 8, INT_HOTEL}, {m.stable, 20, -1, 13, 7, 4, 0},
                {m.house[0], 44, -1, 7, 6, 4, INT_CABIN}};
        break;
    case 2:   // Elk Pass: a timber town with a church at the head of the street
        list = {{m.saloon, -40, 1, 12, 16, 8, INT_SALOON}, {m.store, -14, 1, 9, 12, 5, INT_STORE}, {m.house[0], 8, 1, 7, 6, 4, INT_CABIN},
                {m.house[1], 28, 1, 9, 7, 4, INT_HOUSE},
                {m.sheriff, -38, -1, 8, 10, 5, INT_SHERIFF}, {m.hotel, -12, -1, 11, 14, 8, INT_HOTEL}, {m.stable, 14, -1, 13, 7, 4, 0},
                {m.house[0], 36, -1, 7, 6, 4, INT_CABIN}};
        break;
    case 4:   // Whitepine: a snowbound silver camp of log cabins at the top of the high road
        list = {{m.saloon, -36, 1, 12, 16, 8, INT_SALOON}, {m.store, -10, 1, 9, 12, 5, INT_STORE}, {m.cabin, 10, 1, 6, 5, 5, INT_CABIN},
                {m.cabin, 26, 1, 6, 5, 5, INT_CABIN}, {m.cabin, 42, 1, 6, 5, 5, INT_CABIN},
                {m.sheriff, -34, -1, 8, 10, 5, INT_SHERIFF}, {m.hotel, -8, -1, 11, 14, 8, INT_HOTEL}, {m.stable, 18, -1, 13, 7, 4, 0},
                {m.cabin, 38, -1, 6, 5, 5, INT_CABIN}, {m.cabin, 54, -1, 6, 5, 5, INT_CABIN}};
        break;
    case 0:   // Sweetwater: cattle money, a bank, painted houses and a white church
        list = {{m.saloon, -38, 1, 12, 16, 8, INT_SALOON}, {m.store, -12, 1, 9, 12, 5, INT_STORE}, {m.bank, 12, 1, 9, 11, 5, INT_BANK},
                {m.house[1], 34, 1, 9, 7, 4, INT_HOUSE}, {m.house[0], 50, 1, 7, 6, 4, INT_HOUSE},
                {m.sheriff, -36, -1, 8, 10, 5, INT_SHERIFF}, {m.hotel, -10, -1, 11, 14, 8, INT_HOTEL}, {m.stable, 16, -1, 13, 7, 4, 0},
                {m.house[1], 40, -1, 9, 7, 4, INT_HOUSE}, {m.barn, -62, -1, 12, 16, 9, INT_BARN}};
        break;
    default:  // Riverbend: farm country, a barn and painted houses
        list = {{m.saloon, -38, 1, 12, 16, 8, INT_SALOON}, {m.store, -12, 1, 9, 12, 5, INT_STORE}, {m.bank, 12, 1, 9, 11, 5, INT_BANK},
                {m.house[1], 36, 1, 9, 7, 4, INT_HOUSE},
                {m.sheriff, -36, -1, 8, 10, 5, INT_SHERIFF}, {m.hotel, -10, -1, 11, 14, 8, INT_HOTEL}, {m.stable, 16, -1, 13, 7, 4, 0},
                {m.house[1], 40, -1, 9, 7, 4, INT_HOUSE}, {m.barn, 64, -1, 12, 16, 9, INT_BARN}};
        break;
    }
    float boardAlong = 0, stableAlong = 0;
    for (auto& b : list) {
        building(b.mesh, b.along, b.side, b.w, b.d, b.h, b.interior);
        if (b.mesh == m.sheriff) boardAlong = b.along;
        if (b.mesh == m.stable) stableAlong = b.along;
    }
    if (T.theme == 2 || T.theme == 0) {   // church facing back down the street
        Vec3 p = at(68, 0);
        Prop pr; pr.mesh = m.church; pr.pos = p; pr.yaw = FaceYaw(Vec2(-A.x, -A.z)); pr.kind = PK_BUILDING; pr.material = MAT_BUILDING;
        pr.box = Vec2(5.3f, 9.3f); pr.height = 12; pr.drawDist = 3000; pr.bound = 20;
        AddWalkIn(pr, INT_CHURCH, 10, 18, 12);
    }
    float streetYaw = FaceYaw(Vec2(A.x, A.z));
    prop(m.bounty, at(boardAlong, -9.5f), streetYaw + PI * 0.5f + PI, 0.4f, PK_SMALL, 600);
    T.board = at(boardAlong, -8.2f); T.stable = at(stableAlong, -10.6f);
    places.push_back({T.name, T.center, T.radius, 0});
    if (T.theme == 1) { Prop pr; pr.mesh = m.waterTower; pr.pos = at(-20, 34); pr.collide = 2.6f; pr.height = 12; pr.kind = PK_BUILDING; pr.drawDist = 3000; pr.bound = 12; pr.material = MAT_WOOD; AddProp(pr); }
    if (T.theme == 3) { Prop pr; pr.mesh = m.windmillBase; pr.pos = at(4, 36); pr.collide = 1.8f; pr.height = 10; pr.kind = PK_BUILDING; pr.drawDist = 2600; pr.bound = 12; pr.material = MAT_METAL; AddProp(pr); }
    for (float a = -60; a <= 60; a += 24) {
        prop(m.lamp, at(a, 9.6f), FaceYaw(Vec2(-N.x, -N.z)), 0.15f, PK_SMALL, 700);
        prop(m.lamp, at(a + 12, -9.6f), FaceYaw(Vec2(N.x, N.z)), 0.15f, PK_SMALL, 700);
    }
    for (int i = 0; i < 14; i++) {
        int sd = rng.Chance(0.5f) ? 1 : -1;
        prop(rng.Chance(0.55f) ? m.barrel : m.crate, at(rng.Range(-60, 60), sd * rng.Range(10.2f, 11.2f)), rng.Range(0, TAU), 0.45f, PK_SMALL, 350);
    }
    for (int i = 0; i < 2; i++) prop(m.trough, at(-30 + i * 46.0f, (i & 1) ? 7.8f : -7.8f), streetYaw, 0.8f, PK_SMALL, 400);
    for (int i = 0; i < 3; i++) prop(m.hitchPost, at(-26 + i * 30.0f, (i & 1) ? -8.4f : 8.4f), streetYaw, 0, PK_SMALL, 400);
    prop(m.wagon, at(rng.Range(-50, 50), rng.Chance(0.5f) ? 5.0f : -5.0f), streetYaw + rng.Range(-0.3f, 0.3f), 1.6f, PK_SMALL, 900);
    for (int i = 0; i < 2; i++) prop(m.bench, at(-20 + i * 36.0f, i & 1 ? 12.4f : -12.4f), FaceYaw(Vec2((i & 1 ? -1 : 1) * N.x, (i & 1 ? -1 : 1) * N.z)), 0, PK_SMALL, 300);
    prop(m.signpost, at(-T.halfLen + 6, 11), streetYaw, 0.2f, PK_SMALL, 500);
    prop(m.well, at(T.theme == 2 ? 50 : 72, 0), 0, 1.0f, PK_SMALL, 900, MAT_ROCK);
}

void World::PlacePlaces(Rng& rng) {
    auto prop = [&](int mesh, Vec3 p, float yaw, float collide, PropKind k, float dd, float mat, float height = 3) {
        Prop pr; pr.mesh = mesh; pr.pos = p; pr.yaw = yaw; pr.collide = collide; pr.kind = k; pr.drawDist = dd; pr.material = mat;
        pr.height = height; pr.bound = 4;
        AddProp(pr);
    };
    auto slopeAt = [&](float x, float z) { return Normal(x, z).y; };
    auto findSpot = [&](Vec2 c, float radius, float minH, float maxH, float minFlat) {
        Vec3 best = Vec3(c.x, Height(c.x, c.y), c.y);
        float bestScore = -1e9f;
        for (int i = 0; i < 400; i++) {
            float a = rng.Range(0, TAU), r = sqrtf(rng.F()) * radius;
            float x = c.x + cosf(a) * r, z = c.y + sinf(a) * r;
            if (fabsf(x) > kPlayHalf - 150 || fabsf(z) > kPlayHalf - 150) continue;
            float h = Height(x, z);
            if (h < minH || h > maxH) continue;
            float flat = std::min({slopeAt(x, z), slopeAt(x + 12, z), slopeAt(x - 12, z), slopeAt(x, z + 12), slopeAt(x, z - 12)});
            if (flat < minFlat) continue;
            if (RoadDistance(x, z) < 60) continue;
            bool nearTown = false;
            for (const Town& T : towns) if (Length(Vec2(x - T.center.x, z - T.center.z)) < (T.radius > 150 ? 500.0f : 420.0f)) nearTown = true;
            if (nearTown) continue;
            float score = flat - r / radius * 0.3f + rng.F() * 0.1f;
            if (score > bestScore) { bestScore = score; best = Vec3(x, h, z); }
        }
        return best;
    };

    // --- outlaw camps
    struct CampDef { const char* name; Vec2 c; float maxH = 380; };
    CampDef camps[] = {{"Rattler's Den", Vec2(-200, -1150)}, {"Cutthroat Ridge", Vec2(-1250, 650)}, {"Buzzard Rock", Vec2(900, -1000)},
                       {"Widow's Bluff", Vec2(500, 1050)}, {"Dry Creek Camp", Vec2(-1300, -800)},
                       {"Black Pine Hollow", Vec2(-1650, 2350), 950}, {"Hangman's Gulch", Vec2(-2750, -700), 700},
                       {"Coyote Flats", Vec2(2800, -700), 500}, {"Skull Rock", Vec2(2250, -2450), 450}};
    for (auto& cd : camps) {
        Vec3 c = findSpot(cd.c, 380, kWaterLevel + 6, cd.maxH, 0.9f);
        FlattenArea(c, 22, 18, c.y);
        places.push_back({cd.name, c, 45, 1});
        int tents = 3 + rng.Int(0, 2);
        for (int i = 0; i < tents; i++) {
            float a = i * TAU / tents + rng.Range(-0.2f, 0.2f);
            Vec3 p = c + Vec3(cosf(a) * 9, 0, sinf(a) * 9);
            p.y = Height(p.x, p.z);
            Prop pr; pr.mesh = m.tent; pr.pos = p; pr.yaw = atan2f(-cosf(a), -sinf(a)) + PI; pr.box = Vec2(1.6f, 1.9f); pr.height = 2.4f;
            pr.kind = PK_CAMP; pr.drawDist = 1200; pr.bound = 4; pr.material = MAT_DEFAULT;
            AddProp(pr);
        }
        prop(m.campfire, c, 0, 0, PK_CAMP, 800, MAT_ROCK);
        for (int i = 0; i < 6; i++) {
            float a = rng.Range(0, TAU), r = rng.Range(4, 14);
            Vec3 p = c + Vec3(cosf(a) * r, 0, sinf(a) * r); p.y = Height(p.x, p.z);
            prop(rng.Chance(0.5f) ? m.crate : m.barrel, p, rng.Range(0, TAU), 0.45f, PK_CAMP, 350, MAT_WOOD, 1);
        }
        Vec3 wp = c + Vec3(16, 0, -6); wp.y = Height(wp.x, wp.z);
        prop(m.wagon, wp, rng.Range(0, TAU), 1.6f, PK_CAMP, 900, MAT_WOOD, 2.5f);
        prop(m.log, c + Vec3(2.2f, Height(c.x + 2.2f, c.z) - c.y, 0), 0.3f, 0, PK_CAMP, 300, MAT_DEFAULT);
    }

    // --- homesteads near roads
    const char* homeNames[] = {"Calloway Farm", "Pike's Homestead", "Old Mercer Place", "Whitlock Ranch", "Juniper Hollow",
                               "Dunmore Ranch", "Hale's Orchard", "Sorrel Creek Farm", "Kettle Ranch", "Widow Pruitt's Place"};
    const int homeCount = sizeof homeNames / sizeof homeNames[0];
    int made = 0;
    for (size_t ri = 4; ri < roads.size() && made < homeCount; ri += 9) {
        Vec2 mid = (roads[ri].a + roads[ri].b) * 0.5f;
        Vec2 dir = Normalize(roads[ri].b - roads[ri].a), perp(-dir.y, dir.x);
        Vec2 hp = mid + perp * (rng.Chance(0.5f) ? 45.0f : -45.0f);
        bool nearTown = false;
        for (const Town& T : towns) if (Length(hp - Vec2(T.center.x, T.center.z)) < 330) nearTown = true;
        if (nearTown) continue;
        if (fabsf(hp.x) > kPlayHalf - 200 || fabsf(hp.y) > kPlayHalf - 200) continue;
        float h = Height(hp.x, hp.y);
        if (h < kWaterLevel + 4 || h > 520) continue;
        if (Normal(hp.x, hp.y).y < 0.9f) continue;
        Vec3 c(hp.x, h, hp.y);
        FlattenArea(c, 28, 20, h);
        places.push_back({homeNames[made], c, 40, 3});
        made++;
        float face = FaceYaw(Normalize(mid - hp));
        Prop cab; cab.mesh = m.cabin; cab.pos = c; cab.yaw = face; cab.box = Vec2(3.4f, 2.9f); cab.height = 5; cab.kind = PK_BUILDING;
        cab.drawDist = 2200; cab.bound = 8; cab.material = MAT_BUILDING;
        AddWalkIn(cab, INT_CABIN, 6, 5, 5);
        Vec3 bp = c + Vec3(perp.x, 0, perp.y) * 0 + Vec3(dir.x, 0, dir.y) * 22; bp.y = Height(bp.x, bp.z);
        if (rng.Chance(0.7f)) {
            Prop barn; barn.mesh = m.barn; barn.pos = bp; barn.yaw = face + PI * 0.5f; barn.box = Vec2(6.2f, 8.2f); barn.height = 9;
            barn.kind = PK_BUILDING; barn.drawDist = 2600; barn.bound = 14; barn.material = MAT_BUILDING;
            FlattenArea(bp, 10, 6, bp.y);
            AddWalkIn(barn, INT_BARN, 12, 16, 9);
        }
        Vec3 wp = c - Vec3(dir.x, 0, dir.y) * 14; wp.y = Height(wp.x, wp.z);
        prop(m.well, wp, 0, 1.0f, PK_SMALL, 700, MAT_ROCK);
        for (int i = 0; i < 16; i++) {
            float a = i * TAU / 16;
            Vec3 p = c + Vec3(cosf(a) * 26, 0, sinf(a) * 26);
            if (i == 4) continue;   // gate
            p.y = Height(p.x, p.z);
            Vec2 d2(cosf(a + TAU / 16) * 26 - cosf(a) * 26, sinf(a + TAU / 16) * 26 - sinf(a) * 26);
            prop(m.fence, p, atan2f(d2.x, d2.y), 0, PK_SMALL, 450, MAT_WOOD);
        }
    }

    // --- scenic vistas: high points with a long view
    struct VDef { const char* name; Vec2 c; float r; float maxH = 520; };
    VDef vistas[] = {
        {"Eagle's Rest", Vec2(-300, 1350), 350}, {"Sawtooth Pass", Vec2(500, 1400), 350}, {"Glacier View", Vec2(-1100, 1500), 350},
        {"Mirror Lake Overlook", Vec2(1300, 650), 300}, {"Sunset Mesa", Vec2(-600, -1300), 350}, {"Red Spire", Vec2(400, -1500), 300},
        {"Canyon Rim", Vec2(1300, -1300), 350}, {"Golden Aspens", Vec2(-1400, 100), 350}, {"Lonesome Pine", Vec2(450, -350), 300},
        {"River Bend", Vec2(-900, 550), 300}, {"Prairie Ridge", Vec2(200, 400), 300}, {"Widow's Peak", Vec2(1500, 1450), 350},
        {"Sawtooth Crown", Vec2(450, 2450), 420, 1400}, {"Whitepine Lookout", Vec2(-700, 2950), 380, 1200}, {"Frozen Falls", Vec2(-1250, 2550), 380, 1200},
        {"Bitterroot Watch", Vec2(-2850, 350), 420, 1100}, {"Painted Hills", Vec2(2900, 950), 380, 700}, {"Thunder Canyon Rim", Vec2(2650, -2150), 260, 600},
        {"Lonely Butte", Vec2(-1500, -2600), 380, 600}, {"Eastern Gate", Vec2(3050, -150), 350, 900},
    };
    for (auto& v : vistas) {
        Vec3 best(v.c.x, Height(v.c.x, v.c.y), v.c.y);
        float bestH = -1e9f;
        for (int i = 0; i < 500; i++) {
            float a = rng.Range(0, TAU), r = sqrtf(rng.F()) * v.r;
            float x = Clamp(v.c.x + cosf(a) * r, -kPlayHalf + 120, kPlayHalf - 120), z = Clamp(v.c.y + sinf(a) * r, -kPlayHalf + 120, kPlayHalf - 120);
            float h = Height(x, z);
            if (h < kWaterLevel + 3 || h > v.maxH) continue;
            if (Normal(x, z).y < (v.maxH > 520 ? 0.72f : 0.8f)) continue;
            if (h > bestH) { bestH = h; best = Vec3(x, h, z); }
        }
        // best viewing direction: where the land falls away the most
        float bestYaw = 0, bestDrop = -1e9f;
        for (int k = 0; k < 24; k++) {
            float yaw = k * TAU / 24, drop = 0;
            for (float d = 200; d <= 1600; d += 200) drop += best.y - Height(best.x + sinf(yaw) * d, best.z + cosf(yaw) * d);
            if (drop > bestDrop) { bestDrop = drop; bestYaw = yaw; }
        }
        Place pl{v.name, best, 14, 2};
        pl.viewYaw = bestYaw;
        places.push_back(pl);
        prop(m.cairn, best, rng.Range(0, TAU), 0.6f, PK_SMALL, 1500, MAT_ROCK);
        Prop f; f.mesh = m.flag; f.pos = best; f.yaw = rng.Range(0, TAU); f.wind = 1.5f; f.kind = PK_SMALL; f.drawDist = 1500; f.bound = 4;
        AddProp(f);
    }
}

// The prologue's ground, up on the high road below the Sawtooth saddle: the wrecked Territorial Express
// coach in the snow and old Mose Tanner's cabin a little way down the valley.
void World::PlaceHighRoad(Rng& rng) {
    if (passPath.size() < 2) return;
    for (float t : {0.0f, 0.25f, 0.5f, 0.62f, 0.75f, 1.0f}) { Vec2 q = PassPoint(t); LOG("High road t=%.2f at (%.0f, %.0f) h=%.0f snowline=%.0f", t, q.x, q.y, Height(q.x, q.y), SnowLine(q.x, q.y)); }
    auto prop = [&](int mesh, Vec3 p, float yaw, float collide, PropKind k, float dd, float mat, float height = 1.2f) {
        Prop pr; pr.mesh = mesh; pr.pos = p; pr.yaw = yaw; pr.collide = collide; pr.kind = k; pr.drawDist = dd; pr.material = mat; pr.height = height; pr.bound = 3;
        AddProp(pr);
    };
    // the wreck: thrown off the road edge onto its side
    {
        Vec2 a = PassPoint(0.62f), b = PassPoint(0.625f);
        Vec2 dir = Normalize(b - a), perp(-dir.y, dir.x);
        roadYawAtWreck = atan2f(-dir.x, -dir.y);   // facing down the road (toward Elk Pass)
        Vec2 hp = a + perp * 11.0f;
        float h = Height(hp.x, hp.y);
        wreckPos = Vec3(hp.x, h, hp.y); wreckYaw = roadYawAtWreck + 0.5f;
        FlattenArea(wreckPos, 5, 6, h);
        wreckProp0 = (int)props.size();
        Prop c; c.mesh = m.coach; c.pos = wreckPos; c.yaw = wreckYaw; c.box = Vec2(1.3f, 2.1f); c.height = 2.0f; c.kind = PK_BUILDING;
        c.drawDist = 1600; c.bound = 4; c.material = MAT_WOOD;
        AddProp(c);
        props.back().world = Mat4::RotationZ(-PI / 2 - 0.12f) * Mat4::Translation(Vec3(0, 0.88f, 0)) * Mat4::RotationY(wreckYaw) * Mat4::Translation(wreckPos);
        // the express box, forced and empty, and the baggage strewn in the snow
        for (int i = 0; i < 6; i++) {
            float ang = rng.Range(0, TAU), r = rng.Range(2.5f, 7.0f);
            Vec3 p = wreckPos + Vec3(cosf(ang) * r, 0, sinf(ang) * r); p.y = Height(p.x, p.z);
            prop(i < 2 ? m.crate : (i < 4 ? m.barrel : m.crate), p, rng.Range(0, TAU), 0.45f, PK_SMALL, 400, MAT_WOOD);
        }
        wreckProp1 = (int)props.size();
    }
    // Tanner's cabin: off the road on the valley's lower side, facing the road
    {
        Vec2 a = PassPoint(0.555f), b = PassPoint(0.56f);
        Vec2 dir = Normalize(b - a), perp(-dir.y, dir.x);
        Vec2 L = a + perp * 55.0f, R = a - perp * 55.0f;
        Vec2 hp = Height(L.x, L.y) < Height(R.x, R.y) ? L : R;
        float h = Height(hp.x, hp.y);
        Vec3 c(hp.x, h, hp.y);
        FlattenArea(c, 15, 14, h);
        tannerCabin = c; tannerYaw = FaceYaw(Normalize(a - hp));
        places.push_back({"Tanner's Cabin", c, 34, 3});
        Prop cab; cab.mesh = m.cabin; cab.pos = c; cab.yaw = tannerYaw; cab.box = Vec2(3.4f, 2.9f); cab.height = 5; cab.kind = PK_BUILDING;
        cab.drawDist = 2200; cab.bound = 8; cab.material = MAT_BUILDING;
        AddWalkIn(cab, INT_CABIN, 6, 5, 5);
        interiors.back().noStaff = true;
        tannerInterior = (int)interiors.size() - 1;
        Vec3 side(cosf(tannerYaw), 0, -sinf(tannerYaw)), front(sinf(tannerYaw + PI), 0, cosf(tannerYaw + PI));
        (void)front;
        for (int i = 0; i < 4; i++) {   // woodpile against the wall
            Vec3 p = c + side * 4.4f + Vec3(0, 0.25f + i * 0.28f, 0) ; p.y += Height(p.x, p.z) - c.y;
            prop(m.log, p, tannerYaw + PI * 0.5f, 0, PK_SMALL, 300, MAT_DEFAULT);
        }
        Vec3 hpst = c - side * 5.5f; hpst.y = Height(hpst.x, hpst.z);
        prop(m.hitchPost, hpst, tannerYaw, 0.2f, PK_SMALL, 400, MAT_WOOD);
        Vec3 bp = c - side * 4.2f + Vec3(0, 0, 0); bp.y = Height(bp.x, bp.z);
        prop(m.barrel, bp + side * 0.0f, 0, 0.45f, PK_SMALL, 300, MAT_WOOD);
    }
}

void World::PlaceVegetation(Rng& rng) {
    const float cell = 9.0f;
    const float lim = kPlayHalf + 380;
    auto nearPlace = [&](float x, float z) {
        for (auto& p : places) {
            float r = p.type == 0 ? p.radius + 5.0f : (p.type == 2 ? 8.0f : 34.0f);
            if (fabsf(x - p.pos.x) < r && fabsf(z - p.pos.z) < r && Length(Vec2(x - p.pos.x, z - p.pos.z)) < r) return true;
        }
        return false;
    };
    int counts[8] = {};
    for (float z = -lim; z < lim; z += cell)
        for (float x = -lim; x < lim; x += cell) {
            float px = x + rng.Range(0, cell), pz = z + rng.Range(0, cell);
            float h = Height(px, pz);
            if (h < kWaterLevel + 0.6f) continue;
            Vec4 b = Biome(px, pz);
            if (b.w > 0.2f) continue;
            if (nearPlace(px, pz)) continue;
            Vec3 n = Normal(px, pz);
            bool outside = std::max(fabsf(px), fabsf(pz)) > kPlayHalf;
            float desert = b.x, forest = b.y, meadow = b.z;
            float r = rng.F();
            Prop p;
            p.pos = Vec3(px, h - 0.15f, pz);
            p.yaw = rng.Range(0, TAU);
            p.scale = rng.Range(0.75f, 1.3f);
            bool placed = false;
            if (n.y < 0.72f) {
                if (r < 0.05f) {
                    int k = desert > 0.4f ? 2 + rng.Int(0, 1) : rng.Int(0, 1);
                    p.mesh = m.rock[k]; p.scale = rng.Range(1.2f, 4.5f); p.kind = PK_ROCK; p.material = MAT_ROCK;
                    p.collide = p.scale * 0.9f; p.height = p.scale * 0.8f; p.drawDist = 900; p.bound = p.scale * 1.4f;
                    placed = true; counts[1]++;
                }
            } else if (h > TreeLine(px, pz)) {
                if (r < 0.025f) {
                    p.mesh = m.rock[rng.Int(0, 1)]; p.scale = rng.Range(1.0f, 3.5f); p.kind = PK_ROCK; p.material = MAT_ROCK;
                    p.collide = p.scale * 0.9f; p.height = p.scale; p.drawDist = 900; p.bound = p.scale * 1.4f; placed = true; counts[1]++;
                }
            } else if (desert > 0.45f) {
                if (r < 0.010f) { p.mesh = m.cactus; p.kind = PK_TREE; p.collide = 0.45f; p.height = 6; p.drawDist = 700; p.bound = 4; placed = true; counts[3]++; }
                else if (r < 0.055f) { p.mesh = m.shrub; p.kind = PK_BUSH; p.wind = 0.6f; p.drawDist = 320; p.bound = 1.2f; p.material = MAT_FOLIAGE; placed = true; counts[4]++; }
                else if (r < 0.068f) { p.mesh = m.juniper; p.kind = PK_TREE; p.collide = 0.3f; p.height = 4; p.wind = 0.4f; p.drawDist = 800; p.bound = 3; placed = true; counts[4]++; }
                else if (r < 0.085f) {
                    p.mesh = m.rock[2 + rng.Int(0, 1)]; p.scale = rng.Range(0.6f, 3.0f); p.kind = PK_ROCK; p.material = MAT_ROCK;
                    p.collide = p.scale * 0.9f; p.height = p.scale; p.drawDist = 700; p.bound = p.scale * 1.4f; placed = true; counts[1]++;
                } else if (r < 0.0875f) {
                    p.mesh = m.bigRock; p.scale = rng.Range(4.0f, 9.0f); p.kind = PK_ROCK; p.material = MAT_ROCK;
                    p.collide = p.scale * 0.8f; p.height = p.scale * 3; p.drawDist = 2200; p.bound = p.scale * 2.5f; placed = true; counts[1]++;
                }
            } else if (r < forest * 0.5f) {
                bool aspenZone = px < -450 && h < 330 && pz < 900;
                bool pineZone = h > 260 || pz > 420 || rng.Chance(0.55f);
                p.kind = PK_TREE; p.wind = 1.0f; p.material = MAT_DEFAULT;
                if (aspenZone && rng.Chance(0.72f)) {
                    p.mesh = m.aspen[rng.Int(0, 1)]; p.lodMesh = m.aspenLod; p.collide = 0.25f * p.scale; p.height = 10; p.bound = 7 * p.scale;
                } else if (pineZone) {
                    p.mesh = m.pine[rng.Int(0, 2)]; p.lodMesh = m.pineLod; p.collide = 0.4f * p.scale; p.height = 14; p.bound = 9 * p.scale;
                    p.scale *= 1.1f;
                } else {
                    int ov = (int)fabsf(px * 0.37f + pz * 0.61f) % 3;   // variant from position: the world rng stays as it was
                    p.mesh = m.oak[ov]; p.lodMesh = m.oakLod[ov]; p.collide = 0.55f * p.scale; p.height = 10; p.bound = 9 * p.scale;
                }
                p.tint = Vec3(rng.Range(0.88f, 1.1f), rng.Range(0.9f, 1.08f), rng.Range(0.9f, 1.05f));
                p.drawDist = 1600;
                placed = true; counts[0]++;
            } else if (r < forest * 0.5f + 0.012f * forest) {
                p.mesh = m.log; p.kind = PK_SMALL; p.drawDist = 300; p.bound = 3; placed = true;
            } else {
                // open prairie: lone oaks (lovely silhouettes), riverside cottonwoods, sage, rocks
                float pOak = 0.0035f + meadow * 0.022f;
                if (r < pOak) {
                    int ov = (int)fabsf(px * 0.37f + pz * 0.61f) % 3;
                    p.mesh = m.oak[ov]; p.lodMesh = m.oakLod[ov]; p.kind = PK_TREE; p.wind = 1.0f; p.scale = rng.Range(0.9f, 1.5f);
                    p.collide = 0.55f * p.scale; p.height = 10; p.bound = 9 * p.scale; p.drawDist = 2200; placed = true; counts[0]++;
                } else if (r < pOak + 0.018f * (1 - meadow)) {
                    p.mesh = m.shrub; p.kind = PK_BUSH; p.wind = 0.6f; p.drawDist = 320; p.bound = 1.2f; p.material = MAT_FOLIAGE; placed = true; counts[4]++;
                } else if (r < pOak + 0.018f * (1 - meadow) + 0.005f) {
                    p.mesh = m.rock[rng.Int(0, 1)]; p.scale = rng.Range(0.5f, 2.2f); p.kind = PK_ROCK; p.material = MAT_ROCK;
                    p.collide = p.scale * 0.9f; p.height = p.scale; p.drawDist = 600; p.bound = p.scale * 1.4f; placed = true; counts[1]++;
                } else if (r < pOak + 0.018f * (1 - meadow) + 0.0062f) {
                    p.mesh = m.deadTree; p.kind = PK_TREE; p.collide = 0.3f; p.height = 7; p.drawDist = 1200; p.bound = 6; placed = true;
                }
            }
            if (!placed) continue;
            if (outside && p.kind != PK_TREE && p.kind != PK_ROCK) continue;
            AddProp(p);
        }
    LOG("Vegetation: trees %d rocks %d cacti %d shrubs %d", counts[0], counts[1], counts[3], counts[4]);
}

void World::BuildMap() {
    const int N = kMapRes;
    mapPixels.assign(N * N, 0);
    const float span = kPlayHalf * 2 + 200;
    for (int y = 0; y < N; y++)
        for (int x = 0; x < N; x++) {
            float wx = -span / 2 + (x + 0.5f) * span / N, wz = span / 2 - (y + 0.5f) * span / N;
            float h = Height(wx, wz);
            Vec3 n = Normal(wx, wz);
            Vec4 b = Biome(wx, wz);
            Vec3 paper(0.86f, 0.78f, 0.60f);
            float shade = Saturate(0.65f + Dot(n, Normalize(Vec3(-0.6f, 0.7f, 0.4f))) * 0.45f);
            Vec3 c = paper * (0.82f + 0.25f * shade);
            c = Lerp(c, Vec3(0.55f, 0.62f, 0.40f), b.y * 0.55f);        // forest
            c = Lerp(c, Vec3(0.86f, 0.62f, 0.42f), b.x * 0.45f);        // desert
            float sl = SnowLine(wx, wz) - 80;
            if (h > sl) c = Lerp(c, Vec3(0.95f, 0.95f, 0.93f), Saturate((h - sl) / 60));
            // contour lines every 40 m
            float cl = fmodf(h, 40.0f);
            if (cl < 1.6f && h > kWaterLevel) c = c * 0.86f;
            if (h < kWaterLevel) c = Lerp(Vec3(0.40f, 0.55f, 0.62f), Vec3(0.30f, 0.42f, 0.52f), Saturate((kWaterLevel - h) / 12));
            else if (h < kWaterLevel + 1.2f) c = c * 0.7f;
            if (b.w > 0.45f) c = Lerp(c, Vec3(0.45f, 0.30f, 0.18f), 0.75f);
            // paper grain + vignette
            c = c * (0.94f + 0.08f * Hash2(x, y, 5));
            float vx = (x - N / 2) / (float)(N / 2), vy = (y - N / 2) / (float)(N / 2);
            c = c * (1.0f - 0.25f * Saturate(vx * vx + vy * vy - 0.5f));
            auto q = [](float v) { return (u32)(Saturate(v) * 255); };
            mapPixels[y * N + x] = q(c.x) | (q(c.y) << 8) | (q(c.z) << 16) | (255u << 24);
        }
}
