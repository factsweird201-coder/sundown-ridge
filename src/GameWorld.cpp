// The living frontier: outlaw camps and ambushes, townsfolk, wildlife herds,
// birds of prey, particles (fire, smoke, dust, rain, fireflies) and ambience.
#include "Game.h"
#include "Interiors.h"

static float GameHours(const Environment& e) { return e.day * 24.0f + e.timeOfDay; }
static float Sm01(float x) { x = Saturate(x); return x * x * (3 - 2 * x); }

// ------------------------------------------------------------------ setup
void Game::SetupWorldState() {
    spots.clear();
    // shops are served at their counters, inside
    auto counter = [&](Vec3 door) {
        int best = -1; float bd = 20;
        for (size_t i = 0; i < g_world.interiors.size(); i++) {
            float d = DistanceXZ(g_world.interiors[i].pos, door);
            if (d < bd) { bd = d; best = (int)i; }
        }
        if (best < 0) return door;
        const Interior& in = g_world.interiors[best];
        InteriorLayout L = GetInteriorLayout(in.type, in.w, in.d, in.h);
        return g_world.InteriorPoint(best, L.counter.x, L.counter.y);
    };
    spots.push_back({counter(TownPoint(-66, 10.6f)), SHOP_STORE, "Buy from the storekeeper"});
    spots.push_back({counter(TownPoint(32, 10.6f)), SHOP_STORE, "Talk to the gunsmith"});
    spots.push_back({counter(TownPoint(-16, 10.6f)), SHOP_SALOON, "Order at the bar"});
    spots.push_back({counter(TownPoint(-92, 10.6f)), SHOP_HOTEL, "Ask the clerk for a room"});
    spots.push_back({counter(TownPoint(-10, -10.6f)), SHOP_HOTEL, "Ask for a room at the boarding house"});
    spots.push_back({TownPoint(-64, -8.2f), SHOP_BOARD, "Read the bounty board"});
    spots.push_back({TownPoint(-38, -10.6f), SHOP_STABLE, "Visit the livery"});
    // the other towns: a counter in every store, saloon and hotel, plus their board and livery
    for (size_t i = 0; i < g_world.interiors.size(); i++) {
        const Interior& in = g_world.interiors[i];
        if (in.town < 1) continue;
        InteriorLayout L = GetInteriorLayout(in.type, in.w, in.d, in.h);
        Vec3 c = g_world.InteriorPoint((int)i, L.counter.x, L.counter.y);
        if (in.type == INT_STORE) spots.push_back({c, SHOP_STORE, "Buy from the storekeeper"});
        else if (in.type == INT_SALOON) spots.push_back({c, SHOP_SALOON, "Order at the bar"});
        else if (in.type == INT_HOTEL) spots.push_back({c, SHOP_HOTEL, "Ask the clerk for a room"});
    }
    for (size_t t = 1; t < g_world.towns.size(); t++) {
        spots.push_back({g_world.towns[t].board, SHOP_BOARD, "Read the bounty board"});
        spots.push_back({g_world.towns[t].stable, SHOP_STABLE, "Visit the livery"});
    }
    lampProps.clear(); campfireProps.clear();
    for (size_t i = 0; i < g_world.props.size(); i++) {
        if (g_world.props[i].mesh == g_world.m.lamp) lampProps.push_back((int)i);
        if (g_world.props[i].mesh == g_world.m.campfire) campfireProps.push_back((int)i);
    }
    camps.clear();
    for (size_t i = 0; i < g_world.places.size(); i++)
        if (g_world.places[i].type == 1) { Camp c; c.place = (int)i; camps.push_back(c); }
    struct BDef { const char* name; const char* crime; int reward; };
    static const BDef defs[] = {
        {"Silas \"Snake\" Vane", "Robbed the Harlow stagecoach and shot the driver", 60},
        {"Hattie Crowe", "Horse thief and cattle rustler", 45},
        {"Ezra Blackwood", "Burned the Calloway barn to the ground", 75},
        {"Mordecai Finch", "Swindled the bank with forged deeds, then shot a deputy", 90},
        {"Tobias \"Two-Gun\" Reed", "Wanted in three territories for murder", 120},
        {"Ansel Kroft", "Robbed the Whitepine silver wagon and left the guards in the snow", 85},
        {"Lettie \"Two Knives\" Marsh", "Killed the Riverbend ferryman over a dollar fare", 70},
        {"Cyrus Dale", "Rustled four hundred head from the Sweetwater ranges", 65},
        {"Barnaby \"Preacher\" Holt", "Hanged a circuit judge from his own courthouse", 110},
    };
    bounties.clear();
    Rng r(777);
    for (size_t i = 0; i < camps.size() && i < sizeof defs / sizeof defs[0]; i++) {
        Bounty b; b.name = defs[i].name; b.crime = defs[i].crime; b.reward = defs[i].reward; b.camp = (int)i;
        b.outfit = RandomOutfit(r, ROLE_LEADER);
        bounties.push_back(b);
    }
}

int Game::CampOfPlace(int place) const {
    for (size_t i = 0; i < camps.size(); i++) if (camps[i].place == place) return (int)i;
    return -1;
}

Outfit Game::RandomOutfit(Rng& r, NpcRole role) {
    Outfit o;
    float sk = r.Range(0.0f, 1.0f);
    o.skin = Lerp(Vec3(0.42f, 0.27f, 0.19f), Vec3(0.15f, 0.09f, 0.06f), sk * sk);
    auto pick = [&](std::initializer_list<u32> cols) { size_t n = cols.size(); u32 c = *(cols.begin() + r.Int(0, (int)n - 1)); return SrgbToLinear(Hex(c)) * r.Range(0.85f, 1.15f); };
    o.beard = r.Chance(0.5f);
    o.hair = pick({0x2A1E14, 0x14100C, 0x4A3220, 0x7A5A36, 0x6A6460});
    o.bulk = r.Range(0.92f, 1.12f);
    o.hatStyle = r.Chance(0.75f) ? 0 : (r.Chance(0.5f) ? 1 : 2);
    o.stubble = r.Range(0.2f, 1.0f);
    o.shirtType = r.Chance(0.35f) ? 1 : (r.Chance(0.25f) ? 2 : 0);
    o.coatType = r.Chance(0.5f) ? 0 : (r.Chance(0.5f) ? 1 : 2);
    o.pantsType = r.Chance(0.35f) ? 1 : 0;
    o.collar = pick({0xB8A588, 0x9C8A6E, 0xC8BBA2});
    // realistic body: 0 drifter, 1 townsman, 2 elder, 3 rancher (dark skin), 4 outlaw, 5 woman (story characters)
    if (sk > 0.55f) o.body = 3;
    else if (role == ROLE_OUTLAW || role == ROLE_LEADER) o.body = r.Chance(0.6f) ? 4 : 0;
    else if (role == ROLE_SHERIFF) o.body = 1;
    else o.body = r.Chance(0.3f) ? 2 : 1;
    if (role == ROLE_OUTLAW || role == ROLE_LEADER) {
        o.shirt = pick({0x7A6650, 0x7B3A2A, 0x56604C, 0x9A8668, 0x4A4A52, 0x6A7486});
        o.coat = pick({0x2A1E16, 0x3A2A1C, 0x1E1E22, 0x4A3A28, 0x2C2418});
        o.pants = pick({0x3A342C, 0x4A3E30, 0x2E323C, 0x5A4C3A});
        o.hat = pick({0x1C1612, 0x2E241A, 0x3A2E20});
        o.hasCoat = r.Chance(0.7f);
        o.hasBandana = r.Chance(0.6f);
        o.bandana = pick({0x7A1E16, 0x1E2E5A, 0x2A2A2A, 0x6A5A2A});
        if (role == ROLE_LEADER) { o.coat = pick({0x14100E, 0x3A1212, 0x1A2230}); o.hasCoat = true; o.bulk = 1.12f; o.hasBandana = false; o.beard = true; }
    } else {
        o.shirt = pick({0xD8CDB4, 0xB8C4CC, 0xC9A27A, 0x9DB0A0, 0xE0D6C4, 0xA05A4A});
        o.coat = pick({0x5A4632, 0x3E3A44, 0x6E5A40, 0x2E3A4A});
        o.pants = pick({0x3A3630, 0x4A4034, 0x2C3038, 0x5A4C3A});
        o.hat = pick({0x4A3A2A, 0x6A5A44, 0x2A2420, 0x8A7A60});
        o.hasCoat = r.Chance(0.45f);
        o.hasHat = r.Chance(0.85f);
        if (role == ROLE_SHERIFF) { o.coat = SrgbToLinear(Hex(0x2A2620)); o.hasCoat = true; o.hatStyle = 0; o.hasHat = true; o.beard = true; o.shirt = SrgbToLinear(Hex(0xC8BCA0)); }
    }
    // waistcoat for most men without a coat; picked from values already rolled so the rng sequence is unchanged
    {
        float h = o.stubble * 7.31f + o.bulk * 3.7f; h -= floorf(h);
        static const u32 vests[] = {0x2A2420, 0x3A2E24, 0x1E1E22, 0x4A3A2C, 0x34302A, 0x4A2A22};
        o.hasVest = !o.hasCoat && h < 0.7f;
        o.vest = SrgbToLinear(Hex(vests[(int)(h * 60.0f) % 6]));
    }
    return o;
}

Vec3 Game::RandomLandPoint(const Vec3& c, float rmin, float rmax) {
    for (int i = 0; i < 20; i++) {
        float a = g_rng.Range(0, TAU), r = g_rng.Range(rmin, rmax);
        Vec3 p(c.x + sinf(a) * r, 0, c.z + cosf(a) * r);
        if (fabsf(p.x) > kPlayHalf + 200 || fabsf(p.z) > kPlayHalf + 200) continue;
        p.y = g_world.Height(p.x, p.z);
        if (p.y < kWaterLevel + 0.5f) continue;
        if (g_world.Normal(p.x, p.z).y < 0.75f) continue;
        return p;
    }
    return Vec3(c.x, g_world.Height(c.x, c.z), c.z);
}

// ------------------------------------------------------------------ spawning
void Game::SpawnTownsfolk() {
    Rng r(4242 + env.day);
    static const char* greet[] = {"Howdy.", "Evenin', stranger.", "Fine day, ain't it?", "Mind yourself out there.", "Mornin'.", "Watch for wolves past the river.",
                                  "Heard there's outlaws up in the hills.", "Welcome to Harlow's Rest."};
    (void)greet;
    for (size_t t = 0; t < g_world.towns.size(); t++) {
        const Town& T = g_world.towns[t];
        int count = t == 0 ? 14 : 7;
        for (int i = 0; i < count; i++) {
            Npc n; n.role = ROLE_TOWN; n.state = NS_WANDER; n.town = (int)t;
            n.outfit = RandomOutfit(r, ROLE_TOWN);
            float L = T.theme == 5 ? 26.0f : T.halfLen * 0.8f, S = T.street;   // Bitter Springs: round the plaza
            n.pose.pos = g_world.TownAt((int)t, r.Range(-L, L), r.Chance(0.5f) ? r.Range(-S - 2.5f, -S - 1) : r.Range(S + 1, S + 2.5f));
            n.target = n.pose.pos; n.home = n.pose.pos;
            n.timer = r.Range(0, 5);
            n.hp = 60; n.maxHp = 60;
            n.pose.yaw = r.Range(0, TAU);
            InitNpcPersona(n, r);
            npcs.push_back(n);
        }
    }
    // the people who work inside: bartender, storekeepers, teller, clerk, deputy, and a few regulars
    static const char* jobLines[10][3] = {
        {"Help you find somethin'?", "Fresh coffee and cartridges in this week.", "Cash only, friend."},
        {"What'll it be?", "Whiskey's two bits. Don't start nothin'.", "You look like you could use a drink."},
        {"Deal you in next hand?", "Mind your business, stranger.", "*hic* Evenin'."},
        {"Need a room? Clean sheets.", "Sign the ledger, if you please.", "Bath's extra."},
        {"Your money's safe with us.", "Next, please.", "Mind the line."},
        {"Sheriff's out back. What d'you need?", "Keep your iron holstered in town.", "Got a cell with your name on it if you cause trouble."},
        {"This is my home, mister.", "Wipe your boots, would you?", "Ain't got much, but it's mine."},
        {"All are welcome in the Lord's house.", "Service is Sunday, sunup.", "Leave your sins at the door, son."},
        {"Mind the mare, she kicks.", "Hay don't stack itself.", "Boss is up at the house."},
        {"Shh. The Reverend's speakin'.", "Pray for rain, friend.", "Bless you, stranger."},
    };
    for (size_t bi = 0; bi < g_world.interiors.size(); bi++) {
        const Interior& in = g_world.interiors[bi];
        if (in.noStaff) continue;
        InteriorLayout L = GetInteriorLayout(in.type, in.w, in.d, in.h);
        for (size_t k = 0; k < L.staff.size(); k++) {
            const StaffPost& sp = L.staff[k];
            Npc n; n.role = sp.job == 5 ? ROLE_SHERIFF : ROLE_TOWN; n.state = NS_IDLE; n.staff = true;
            n.outfit = RandomOutfit(r, n.role);
            if (sp.job == 5) n.name = "Deputy";
            if (sp.job == 7) { n.name = "Reverend Hale"; n.outfit.coat = SrgbToLinear(Hex(0x141210)); n.outfit.hasCoat = true; n.outfit.hasHat = false; }
            n.pose.pos = g_world.InteriorPoint((int)bi, sp.x, sp.z);
            n.home = n.pose.pos; n.target = n.pose.pos;
            n.homeYaw = n.pose.yaw = WrapAngle(in.yaw + sp.yaw);
            n.sitting = n.postSit = sp.sit; n.pose.sitting = sp.sit;
            n.hp = 60; n.maxHp = 60;
            n.say = jobLines[std::min(sp.job, 9)][r.Int(0, 2)];
            n.job = sp.job; n.town = in.town;
            InitNpcPersona(n, r);
            npcs.push_back(n);
        }
    }
    Npc s; s.role = ROLE_SHERIFF; s.state = NS_IDLE; s.name = "Sheriff Abel Cole"; s.story = 1;
    s.outfit = RandomOutfit(r, ROLE_SHERIFF);
    s.pose.pos = TownPoint(-60, -5.8f); s.home = s.pose.pos; s.target = s.pose.pos;
    s.pose.yaw = g_world.townYaw + PI;   // facing across the street
    s.hp = 200; s.maxHp = 200; s.say = "Board's got fresh paper on it, friend.";
    s.town = 0; InitNpcPersona(s, r); s.given = "Abel Cole";
    npcs.push_back(s);
}

void Game::SpawnCamp(int ci) {
    Camp& c = camps[ci];
    const Place& pc = g_world.places[c.place];
    Rng r(ci * 131 + env.day * 7 + (u32)(realTime * 10));
    int count = 4 + r.Int(0, 2) + (ci >= 3 ? 1 : 0);
    for (int i = 0; i < count; i++) {
        Npc n; n.role = ROLE_OUTLAW; n.camp = ci;
        n.outfit = RandomOutfit(r, ROLE_OUTLAW);
        float a = r.Range(0, TAU), rad = r.Range(3.2f, 13);
        n.pose.pos = pc.pos + Vec3(sinf(a) * rad, 0, cosf(a) * rad);
        n.pose.pos.y = g_world.Height(n.pose.pos.x, n.pose.pos.z);
        n.home = n.pose.pos; n.target = n.pose.pos;
        n.sitting = i < 2;
        if (n.sitting) {
            float sa = r.Range(0, TAU);
            n.pose.pos = pc.pos + Vec3(sinf(sa) * 2.4f, 0, cosf(sa) * 2.4f);
            n.pose.pos.y = g_world.Height(n.pose.pos.x, n.pose.pos.z);
            n.pose.yaw = sa + PI;
        } else n.pose.yaw = r.Range(0, TAU);
        n.state = n.sitting ? NS_IDLE : NS_WANDER;
        n.accuracy = r.Range(0.25f, 0.42f) + ci * 0.02f;
        n.pose.weapon = r.Chance(0.3f) ? 2 : 1;
        n.ammo = n.pose.weapon == 2 ? 8 : 6;
        n.timer = r.Range(1, 6);
        n.fireCd = r.Range(1.0f, 2.5f);
        npcs.push_back(n);
    }
    for (size_t b = 0; b < bounties.size(); b++) {
        if (bounties[b].camp != ci || bounties[b].status != 1) continue;
        Npc n; n.role = ROLE_LEADER; n.camp = ci; n.bounty = (int)b; n.name = bounties[b].name;
        n.outfit = bounties[b].outfit;
        n.pose.pos = pc.pos + Vec3(0, 0, -5); n.pose.pos.y = g_world.Height(n.pose.pos.x, n.pose.pos.z);
        n.home = n.pose.pos; n.target = n.pose.pos;
        n.hp = n.maxHp = 230; n.accuracy = 0.5f; n.pose.weapon = 2; n.ammo = 8; n.state = NS_WANDER;
        npcs.push_back(n);
    }
    c.spawned = true;
}

void Game::SpawnAmbush() {
    Vec3 hp = horse.a.pose.pos, hd = YawToDir(horse.a.pose.yaw), hr(hd.z, 0, -hd.x);
    Rng r((u32)(realTime * 1000));
    int count = 3 + (env.day > 2 ? 1 : 0);
    for (int i = 0; i < count; i++) {
        Npc n; n.role = ROLE_OUTLAW; n.camp = -2;
        n.outfit = RandomOutfit(r, ROLE_OUTLAW); n.outfit.hasBandana = true;
        Vec3 p = hp + hd * r.Range(55, 75) + hr * (r.Chance(0.5f) ? 1 : -1) * r.Range(8, 22);
        p.y = g_world.Height(p.x, p.z);
        if (p.y < kWaterLevel) continue;
        g_world.Collide(p, 0.4f);
        n.pose.pos = p; n.home = p; n.target = p;
        n.state = NS_COMBAT; n.accuracy = r.Range(0.25f, 0.38f); n.pose.weapon = r.Chance(0.3f) ? 2 : 1;
        n.ammo = 6; n.fireCd = r.Range(1.5f, 3.0f); n.seesPlayer = true;
        if (i == 0) { n.say = "Your money or your life!"; n.sayT = 4; }
        npcs.push_back(n);
    }
    Notify("Ambush!", "Bandits on the road ahead.", 4);
    g_audio.Play(SFX_COCK, 0.6f, 0.9f);
}

void Game::SpawnHerd(Species sp, const Vec3& center, int count) {
    int herd = g_rng.Int(1, 1 << 20);
    for (int i = 0; i < count; i++) {
        Animal a; a.sp = sp; a.herd = herd;
        a.pose.pos = RandomLandPoint(center, 0, sp == SP_BISON ? 22.0f : 12.0f);
        a.home = center; a.hasHome = true;
        a.pose.yaw = g_rng.Range(0, TAU);
        a.pose.phase = g_rng.F();
        a.state = AS_GRAZE; a.timer = g_rng.Range(2, 10);
        float v = g_rng.Range(0.85f, 1.15f);
        switch (sp) {
        case SP_DEER: a.hp = 55; a.look.coat = Vec3(0.55f, 0.37f, 0.22f) * v; a.look.mane = Vec3(0.35f, 0.24f, 0.15f) * v; a.antlers = g_rng.Chance(0.35f); break;
        case SP_ELK: a.hp = 90; a.look.coat = Vec3(0.47f, 0.33f, 0.2f) * v; a.look.mane = Vec3(0.24f, 0.16f, 0.1f) * v; a.antlers = g_rng.Chance(0.5f); break;
        case SP_BISON: a.hp = 220; a.look.coat = Vec3(0.3f, 0.2f, 0.12f) * v; a.look.mane = Vec3(0.15f, 0.1f, 0.06f) * v; break;
        case SP_WOLF: {
            a.hp = 65;
            bool dark = g_rng.Chance(0.3f);
            a.look.coat = (dark ? Vec3(0.18f, 0.17f, 0.16f) : Vec3(0.46f, 0.43f, 0.39f)) * v; a.look.mane = a.look.coat * 0.8f;
            a.state = AS_WALK;
            break;
        }
        default: {
            a.hp = 120;
            static const Vec3 coats[] = {Vec3(0.42f, 0.25f, 0.13f), Vec3(0.12f, 0.09f, 0.07f), Vec3(0.75f, 0.68f, 0.58f), Vec3(0.55f, 0.36f, 0.2f), Vec3(0.3f, 0.29f, 0.28f)};
            a.look.coat = coats[g_rng.Int(0, 4)] * v;
            a.look.mane = a.look.coat * 0.45f;
            a.look.socksOn = g_rng.Chance(0.4f); a.look.blaze = g_rng.Chance(0.4f);
            break;
        }
        }
        a.target = a.pose.pos;
        animals.push_back(a);
    }
}

void Game::UpdateSpawning(float dt) {
    if (cutActive) return;
    Vec3 p = pl.mounted ? horse.a.pose.pos : pl.pos;
    float hours = GameHours(env);
    // outlaw camps
    for (size_t i = 0; i < camps.size(); i++) {
        Camp& c = camps[i];
        float d = DistanceXZ(p, g_world.places[c.place].pos);
        if (c.cleared && hours >= c.respawnAt && d > 500) c.cleared = false;
        if (!c.spawned && !c.cleared && d < 380) SpawnCamp((int)i);
        else if (c.spawned && d > 650) {
            npcs.erase(std::remove_if(npcs.begin(), npcs.end(), [&](const Npc& n) { return n.camp == (int)i; }), npcs.end());
            c.spawned = false;
        } else if (c.spawned && !c.cleared) {
            bool any = false;
            for (auto& n : npcs) if (n.camp == (int)i && n.state != NS_DEAD) { any = true; break; }
            if (!any) {
                c.cleared = true; c.respawnAt = hours + 36;
                int stash = g_rng.Int(8, 20);
                pl.money += stash;
                Notify("Camp cleared: " + g_world.places[c.place].name, Format("You found $%d in their stash. Rest by the fire to save.", stash), 6);
                g_audio.Play(SFX_CHIME, 0.7f, 0.9f);
            }
        }
    }
    // road ambushes
    ambushTimer -= dt;
    if (ambushTimer < 0 && pl.mounted && horse.speed > 6) {
        Vec4 bi = g_world.Biome(p.x, p.z);
        bool farFromTown = g_world.TownOf(p, 380) < 0;
        bool farFromCamps = true;
        for (auto& c : camps) if (DistanceXZ(p, g_world.places[c.place].pos) < 350) farFromCamps = false;
        if (bi.w > 0.4f && farFromTown && farFromCamps) { SpawnAmbush(); ambushTimer = g_rng.Range(300, 520); }
        else ambushTimer = 20;
    }
    // wildlife
    spawnTimer -= dt;
    if (spawnTimer < 0) {
        spawnTimer = 2.5f;
        int alive = 0, wolves = 0;
        for (auto& a : animals) if (a.state != AS_DEAD && DistanceXZ(a.pose.pos, p) < 520) { alive++; if (a.sp == SP_WOLF) wolves++; }
        bool night = env.night > 0.5f;
        if (alive < 12 && animals.size() < 48) {
            Vec3 dir = -cam.fwd;
            float base = atan2f(dir.x, dir.z) + g_rng.Range(-1.6f, 1.6f);
            float r = g_rng.Range(200, 360);
            Vec3 sp(p.x + sinf(base) * r, 0, p.z + cosf(base) * r);
            if (fabsf(sp.x) < kPlayHalf + 150 && fabsf(sp.z) < kPlayHalf + 150 && !InTown(sp, 160)) {
                sp.y = g_world.Height(sp.x, sp.z);
                if (sp.y > kWaterLevel + 1 && g_world.Normal(sp.x, sp.z).y > 0.8f) {
                    Vec4 bi = g_world.Biome(sp.x, sp.z);
                    float roll = g_rng.F();
                    Species s; int n;
                    if (sp.y > 400) { s = roll < 0.6f ? SP_ELK : SP_DEER; n = g_rng.Int(2, 4); }
                    else if (bi.y > 0.45f) {
                        if (roll < 0.45f) { s = SP_DEER; n = g_rng.Int(2, 5); } else if (roll < 0.8f) { s = SP_ELK; n = g_rng.Int(2, 4); } else { s = SP_WOLF; n = g_rng.Int(2, 4); }
                    } else if (bi.x > 0.5f) {
                        if (roll < 0.4f) { s = SP_DEER; n = g_rng.Int(2, 4); } else if (roll < 0.65f) { s = SP_WOLF; n = g_rng.Int(2, 3); } else { s = SP_HORSE; n = g_rng.Int(3, 5); }
                    } else {
                        if (roll < 0.4f) { s = SP_BISON; n = g_rng.Int(4, 9); } else if (roll < 0.7f) { s = SP_DEER; n = g_rng.Int(2, 5); } else { s = SP_HORSE; n = g_rng.Int(3, 6); }
                    }
                    if (s == SP_WOLF && wolves >= 4) s = SP_DEER;
                    if (s == SP_WOLF && !night && g_rng.Chance(0.6f)) s = SP_DEER;
                    SpawnHerd(s, sp, n);
                }
            }
        }
        // night wolf packs that hunt the player
        wolfTimer -= 2.5f;
        if (night && wolves < 3 && wolfTimer < 0 && !InTown(p, 150)) {
            wolfTimer = g_rng.Range(180, 360);
            Vec3 wp = RandomLandPoint(p, 140, 220);
            SpawnHerd(SP_WOLF, wp, g_rng.Int(3, 4));
            for (auto& a : animals) if (a.sp == SP_WOLF && DistanceXZ(a.pose.pos, wp) < 30) { a.state = AS_STALK; a.timer = 40; }
            g_audio.Play3D(SFX_WOLF_HOWL, wp, 1.0f, g_rng.Range(0.9f, 1.05f), 120);
        }
        // despawn
        animals.erase(std::remove_if(animals.begin(), animals.end(), [&](const Animal& a) {
            float d = DistanceXZ(a.pose.pos, p);
            return d > 650 || (a.state == AS_DEAD && a.deadTime > 240 && d > 80);
        }), animals.end());
        npcs.erase(std::remove_if(npcs.begin(), npcs.end(), [&](const Npc& n) {
            return n.camp == -2 && DistanceXZ(n.pose.pos, p) > 500;
        }), npcs.end());
    }
}

// ------------------------------------------------------------------ NPCs
void Game::AlertCamp(int camp, const Vec3& toward) {
    for (auto& n : npcs) {
        if (n.camp != camp || n.state == NS_DEAD) continue;
        if (n.state != NS_COMBAT) {
            n.state = NS_COMBAT; n.sitting = false; n.timer = g_rng.Range(0.2f, 1.2f);
            n.fireCd = g_rng.Range(0.8f, 2.2f);
            if (g_rng.Chance(0.4f)) {
                static const char* shouts[] = {"There! Get him!", "We got company!", "It's the law!", "Kill him!", "Over there!"};
                n.say = shouts[g_rng.Int(0, 4)]; n.sayT = 2.5f;
            }
        }
    }
}

void Game::GunshotHeard(const Vec3& pos, float radius) {
    for (auto& n : npcs) {
        if (n.state == NS_DEAD) continue;
        float d = Distance(n.pose.pos, pos);
        if (d > radius) continue;
        if ((n.role == ROLE_OUTLAW || n.role == ROLE_LEADER)) { if (n.camp >= 0) AlertCamp(n.camp, pos); else n.state = NS_COMBAT; }
        else if (n.role == ROLE_TOWN && d < 70) { n.state = NS_FLEE; n.timer = 8; }
    }
    for (auto& a : animals) {
        if (a.state == AS_DEAD) continue;
        float d = Distance(a.pose.pos, pos);
        if (d > radius * 1.2f) continue;
        if (a.sp == SP_WOLF) { if (d < 60) { a.state = AS_CHARGE; a.timer = 10; } }
        else { a.state = AS_FLEE; a.timer = g_rng.Range(7, 12); }
    }
}

void Game::KillNpc(Npc& n, const Vec3& dir) {
    n.state = NS_DEAD; n.hp = 0; n.deadTime = 0;
    n.pose.aiming = false; n.sitting = false; n.pose.sitting = false;
    n.pose.yaw = atan2f(-dir.x, -dir.z);   // fall away from the shot
    n.pose.deathSide = g_rng.Chance(0.5f) ? 1.0f : -1.0f; n.pose.talk = 0; n.pose.reload = 0;
    n.vel = Vec3();
    g_audio.Play3D(SFX_DEATH, n.pose.pos, 0.6f, g_rng.Range(0.85f, 1.1f));
    if (n.role == ROLE_LEADER && n.bounty >= 0 && bounties[n.bounty].status == 1) {
        bounties[n.bounty].status = 2;
        Notify(bounties[n.bounty].name + " is dead", Format("Return to any bounty board to collect $%d.", bounties[n.bounty].reward), 7);
        SetWaypoint(TownPoint(-64, -8));
        g_audio.Play(SFX_CHIME, 0.8f);
    }
}

void Game::MoveGround(Vec3& pos, const Vec3& vel, float dt, float radius) {
    Vec3 np = pos + Vec3(vel.x, 0, vel.z) * dt;
    float h0 = g_world.Height(pos.x, pos.z), h1 = g_world.Height(np.x, np.z);
    float step = Length(Vec3(vel.x, 0, vel.z)) * dt;
    if (step > 1e-4f && (h1 - h0) / step > 1.3f) np = pos;   // too steep
    g_world.Collide(np, radius);
    pos.x = np.x; pos.z = np.z;
    pos.y = std::max(g_world.FloorHeight(pos.x, pos.z), kWaterLevel - 1.1f);
}

void Game::UpdateOutlaw(Npc& n, float dt, float dist) {
    Vec3 head = n.pose.pos + Vec3(0, 1.6f, 0), ph = PlayerHead();
    Vec3 toP = ph - head;
    float speedWant = 0;
    Vec3 moveTo = n.pose.pos;
    n.pose.sitting = n.sitting;
    if (state == GS_DEAD) { n.pose.aiming = false; if (n.state == NS_COMBAT) n.state = NS_WANDER; }
    switch (n.state) {
    case NS_IDLE:
    case NS_WANDER: {
        n.pose.aiming = false;
        n.timer -= dt;
        if (n.state == NS_WANDER) {
            if (n.timer < 0) { n.timer = g_rng.Range(4, 9); n.target = RandomLandPoint(n.home, 0, 12); }
            if (DistanceXZ(n.pose.pos, n.target) > 1.0f) { moveTo = n.target; speedWant = 1.3f; }
        }
        n.losTimer -= dt;
        if (n.losTimer < 0 && dist < 70 && state == GS_PLAY) {
            n.losTimer = 0.4f;
            float detect = pl.crouch ? 13.0f : (pl.mounted ? 52.0f : 34.0f);
            if (pl.sprinting) detect *= 1.3f;
            if (env.night > 0.5f) detect *= 0.6f;
            if (dist < detect && g_world.LineOfSight(head, ph)) {
                if (n.camp >= 0) AlertCamp(n.camp, pl.pos); else n.state = NS_COMBAT;
            }
        }
        break;
    }
    case NS_COMBAT: {
        n.sitting = false; n.pose.sitting = false;
        combatT = 0;
        n.losTimer -= dt;
        if (n.losTimer < 0) { n.losTimer = 0.5f; n.seesPlayer = dist < 180 && g_world.LineOfSight(head, ph); }
        n.timer -= dt;
        if (n.timer < 0) {
            n.timer = g_rng.Range(1.8f, 3.8f);
            float ang = atan2f(n.pose.pos.x - pl.pos.x, n.pose.pos.z - pl.pos.z) + g_rng.Range(-0.9f, 0.9f);
            float rad = n.seesPlayer ? Clamp(dist + g_rng.Range(-8, 4), 12, 34) : std::max(8.0f, dist * 0.6f);
            Vec3 t(pl.pos.x + sinf(ang) * rad, 0, pl.pos.z + cosf(ang) * rad);
            t.y = g_world.Height(t.x, t.z);
            if (t.y > kWaterLevel) n.target = t;
        }
        float dT = DistanceXZ(n.pose.pos, n.target);
        if (dT > 1.2f && n.reloadT <= 0.6f) { moveTo = n.target; speedWant = dT > 6 ? 4.4f : 2.2f; }
        if (n.reloadT > 0) { n.reloadT -= dt; if (n.reloadT <= 0) n.ammo = n.pose.weapon == 2 ? 8 : 6; }
        n.fireCd -= dt;
        n.pose.aiming = n.seesPlayer && dist < 140 && n.reloadT <= 0;
        if (n.pose.aiming && n.fireCd <= 0 && state == GS_PLAY) {
            n.fireCd = g_rng.Range(1.0f, 2.3f) * (n.pose.weapon == 2 ? 1.4f : 1.0f);
            n.ammo--;
            n.pose.recoil = 1;
            float chance = 0.65f * n.accuracy * Saturate(1.15f - dist / (n.pose.weapon == 2 ? 160.0f : 100.0f));   // eased for a friendlier fight
            float pspeed = pl.mounted ? fabsf(horse.speed) : pl.speed;
            chance *= 1 - std::min(0.55f, pspeed * 0.045f);
            if (pl.crouch) chance *= 0.75f;
            if (speedWant > 2) chance *= 0.55f;
            if (pl.steadyActive) chance *= 0.6f;
            bool hit = g_rng.F() < chance;
            Vec3 muzzle = head + Normalize(Vec3(toP.x, 0, toP.z)) * 0.6f + Vec3(0, -0.15f, 0);
            Vec3 to = hit ? ph - Vec3(0, 0.35f, 0) : ph + Vec3(g_rng.Range(-1.8f, 1.8f), g_rng.Range(-1.2f, 1.0f), g_rng.Range(-1.8f, 1.8f));
            Vec3 d = Normalize(to - muzzle);
            to = muzzle + d * (Distance(muzzle, to) + (hit ? 0 : 25));
            float t;
            if (!hit && g_world.Raycast(muzzle, d, Distance(muzzle, to), t)) { to = muzzle + d * t; EmitImpact(to, g_world.Normal(to.x, to.z), 0); }
            Shot(muzzle, to, false, n.pose.weapon == 2);
            if (hit) DamagePlayer(g_rng.Range(5, 9) * (n.role == ROLE_LEADER ? 1.3f : 1.0f), muzzle);
            else if (dist < 80) g_audio.Play3D(SFX_WHIZ, ph + d * 2, 0.7f, g_rng.Range(0.9f, 1.2f));
            if (n.ammo <= 0) { n.reloadT = 2.4f; n.pose.aiming = false; }
            // other outlaws hear it
            for (auto& o : npcs) if (o.camp == -2 && o.state != NS_DEAD && o.state != NS_COMBAT) o.state = NS_COMBAT;
        }
        break;
    }
    case NS_DEAD:
        n.pose.death = std::min(1.0f, n.pose.death + dt * 0.95f);
        n.deadTime += dt;
        n.pose.speed = 0;
        return;
    default: break;
    }
    // movement and facing
    Vec3 to = moveTo - n.pose.pos; to.y = 0;
    float len = Length(to);
    Vec3 wantVel = len > 0.2f ? to / len * speedWant : Vec3();
    n.vel = Approach(n.vel, wantVel, 6, dt);
    MoveGround(n.pose.pos, n.vel, dt, 0.4f);
    float faceYaw;
    if (n.state == NS_COMBAT && (n.pose.aiming || dist < 30)) faceYaw = atan2f(toP.x, toP.z);
    else if (Length(n.vel) > 0.3f) faceYaw = atan2f(n.vel.x, n.vel.z);
    else faceYaw = n.pose.yaw;
    n.pose.yaw += WrapAngle(faceYaw - n.pose.yaw) * Saturate(dt * 8);
    float horiz = sqrtf(toP.x * toP.x + toP.z * toP.z);
    n.pose.aimPitch = -atan2f(toP.y, std::max(0.1f, horiz));
    n.pose.aimYaw = WrapAngle(atan2f(toP.x, toP.z) - n.pose.yaw);
}

void Game::UpdateTownsfolk(Npc& n, float dt, float dist) {
    n.pose.weapon = 0;
    if (dist > 450 && !n.witness && n.state != NS_DEAD) { n.vel = Vec3(); return; }   // nobody's watching: save the work
    bool pinned = false;   // staff at their post (may be inside a sofa or behind a counter: no collision push)
    float speedWant = 0;
    Vec3 moveTo = n.pose.pos;
    n.waveT = std::max(0.0f, n.waveT - dt);
    if (n.state == NS_DEAD) {
        n.pose.death = std::min(1.0f, n.pose.death + dt * 0.95f);
        n.deadTime += dt; n.pose.speed = 0;
        return;
    }
    if (n.handsUp > 0) {   // held up: stand still, face the gun
        n.vel = Vec3(); n.sitting = false; n.pose.sitting = false;
        n.pose.yaw += WrapAngle(atan2f(pl.pos.x - n.pose.pos.x, pl.pos.z - n.pose.pos.z) - n.pose.yaw) * Saturate(dt * 6);
        n.pose.wave = 0;
        return;
    }
    if (n.state == NS_FLEE) {
        n.timer -= dt;
        Vec3 away = n.pose.pos - pl.pos; away.y = 0;
        moveTo = n.pose.pos + Normalize(away) * 10;
        speedWant = 5.5f;
        if (n.timer < 0) { n.state = NS_WANDER; n.target = n.home; }
    } else if (n.role == ROLE_SHERIFF) {
        if (DistanceXZ(n.pose.pos, n.home) > 1) { moveTo = n.home; speedWant = 1.4f; }
    } else if (n.staff) {
        // at the post: walk back after a scare, then settle (sit again if it was a chair)
        float off = DistanceXZ(n.pose.pos, n.home);
        if (off > 0.25f) { moveTo = n.home; speedWant = off > 3 ? 1.6f : 0.9f; n.sitting = false; }
        else { n.pose.pos.x = n.home.x; n.pose.pos.z = n.home.z; n.vel = Vec3(); pinned = true; }
    } else if (n.chatT > 0) {   // passing the time of day with a neighbour
        n.chatT -= dt; n.chatTurn -= dt;
        if (n.chatTurn <= 0 && dist < 40) {
            n.chatTurn = 4.3f;
            NpcSay(n, SmallTalk(n, n.chatLines == 0 ? true : g_rng.Chance(0.35f)));
            n.chatLines++;
        }
        if (n.chatT <= 0) { n.chatLines = 0; n.timer = 0; }
        n.talking = n.chatT > 0;
    } else {
        n.talking = false;
        n.timer -= dt;
        if (n.timer < 0) {
            n.timer = g_rng.Range(5, 14);
            int t = n.town >= 0 ? n.town : 0;
            const Town& T = g_world.towns[t];
            float L = T.theme == 5 ? 26.0f : T.halfLen * 0.8f, S = T.street;
            if (g_rng.Chance(0.65f)) n.target = g_world.TownAt(t, g_rng.Range(-L, L), g_rng.Chance(0.5f) ? g_rng.Range(-S - 2.5f, -S - 1) : g_rng.Range(S + 1, S + 2.5f));
            else n.target = g_world.TownAt(t, g_rng.Range(-L, L), g_rng.Range(-(S - 2), S - 2));
        }
        if (DistanceXZ(n.pose.pos, n.target) > 1) { moveTo = n.target; speedWant = 1.35f; }
    }
    // greet the player
    if (dist < 6 && !pl.mounted && n.state != NS_FLEE && n.sayT <= 0 && n.waveT <= 0 && n.replyT <= 0 && state == GS_PLAY && !n.story && n.chatT <= 0 && !n.enc) {
        n.waveT = g_rng.Range(25, 45);
        if (g_rng.Chance(0.7f)) NpcSay(n, NpcLine(n, 0));   // something of their own to say, or just a nod and a wave
        else { n.sayT = 3.0f; n.say.clear(); }
        speedWant = 0;
    }
    if (n.sayT > 0 && dist < 10) speedWant = 0;
    Vec3 to = moveTo - n.pose.pos; to.y = 0;
    float len = Length(to);
    Vec3 wantVel = len > 0.2f ? to / len * speedWant : Vec3();
    n.vel = Approach(n.vel, wantVel, 5, dt);
    if (pinned) n.pose.pos.y = g_world.FloorHeight(n.pose.pos.x, n.pose.pos.z);
    else MoveGround(n.pose.pos, n.vel, dt, 0.35f);
    float faceYaw = n.pose.yaw;
    bool settled = n.staff && n.state != NS_FLEE && DistanceXZ(n.pose.pos, n.home) <= 0.25f;
    if (n.staff) n.sitting = settled && n.postSit;
    n.pose.sitting = n.sitting;
    if (n.chatT > 0) faceYaw = atan2f(n.chatAt.x - n.pose.pos.x, n.chatAt.z - n.pose.pos.z);
    else if (n.sayT > 0 && dist < 10 && !(settled && n.sitting)) faceYaw = atan2f(pl.pos.x - n.pose.pos.x, pl.pos.z - n.pose.pos.z);
    else if (settled) faceYaw = n.homeYaw;
    else if (Length(n.vel) > 0.3f) faceYaw = atan2f(n.vel.x, n.vel.z);
    n.pose.yaw += WrapAngle(faceYaw - n.pose.yaw) * Saturate(dt * 5);
    n.pose.wave = Approach(n.pose.wave, (n.sayT > 2.2f && dist < 10) ? 1.0f : 0.0f, 6, dt);
}

void Game::UpdateNpcs(float dt) {
    Vec3 p = pl.mounted ? horse.a.pose.pos : pl.pos;
    combatT += dt;
    for (auto& n : npcs) {
        float dist = Distance(n.pose.pos, p);
        n.flash = std::max(0.0f, n.flash - dt * 6);
        n.sayT = std::max(0.0f, n.sayT - dt);
        n.pose.recoil = std::max(0.0f, n.pose.recoil - dt * 5);
        if (n.hunter && n.mounted && n.state == NS_DEAD) {   // shot out of the saddle
            n.mounted = false; n.pose.riding = false; n.horsePose.speed = 0;
            n.pose.pos = n.horsePose.pos + Vec3(cosf(n.horsePose.yaw) * 1.1f, 0, -sinf(n.horsePose.yaw) * 1.1f);
            n.pose.pos.y = g_world.FloorHeight(n.pose.pos.x, n.pose.pos.z);
        }
        if (n.story) UpdateStoryNpc(n, dt, dist);
        else if (n.hunter && n.mounted) UpdateHunter(n, dt, dist);
        else if (n.role == ROLE_LAWMAN) UpdateLawman(n, dt, dist);
        else if (n.role == ROLE_TOWN || n.role == ROLE_SHERIFF) UpdateTownsfolk(n, dt, dist);
        else UpdateOutlaw(n, dt, dist);
        float sp = Length(Vec3(n.vel.x, 0, n.vel.z));
        n.pose.speed = n.state == NS_DEAD ? 0 : sp;
        if (sp > 0.1f) n.pose.walkPhase += dt * (2.2f + sp * 1.75f);
        if (dt > 0) {
            float rate = WrapAngle(n.pose.yaw - n.prevYaw) / dt;
            n.pose.lean = Approach(n.pose.lean, Clamp(rate * sp * 0.035f, -0.22f, 0.22f), 8, dt);
        }
        n.prevYaw = n.pose.yaw;
        n.pose.hurt = std::max(0.0f, n.pose.hurt - dt * 3.0f);
        if (n.pose.seed == 0) n.pose.seed = 0.05f + fmodf(fabsf(n.home.x * 0.37f + n.home.z * 0.71f), 0.9f);
        if (n.reloadT > 0 && n.state == NS_COMBAT) n.pose.reload = Saturate(1 - n.reloadT / 2.4f); else n.pose.reload = 0;
        // speaking: hands gesture while a line is up
        n.pose.talk = Approach(n.pose.talk, (n.sayT > 0.3f && n.state != NS_DEAD && n.state != NS_COMBAT && n.pose.wave < 0.3f) || n.talking ? 1.0f : 0.0f, 4, dt);
    }
}

// ------------------------------------------------------------------ animals
void Game::KillAnimal(Animal& a) {
    a.state = AS_DEAD; a.hp = 0; a.deadTime = 0;
    a.pose.speed = 0;
    if (a.sp == SP_WOLF) g_audio.Play3D(SFX_WOLF_SNARL, a.pose.pos, 0.6f, 1.4f);
    // the rest of the herd bolts; wolves lose heart when the pack thins
    int packAlive = 0;
    for (auto& o : animals) {
        if (o.state == AS_DEAD || o.herd != a.herd) continue;
        if (o.sp == SP_WOLF) packAlive++;
        else { o.state = AS_FLEE; o.timer = 10; }
    }
    if (a.sp == SP_WOLF && packAlive <= 1)
        for (auto& o : animals) if (o.herd == a.herd && o.state != AS_DEAD) { o.state = AS_FLEE; o.timer = 15; }
}

void Game::UpdateAnimals(float dt) {
    Vec3 p = pl.mounted ? horse.a.pose.pos : pl.pos;
    float pspeed = pl.mounted ? fabsf(horse.speed) : pl.speed;
    for (auto& a : animals) {
        a.flash = std::max(0.0f, a.flash - dt * 6);
        if (a.state == AS_DEAD) {
            a.pose.death = std::min(1.0f, a.pose.death + dt * (a.sp == SP_HORSE ? 0.34f : 1.4f));   // horses play their 3 s fall
            a.deadTime += dt;
            continue;
        }
        if (a.scripted) continue;   // a cutscene or the story moves it
        float dist = DistanceXZ(a.pose.pos, p);
        a.timer -= dt; a.biteCd -= dt; a.soundT -= dt;
        // perception
        float flee = 0;
        switch (a.sp) {
        case SP_DEER: flee = 32; break;
        case SP_ELK: flee = 34; break;
        case SP_BISON: flee = 15; break;
        case SP_HORSE: flee = 36; break;
        default: break;
        }
        if (flee > 0 && state == GS_PLAY) {
            if (pl.crouch) flee *= 0.45f;
            if (pspeed > 6) flee *= 1.7f;
            if (dist < flee && a.state != AS_FLEE) { a.state = AS_FLEE; a.timer = g_rng.Range(6, 11); for (auto& o : animals) if (o.herd == a.herd && o.state != AS_DEAD) { o.state = AS_FLEE; o.timer = a.timer; } }
        }
        if (a.sp == SP_WOLF && state == GS_PLAY) {
            if (!a.hasHome) { a.home = a.pose.pos; a.hasHome = true; }
            a.calmT -= dt;
            bool hunting = a.state == AS_STALK || a.state == AS_CHARGE;
            a.chaseT = hunting ? a.chaseT + dt : std::max(0.0f, a.chaseT - dt * 0.5f);
            // a pack hunts its own ground: the prologue pack round Juniper keeps close, a roaming pack ranges wider
            bool prologue = a.herd == TAG_PROLOGUE_WOLF;
            float leash = prologue ? 90.0f : 220.0f;
            float homeD = DistanceXZ(a.pose.pos, a.home), playerHomeD = DistanceXZ(p, a.home);
            bool inReach = playerHomeD < leash + 60.0f && !InTown(p, 150);
            if (hunting && (!inReach || homeD > leash || a.chaseT > (prologue ? 90.0f : 45.0f) || (a.state == AS_CHARGE && dist > 80.0f) || (a.state == AS_STALK && dist > 140.0f))) {
                // the whole pack breaks off and lopes home, and won't come again for a couple of minutes
                for (auto& o : animals)
                    if (o.herd == a.herd && o.sp == SP_WOLF && o.state != AS_DEAD) {
                        o.state = AS_WALK; o.target = RandomLandPoint(o.hasHome ? o.home : o.pose.pos, 0, 15); o.timer = 30;
                        o.calmT = 120; o.chaseT = 0;
                    }
            } else if (a.state != AS_FLEE && inReach) {
                bool calm = a.calmT > 0;
                if (a.state != AS_CHARGE && dist < (calm ? 9.0f : 26.0f)) { a.state = AS_CHARGE; a.timer = 15; g_audio.Play3D(SFX_WOLF_SNARL, a.pose.pos, 0.8f); }
                else if (!calm && (a.state == AS_GRAZE || a.state == AS_WALK) && dist < 90 && env.night > 0.4f) { a.state = AS_STALK; a.timer = 30; }
            }
        }
        Vec3 moveTo = a.pose.pos;
        float speedWant = 0;
        float headLow = 0;
        switch (a.state) {
        case AS_GRAZE:
            headLow = a.sp == SP_WOLF ? 0.2f : 1.0f;
            if (a.timer < 0) { a.state = AS_WALK; a.timer = g_rng.Range(5, 12); a.target = RandomLandPoint(a.pose.pos, 6, 25); }
            break;
        case AS_WALK:
            moveTo = a.target; speedWant = a.sp == SP_WOLF ? (a.calmT > 90 ? 5.0f : 1.8f) : (a.sp == SP_BISON ? 1.0f : 1.3f);
            if (DistanceXZ(a.pose.pos, a.target) < 1.5f || a.timer < 0) { a.state = AS_GRAZE; a.timer = g_rng.Range(4, 14); }
            break;
        case AS_FLEE: {
            Vec3 away = a.pose.pos - p; away.y = 0;
            away = Normalize(away);
            // pick the open direction closest to "away"
            float baseYaw = atan2f(away.x, away.z), best = baseYaw, bestScore = -1e9f;
            for (int k = -3; k <= 3; k++) {
                float y = baseYaw + k * 0.35f;
                Vec3 q = a.pose.pos + YawToDir(y) * 14;
                float score = -fabsf((float)k) * 0.3f;
                if (g_world.InWater(q.x, q.z, 0.8f)) score -= 5;
                if (g_world.Normal(q.x, q.z).y < 0.7f) score -= 3;
                if (score > bestScore) { bestScore = score; best = y; }
            }
            moveTo = a.pose.pos + YawToDir(best) * 10;
            speedWant = a.sp == SP_BISON ? 8.0f : (a.sp == SP_WOLF ? 9.0f : (a.sp == SP_HORSE ? 12.5f : 11.0f));
            if (a.timer < 0) { a.state = AS_GRAZE; a.timer = g_rng.Range(3, 8); }
            break;
        }
        case AS_STALK: {
            Vec3 to = p - a.pose.pos; to.y = 0;
            float d = Length(to);
            Vec3 side(to.z, 0, -to.x);
            moveTo = p - Normalize(to) * 18 + Normalize(side) * sinf(worldTime * 0.3f + a.herd) * 10;
            speedWant = d > 40 ? 5.5f : 2.5f;
            if (a.soundT < 0 && dist < 120) { a.soundT = g_rng.Range(6, 14); g_audio.Play3D(g_rng.Chance(0.5f) ? SFX_WOLF_SNARL : SFX_WOLF_HOWL, a.pose.pos, 0.5f, g_rng.Range(0.9f, 1.1f), 30); }
            if (a.timer < 0 || d < 20) { a.state = AS_CHARGE; a.timer = 15; }
            break;
        }
        case AS_CHARGE:
            moveTo = p; speedWant = dist > 3 ? 10.5f : 2.0f;
            if (dist < 2.0f && a.biteCd <= 0 && state == GS_PLAY) {
                a.biteCd = g_rng.Range(1.0f, 1.6f);
                DamagePlayer(pl.mounted ? 4.0f : 7.0f, a.pose.pos);
                g_audio.Play3D(SFX_WOLF_SNARL, a.pose.pos, 0.9f, g_rng.Range(0.9f, 1.2f));
                if (pl.mounted && g_rng.Chance(0.25f)) { horse.bumpT = 1.1f; g_audio.Play3D(SFX_WHINNY, horse.a.pose.pos, 0.9f); }
            }
            if (a.sp == SP_BISON && a.timer < 0) { a.state = AS_FLEE; a.timer = 6; }
            if (a.timer < 0 && a.sp == SP_WOLF && dist > 60) { a.state = AS_STALK; a.timer = 20; }
            break;
        default: break;
        }
        if (a.sp == SP_WOLF && env.night > 0.5f && a.soundT < 0 && a.state != AS_CHARGE) {
            a.soundT = g_rng.Range(20, 50);
            if (dist < 400) g_audio.Play3D(SFX_WOLF_HOWL, a.pose.pos, 0.9f, g_rng.Range(0.9f, 1.1f), 100);
        } else if (a.sp == SP_BISON && a.soundT < 0) { a.soundT = g_rng.Range(10, 25); if (dist < 120) g_audio.Play3D(SFX_BISON, a.pose.pos, 0.6f, g_rng.Range(0.85f, 1.1f), 25); }
        else if (a.sp == SP_HORSE && a.soundT < 0) { a.soundT = g_rng.Range(15, 35); if (dist < 120) g_audio.Play3D(g_rng.Chance(0.5f) ? SFX_WHINNY : SFX_SNORT, a.pose.pos, 0.5f, g_rng.Range(0.95f, 1.15f), 25); }
        // locomotion
        Vec3 to = moveTo - a.pose.pos; to.y = 0;
        float len = Length(to);
        if (len > 0.3f && speedWant > 0) {
            float want = atan2f(to.x, to.z);
            a.pose.yaw = WrapAngle(a.pose.yaw + Clamp(WrapAngle(want - a.pose.yaw), -1.0f, 1.0f) * dt * (speedWant > 5 ? 3.5f : 2.0f));
        } else speedWant = 0;
        a.pose.speed = Approach(a.pose.speed, speedWant, speedWant > a.pose.speed ? 2.5f : 4.0f, dt);
        Vec3 vel = YawToDir(a.pose.yaw) * a.pose.speed;
        Vec3 old = a.pose.pos;
        MoveGround(a.pose.pos, vel, dt, a.sp == SP_BISON ? 1.0f : 0.6f);
        if (g_world.InWater(a.pose.pos.x, a.pose.pos.z, 1.0f) && !g_world.InWater(old.x, old.z, 1.0f)) { a.pose.pos = old; a.pose.yaw += 1.5f; }
        Vec3 d = YawToDir(a.pose.yaw);
        float hf = g_world.Height(a.pose.pos.x + d.x, a.pose.pos.z + d.z), hb = g_world.Height(a.pose.pos.x - d.x, a.pose.pos.z - d.z);
        a.pose.pitch = Approach(a.pose.pitch, -atanf((hf - hb) / 2) * 0.8f, 6, dt);
        a.pose.headLow = Approach(a.pose.headLow, headLow, 1.5f, dt);
        float rate = a.sp == SP_WOLF ? 1.4f : (a.sp == SP_DEER ? 1.15f : (a.sp == SP_BISON ? 0.9f : 1.0f));
        if (a.pose.speed > 0.05f) a.pose.phase += dt * (0.55f + a.pose.speed * 0.105f) * rate;
        if (a.pose.speed > 7 && g_rng.Chance(dt * 6)) {
            Vec4 bi = g_world.Biome(a.pose.pos.x, a.pose.pos.z);
            EmitDust(a.pose.pos, Saturate(bi.x + bi.w + 0.2f) * 0.6f, Vec3(0.7f, 0.56f, 0.42f));
        }
    }
}

// ------------------------------------------------------------------ birds
void Game::UpdateBirds(float dt) {
    Vec3 p = (state == GS_TITLE) ? cam.pos : (pl.mounted ? horse.a.pose.pos : pl.pos);
    if (birds.size() < 7) {
        Bird b;
        b.eagle = birds.size() < 4;
        Vec3 c = p + Vec3(g_rng.Range(-350, 350), 0, g_rng.Range(-350, 350));
        b.center = Vec3(c.x, g_world.GroundHeight(c.x, c.z) + g_rng.Range(50, 120), c.z);
        if (state == GS_TITLE) b.center.y = std::max(b.center.y, cam.pos.y + g_rng.Range(-10, 50));
        b.radius = b.eagle ? g_rng.Range(30, 70) : g_rng.Range(15, 30);
        b.speed = b.eagle ? g_rng.Range(10, 14) : g_rng.Range(8, 11);
        b.size = b.eagle ? 1.9f : 0.8f;
        b.color = b.eagle ? Vec3(0.24f, 0.17f, 0.1f) : Vec3(0.08f, 0.08f, 0.09f);
        b.angle = g_rng.Range(0, TAU);
        if (!b.eagle) b.center.y = g_world.GroundHeight(c.x, c.z) + g_rng.Range(18, 35);
        birds.push_back(b);
    }
    for (auto& b : birds) {
        b.angle += b.speed / b.radius * dt;
        b.bob += dt;
        b.center += Vec3(sinf(b.bob * 0.05f), 0, cosf(b.bob * 0.04f)) * dt * 2;
        Vec3 np = b.center + Vec3(cosf(b.angle) * b.radius, sinf(b.bob * 0.4f) * 3, sinf(b.angle) * b.radius);
        Vec3 d = np - b.pos;
        if (Length(d) > 1e-3f) b.dir = Normalize(d + Vec3(0, 0, 0));
        b.pos = np;
        float flapRate = b.eagle ? (fmodf(b.bob, 9.0f) < 1.4f ? 9.0f : 0.0f) : 16.0f;
        b.flap += dt * flapRate;
        if (!b.eagle) b.flap += 0;
        if (b.eagle && g_rng.Chance(dt * 0.02f) && env.night < 0.5f && Distance(b.pos, cam.pos) < 250) g_audio.Play3D(SFX_EAGLE, b.pos, 0.6f, g_rng.Range(0.95f, 1.1f), 60);
    }
    birds.erase(std::remove_if(birds.begin(), birds.end(), [&](const Bird& b) { return DistanceXZ(b.pos, p) > 700; }), birds.end());
}

// ------------------------------------------------------------------ particles
void Game::EmitDust(const Vec3& p, float amount, const Vec3& tint) {
    int n = (int)(amount * 3 + g_rng.F());
    for (int i = 0; i < n; i++) {
        Particle q;
        q.pos = p + Vec3(g_rng.Range(-0.5f, 0.5f), 0.15f, g_rng.Range(-0.5f, 0.5f));
        q.vel = Vec3(g_rng.Range(-0.8f, 0.8f), g_rng.Range(0.3f, 1.0f), g_rng.Range(-0.8f, 0.8f)) + Vec3(env.windDir.x, 0, env.windDir.y) * env.wind;
        q.maxLife = g_rng.Range(1.6f, 3.2f); q.size = g_rng.Range(0.35f, 0.6f); q.grow = 0.9f; q.drag = 1.2f;
        q.color = Vec4(tint.x, tint.y, tint.z, 0.28f * amount + 0.08f); q.type = 1; q.additive = false; q.seed = g_rng.F();
        Emit(q);
    }
}

void Game::EmitMuzzle(const Vec3& p, const Vec3& dir) {
    Particle f; f.pos = p + dir * 0.15f; f.maxLife = 0.06f; f.size = 0.28f; f.color = Vec4(6.0f, 3.6f, 1.4f, 1); f.type = 0; f.additive = true;
    Emit(f);
    f.pos = p + dir * 0.35f; f.size = 0.16f; f.stretch = dir; f.stretchLen = 0.7f; f.type = 2; f.color = Vec4(5.0f, 3.0f, 1.0f, 1);
    Emit(f);
    for (int i = 0; i < 3; i++) {
        Particle s; s.pos = p + dir * 0.3f; s.vel = dir * g_rng.Range(1.0f, 3.0f) + Vec3(0, 0.4f, 0); s.maxLife = g_rng.Range(1.2f, 2.2f);
        s.size = 0.12f; s.grow = 0.6f; s.drag = 2.5f; s.color = Vec4(0.8f, 0.78f, 0.75f, 0.35f); s.type = 1; s.additive = false; s.seed = g_rng.F();
        Emit(s);
    }
}

void Game::EmitImpact(const Vec3& p, const Vec3& n, int kind) {
    Vec3 tint;
    int count = 6;
    switch (kind) {
    case 1: tint = Vec3(0.45f, 0.33f, 0.2f); break;
    case 2: tint = Vec3(0.35f, 0.04f, 0.03f); count = 5; break;
    case 3: tint = Vec3(0.75f, 0.82f, 0.88f); count = 10; break;
    case 4: tint = Vec3(0.55f, 0.5f, 0.45f); break;
    default: tint = Vec3(0.6f, 0.47f, 0.33f); break;
    }
    for (int i = 0; i < count; i++) {
        Particle q; q.pos = p + n * 0.05f;
        Vec3 r = Normalize(n * 1.2f + g_rng.InSphere());
        q.vel = r * g_rng.Range(1.0f, kind == 3 ? 6.0f : 3.0f) + (kind == 3 ? Vec3(0, 3, 0) : Vec3());
        q.maxLife = kind == 2 ? 0.6f : g_rng.Range(0.6f, 1.4f); q.size = kind == 3 ? 0.08f : g_rng.Range(0.1f, 0.25f); q.grow = kind == 2 ? 0.4f : 0.7f;
        q.drag = 2.0f; q.gravity = kind == 3 ? 9.0f : 1.5f;
        q.color = Vec4(tint.x, tint.y, tint.z, kind == 2 ? 0.7f : 0.55f); q.type = 1; q.additive = false; q.seed = g_rng.F();
        Emit(q);
    }
    if (kind == 4 || kind == 0) {
        Particle s; s.pos = p; s.vel = n * 4; s.maxLife = 0.12f; s.size = 0.03f; s.color = Vec4(4, 2.8f, 1.5f, 1); s.type = 2; s.stretch = n; s.stretchLen = 0.3f;
        if (kind == 4) Emit(s);
    }
}

void Game::UpdateParticles(float dt) {
    for (auto& q : particles) {
        q.life += dt;
        q.vel = q.vel * expf(-q.drag * dt);
        q.vel.y -= q.gravity * dt;
        q.pos += q.vel * dt;
        q.size += q.grow * dt;
    }
    particles.erase(std::remove_if(particles.begin(), particles.end(), [](const Particle& q) { return q.life >= q.maxLife; }), particles.end());
    if (dt <= 0) return;
    // campfires
    for (int idx : campfireProps) {
        const Prop& pr = g_world.props[idx];
        float d = Distance(pr.pos, cam.pos);
        if (d > 350) continue;
        if (g_rng.Chance(dt * 26)) {
            Particle f; f.pos = pr.pos + Vec3(g_rng.Range(-0.25f, 0.25f), 0.2f, g_rng.Range(-0.25f, 0.25f));
            f.vel = Vec3(g_rng.Range(-0.15f, 0.15f), g_rng.Range(0.9f, 1.6f), g_rng.Range(-0.15f, 0.15f));
            f.maxLife = g_rng.Range(0.4f, 0.8f); f.size = g_rng.Range(0.18f, 0.32f); f.grow = -0.25f;
            f.color = Vec4(4.5f, 1.8f, 0.45f, 1); f.type = 0; f.additive = true; f.seed = g_rng.F();
            Emit(f);
        }
        if (g_rng.Chance(dt * 5)) {
            Particle s; s.pos = pr.pos + Vec3(0, 1.0f, 0);
            s.vel = Vec3(env.windDir.x * env.wind * 0.6f, g_rng.Range(0.8f, 1.3f), env.windDir.y * env.wind * 0.6f);
            s.maxLife = g_rng.Range(4, 7); s.size = 0.3f; s.grow = 0.5f; s.drag = 0.2f;
            s.color = Vec4(0.45f, 0.43f, 0.42f, 0.22f); s.type = 1; s.additive = false; s.seed = g_rng.F();
            Emit(s);
        }
        if (g_rng.Chance(dt * 3)) {
            Particle e; e.pos = pr.pos + Vec3(0, 0.4f, 0); e.vel = Vec3(g_rng.Range(-0.5f, 0.5f), g_rng.Range(1.5f, 3.0f), g_rng.Range(-0.5f, 0.5f));
            e.maxLife = g_rng.Range(1.0f, 2.0f); e.size = 0.03f; e.color = Vec4(6, 2.5f, 0.6f, 1); e.type = 0; e.additive = true; e.drag = 0.5f;
            Emit(e);
        }
    }
    // snow: the high winter country turns grey skies and rain to snow; the story can call down a blizzard
    {
        float sl = g_world.SnowLine(cam.pos.x, cam.pos.z);
        float high = SmoothStep(sl - 40, sl + 40, cam.pos.y);
        float want = std::max(snowStorm, high * Saturate(env.rain * 1.6f + (env.cloudCover - 0.5f) * 1.6f));
        if (state == GS_TITLE) want = 0;
        env.snow = Approach(env.snow, want, 0.6f, dt);
        if (snowStorm > 0.05f && state != GS_TITLE) {   // a blizzard brings its own sky
            env.cloudTarget = std::max(env.cloudTarget, 0.7f + 0.28f * snowStorm); env.rainTarget = 0;
            env.cloudCover = Approach(env.cloudCover, env.cloudTarget, 0.4f, dt);
        }
    }
    if (env.snow > 0.02f) {
        int n = (int)(env.snow * 900 * dt + g_rng.F());
        Vec3 wind(env.windDir.x * (1.0f + snowStorm * 7), 0, env.windDir.y * (1.0f + snowStorm * 7));
        for (int i = 0; i < n; i++) {
            Particle f; f.pos = cam.pos + Vec3(g_rng.Range(-18, 18), g_rng.Range(-3, 12), g_rng.Range(-18, 18)) + cam.fwd * 7 - wind * 1.5f;
            f.vel = Vec3(g_rng.Range(-0.4f, 0.4f), -g_rng.Range(0.9f, 1.6f), g_rng.Range(-0.4f, 0.4f)) + wind;
            f.maxLife = g_rng.Range(3.0f, 5.0f); f.size = g_rng.Range(0.018f, 0.035f) * (1 + snowStorm * 0.4f);
            f.color = Vec4(0.95f, 0.97f, 1.0f, 0.85f); f.type = 5; f.additive = false; f.seed = g_rng.F(); f.drag = 0.2f;
            Emit(f);
        }
    }
    // rain (above the snow line it comes down as snow instead)
    float rainHere = env.rain * (1 - Saturate(env.snow * 2));
    if (rainHere > 0.05f && state != GS_TITLE) {
        int n = (int)(rainHere * 1100 * dt + g_rng.F());
        Vec3 wind(env.windDir.x * env.wind * 3, 0, env.windDir.y * env.wind * 3);
        for (int i = 0; i < n; i++) {
            Particle r; r.pos = cam.pos + Vec3(g_rng.Range(-22, 22), g_rng.Range(4, 16), g_rng.Range(-22, 22)) + cam.fwd * 10;
            r.vel = Vec3(0, -16, 0) + wind; r.maxLife = 1.1f; r.size = 0.012f; r.stretch = Normalize(r.vel); r.stretchLen = 0.7f;
            r.color = Vec4(0.6f, 0.65f, 0.7f, 0.35f); r.type = 3; r.additive = false;
            Emit(r);
        }
    }
    // fireflies at night, sunlit motes at golden hour
    if (env.night > 0.55f && env.rain < 0.2f && g_rng.Chance(dt * 6)) {
        Vec3 c = cam.pos + Vec3(g_rng.Range(-25, 25), 0, g_rng.Range(-25, 25));
        Vec4 bi = g_world.Biome(c.x, c.z);
        if (bi.y + bi.z > 0.5f) {
            c.y = g_world.Height(c.x, c.z) + g_rng.Range(0.4f, 2.0f);
            if (c.y > kWaterLevel) {
                Particle f; f.pos = c; f.vel = Vec3(g_rng.Range(-0.3f, 0.3f), g_rng.Range(-0.1f, 0.2f), g_rng.Range(-0.3f, 0.3f));
                f.maxLife = g_rng.Range(2, 4); f.size = 0.05f; f.color = Vec4(1.6f, 2.2f, 0.4f, 1); f.type = 0; f.additive = true; f.seed = g_rng.F();
                Emit(f);
            }
        }
    }
    if (env.night < 0.2f && env.sunDir.y < 0.25f && env.sunDir.y > 0 && g_rng.Chance(dt * 10)) {
        Particle m; m.pos = cam.pos + cam.fwd * g_rng.Range(3, 14) + Vec3(g_rng.Range(-6, 6), g_rng.Range(-1.5f, 2.5f), g_rng.Range(-6, 6));
        m.vel = Vec3(env.windDir.x, 0.05f, env.windDir.y) * (0.3f + env.wind * 0.5f);
        m.maxLife = g_rng.Range(3, 6); m.size = 0.015f; m.color = Vec4(1.2f, 0.95f, 0.6f, 0.6f); m.type = 0; m.additive = true;
        Emit(m);
    }
}

// ------------------------------------------------------------------ ambience
void Game::UpdateAmbience(float dt) {
    Vec3 p = state == GS_PLAY || state == GS_DEAD ? (pl.mounted ? horse.a.pose.pos : pl.pos) : cam.pos;
    float alt = p.y - kWaterLevel;
    g_audio.SetLoop(LOOP_WIND, Saturate(0.25f + env.wind * 0.35f + alt / 600 + env.gust * 0.2f + snowStorm * 0.6f));
    float water = 0;
    for (int k = 0; k < 8; k++) {
        float a = k * TAU / 8;
        for (float r : {10.0f, 30.0f, 60.0f}) {
            float x = p.x + sinf(a) * r, z = p.z + cosf(a) * r;
            if (g_world.Height(x, z) < kWaterLevel - 0.3f) { water = std::max(water, 1 - r / 75); break; }
        }
    }
    g_audio.SetLoop(LOOP_WATER, water * 0.8f);
    Vec4 bi = g_world.Biome(p.x, p.z);
    g_audio.SetLoop(LOOP_CRICKETS, Saturate(env.night * 1.4f - 0.3f) * (1 - env.rain) * Saturate(bi.y + bi.z + 0.3f) * 0.7f);
    g_audio.SetLoop(LOOP_RAIN, env.rain * (1 - Saturate(env.snow * 2)));
    float fire = 0;
    for (int idx : campfireProps) fire = std::max(fire, 1 - Distance(g_world.props[idx].pos, cam.pos) / 30);
    g_audio.SetLoop(LOOP_FIRE, Saturate(fire));
    // thunder in heavy rain
    thunderT -= dt;
    if (env.rain > 0.6f && thunderT < 0) {
        thunderT = g_rng.Range(15, 45);
        g_audio.Play(SFX_THUNDER, g_rng.Range(0.5f, 1.0f), g_rng.Range(0.85f, 1.1f));
        TempLight l; l.pos = cam.pos + Vec3(g_rng.Range(-300, 300), 300, g_rng.Range(-300, 300)); l.radius = 2000; l.life = 0.12f; l.color = Vec3(30, 32, 40);
        tempLights.push_back(l);
    }
    // songbirds by day
    birdTimer -= dt;
    if (birdTimer < 0) {
        birdTimer = g_rng.Range(4, 12);
        if (env.night < 0.3f && env.rain < 0.3f && bi.y + bi.z > 0.3f)
            g_audio.Play3D(g_rng.Chance(0.5f) ? SFX_BIRD1 : SFX_BIRD2, p + Vec3(g_rng.Range(-30, 30), 6, g_rng.Range(-30, 30)), 0.35f, g_rng.Range(0.9f, 1.2f), 20);
    }
    if (state == GS_PLAY) g_audio.SetMusic(combatT < 4 ? MUSIC_TENSION : MUSIC_CALM);
}

// ------------------------------------------------------------------ drawing
void Game::DrawActors() {
    Renderer& r = g_renderer;
    Vec3 cp = cam.pos;
    bool showPlayer = (state == GS_PLAY || state == GS_DEAD || state == GS_PHOTO) && !hidePlayer;
    DrawCoach();
    if (showPlayer) {
        float hd = Distance(horse.a.pose.pos, cp);
        Mat4 frame = g_chars.DrawQuadruped(r, SP_HORSE, horse.a.pose, horse.a.look, 0, nullptr, hd, false);
        HumanPose hp;
        hp.pos = pl.pos; hp.yaw = pl.yaw; hp.walkPhase = pl.walkPhase; hp.speed = pl.speed;
        hp.aiming = pl.aimBlend > 0.5f; hp.aimPitch = camPitch; hp.aimYaw = WrapAngle(camYaw - pl.yaw);
        hp.riding = pl.mounted; hp.rideBounce = 0; hp.weapon = pl.weapon; hp.recoil = pl.recoil; hp.crouch = pl.crouch ? 1.0f : 0.0f;
        if (pl.swimming) { hp.pos.y = kWaterLevel - 1.3f; hp.swim = 1; }
        if (state == GS_DEAD) hp.death = Saturate(deathT * 0.9f);
        hp.seed = 0.37f; hp.lean = pl.lean; hp.air = pl.air; hp.land = Sm01(pl.land);
        if (pl.reloadT > 0) hp.reload = Saturate(1 - pl.reloadT / (pl.weapon == 2 ? 2.3f : 1.7f));
        hp.hurt = Saturate((pl.hurtT - 0.55f) * 2.2f); hp.hurtSide = 1;
        // the head turns toward where the camera is looking (not past the shoulder)
        { float rel = WrapAngle(camYaw - pl.yaw); hp.look = fabsf(rel) < 1.7f && !pl.aiming ? rel : 0.0f; hp.lookPitch = Clamp(camPitch, -0.5f, 0.5f); }
        if (dialogT > 0 && talkTarget >= 0 && talkTarget < (int)npcs.size()) {   // face whoever is talking
            Vec3 d = npcs[talkTarget].pose.pos - pl.pos;
            hp.look = Clamp(WrapAngle(atan2f(d.x, d.z) - pl.yaw), -1.1f, 1.1f); hp.lookPitch = 0;
            hp.talk = DialogSpeakerIsPlayer() ? 0.8f : 0.0f;
        }
        float dd = Distance(pl.pos, cp);
        if (dd > 0.6f || pl.mounted) g_chars.DrawHuman(r, hp, pl.outfit, pl.hurtT > 0.8f ? (pl.hurtT - 0.8f) * 3 : 0, nullptr, dd, pl.mounted ? &frame : nullptr);
    }
    for (auto& n : npcs) {
        float d = Distance(n.pose.pos, cp);
        n.hits.clear();
        if (d > 420) continue;
        if (n.hasHorse) {
            Mat4 frame = g_chars.DrawQuadruped(r, SP_HORSE, n.horsePose, n.horseLook, 0, nullptr, Distance(n.horsePose.pos, cp), false);
            if (n.mounted) { g_chars.DrawHuman(r, n.pose, n.outfit, n.flash, d < 360 ? &n.hits : nullptr, d, &frame); continue; }
        }
        g_chars.DrawHuman(r, n.pose, n.outfit, n.flash, d < 360 ? &n.hits : nullptr, d);
    }
    for (auto& a : animals) {
        float d = Distance(a.pose.pos, cp);
        a.hits.clear();
        if (d > 480) continue;
        if (a.skinned) {
            HorseLook l = a.look; l.coat = Vec3(0.45f, 0.12f, 0.1f); l.mane = l.coat;
            g_chars.DrawQuadruped(r, a.sp, a.pose, l, 0, nullptr, d, false);
        } else g_chars.DrawQuadruped(r, a.sp, a.pose, a.look, a.flash, d < 400 ? &a.hits : nullptr, d, a.antlers);
    }
    for (auto& b : birds) {
        float d = Distance(b.pos, cp);
        if (d < 650) g_chars.DrawBird(r, b.pos, b.dir, b.flap, b.size, b.color, d);
    }
    // windmill blades
    if (g_world.windmillPropIndex >= 0) {
        const Prop& wm = g_world.props[g_world.windmillPropIndex];
        if (Distance(wm.pos, cp) < 2600) {
            DrawOpts o; o.material = MAT_METAL;
            r.Draw(g_world.m.windmillBlades, Mat4::RotationZ(windmillAngle) * Mat4::Translation(Vec3(0, 9.8f, -0.42f)) * wm.world, o);
        }
    }
    // lights: lamps and windows at night, campfires, transient flashes
    struct L { Vec3 p; float r; Vec3 c; float d; int zone = 0; };
    std::vector<L> ls;
    for (auto& t : tempLights) ls.push_back({t.pos, t.radius, t.color, 0});
    for (int idx : campfireProps) {
        const Prop& pr = g_world.props[idx];
        float d = Distance(pr.pos, cp);
        if (d > 300) continue;
        float flick = 0.8f + 0.2f * sinf(realTime * 13 + idx) * sinf(realTime * 7.3f + idx * 2);
        ls.push_back({pr.pos + Vec3(0, 0.8f, 0), 13, Vec3(6.0f, 2.6f, 0.8f) * flick * (0.4f + env.night), d});
    }
    if (env.night > 0.25f) {
        for (int idx : lampProps) {
            const Prop& pr = g_world.props[idx];
            float d = Distance(pr.pos, cp);
            if (d > 220) continue;
            // lantern pools: wide, warm and bright against the darker moonlit grade
            float fl = 0.93f + 0.07f * sinf(realTime * 9.0f + idx * 1.7f) * sinf(realTime * 4.1f + idx);
            ls.push_back({pr.world.TransformPoint(Vec3(0, 2.55f, 0.55f)), 15, Vec3(5.4f, 2.9f, 0.95f) * fl * Saturate((env.night - 0.25f) * 3), d, 2});
        }
    }
    // the walk-in building the camera or player is in (or the nearest one, so its doorway reads as a dark room)
    int act = g_world.InteriorAt(cp, 0.2f);
    if (act < 0) act = g_world.InteriorAt(pl.pos, 0.2f);
    if (act < 0) {
        float best = 30;
        for (size_t i = 0; i < g_world.interiors.size(); i++) {
            float d = Distance(g_world.interiors[i].pos, cp) - g_world.interiors[i].d * 0.5f;
            if (d < best) { best = d; act = (int)i; }
        }
    }
    activeInterior = act;
    {   // the eye opens up indoors by day (and settles a little under lamplight at night)
        bool camIn = g_world.InteriorAt(cp, 0.0f) >= 0;
        float want = camIn ? Lerp(2.4f, 0.8f, Saturate(env.night)) : 1.0f;
        static float lastT = 0; float rdt = Clamp(realTime - lastT, 0.0f, 0.1f); lastT = realTime;
        r.exposureMul += (want - r.exposureMul) * Saturate(rdt * 2.2f);
    }
    r.indoorB = Vec4(0, 0, 0, 0);
    if (act >= 0) {
        const Interior& in = g_world.interiors[act];
        r.indoorA = Vec4(in.pos.x, in.pos.z, cosf(in.yaw), sinf(in.yaw));
        r.indoorB = Vec4(in.w * 0.5f - in.s.wallT, in.d * 0.5f - in.s.wallT, in.pos.y, in.pos.y + in.ceil + 0.1f);
        r.indoorC = Vec4(in.s.doorHalf, in.s.doorTop, (float)in.s.sideWin, in.s.winSpacing);
        r.indoorD = Vec4(in.s.winHalf, in.s.winY0, in.s.winY1, in.s.ambient);
        const InteriorLayout L = GetInteriorLayout(in.type, in.w, in.d, in.h);
        int k = 0;
        for (const Furn& f : L.furn) {
            if (f.k == F_LAMP) {
                float fl = 0.95f + 0.05f * sinf(realTime * 8.3f + k * 2.1f) * sinf(realTime * 5.2f + k);
                Vec3 p = g_world.InteriorPoint(act, f.x, f.z); p.y = in.pos.y + in.ceil - 0.95f;
                ls.push_back({p, 8.5f, Vec3(1.8f, 0.92f, 0.34f) * fl, -1.0f - k, 1});
                k++;
            } else if (f.k == F_STOVE) {
                float fl = 0.8f + 0.2f * sinf(realTime * 11 + k) * sinf(realTime * 6.7f);
                Vec3 p = g_world.InteriorPoint(act, f.x, f.z); p.y = in.pos.y + in.s.floor + 0.4f;
                Vec3 fw = Vec3(sinf(in.yaw + f.yaw), 0, cosf(in.yaw + f.yaw));
                ls.push_back({p - fw * 0.5f, 3.0f, Vec3(0.9f, 0.34f, 0.08f) * fl, -0.5f, 1});
            }
        }
    }
    std::sort(ls.begin(), ls.end(), [](const L& a, const L& b) { return a.d < b.d; });
    for (size_t i = 0; i < ls.size() && i < 16; i++) r.AddLight(ls[i].p, ls[i].r, ls[i].c, ls[i].zone);
}

void Game::DrawParticles() {
    for (auto& q : particles) {
        float age = q.life / q.maxLife;
        float fade = q.type == 0 ? (1 - age) * Saturate(age * 8) : (q.type == 1 ? Saturate(age * 6) * (1 - age) : 1 - age * 0.3f);
        if (q.type == 0 && q.size < 0.07f && q.color.y > q.color.x) fade *= 0.5f + 0.5f * sinf(q.life * 5 + q.seed * 20);   // firefly blink
        ParticleGPU g;
        g.posSize = Vec4(q.pos, std::max(0.005f, q.size));
        g.color = Vec4(q.color.x, q.color.y, q.color.z, q.color.w * fade);
        g.dirLen = Vec4(q.stretch, q.stretchLen);
        g.params = Vec4(q.seed * TAU + q.life * 0.3f, (float)q.type, age, q.seed);
        g_renderer.AddParticle(g, q.additive);
    }
}

void Game::Draw() {
    if (state == GS_LOADING) return;
    windmillAngle += 0.016f * (0.8f + env.wind * 2.5f) * (state == GS_PHOTO ? 0 : 1);
    DrawActors();
    DrawParticles();
}
