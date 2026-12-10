// Life on the trail: random encounters on the roads (a robbery in progress, a snakebit traveller),
// bounty hunters who come for you while there's a price on your head, the stagecoach between towns,
// the bond with your horse, and townsfolk passing the time of day with each other.
#include "Game.h"
#include "Interiors.h"

namespace {
Input& Inp() { return g_platform.in; }
std::string Pick(std::initializer_list<std::string> l) { return *(l.begin() + g_rng.Int(0, (int)l.size() - 1)); }
const int kBondXP[] = {0, 0, 120, 320, 700};   // xp to reach bond level 1..4
}

// ------------------------------------------------------------------ encounters
// Outlaws holding up a traveller on the road ahead. Kill them and the traveller pays you back.
void Game::SpawnRobberyEncounter(const Vec3& at) {
    Rng r((u32)(realTime * 1000) + 17);
    int id = ++encounterSeq;
    Npc v; v.role = ROLE_TOWN; v.state = NS_IDLE; v.enc = id;
    v.outfit = RandomOutfit(r, ROLE_TOWN);
    v.pose.pos = at; v.home = at; v.target = at;
    v.hp = v.maxHp = 60; v.handsUp = 1; v.handsUpT = 1e6f;
    InitNpcPersona(v, r); v.mood = 2; v.town = -1;
    v.say = "Help! Please, somebody!"; v.sayT = 4;
    npcs.push_back(v);
    for (int i = 0; i < 2 + (r.Chance(0.4f) ? 1 : 0); i++) {
        Npc n; n.role = ROLE_OUTLAW; n.camp = -3; n.enc = id;
        n.outfit = RandomOutfit(r, ROLE_OUTLAW); n.outfit.hasBandana = true;
        float a = r.Range(0, TAU);
        Vec3 p = at + Vec3(sinf(a) * r.Range(3, 5), 0, cosf(a) * r.Range(3, 5));
        p.y = g_world.Height(p.x, p.z);
        n.pose.pos = p; n.home = p; n.target = p;
        n.pose.yaw = atan2f(at.x - p.x, at.z - p.z);
        n.state = NS_IDLE; n.accuracy = r.Range(0.25f, 0.35f); n.pose.weapon = 1; n.pose.aiming = true;
        n.ammo = 6; n.fireCd = r.Range(1.0f, 2.0f);
        if (i == 0) { n.say = Pick({"Empty them pockets!", "Hand it over, old man!", "Nobody's comin' to help you!"}); n.sayT = 4; }
        npcs.push_back(n);
    }
}

// A traveller sitting by the road, bitten by a rattler: a health tonic saves them.
void Game::SpawnSnakebiteEncounter(const Vec3& at) {
    Rng r((u32)(realTime * 1000) + 29);
    Npc v; v.role = ROLE_TOWN; v.state = NS_IDLE; v.enc = ++encounterSeq; v.encKind = 2;
    v.outfit = RandomOutfit(r, ROLE_TOWN);
    v.pose.pos = at; v.home = at; v.target = at;
    v.hp = v.maxHp = 60; v.staff = true; v.postSit = true; v.sitting = true; v.homeYaw = r.Range(0, TAU);
    InitNpcPersona(v, r); v.town = -1;
    v.say = "Snake got me! Help!"; v.sayT = 4;
    npcs.push_back(v);
}

// Bounty hunters ride in from out of sight while you carry a bounty. They're not lawmen: shooting
// them is self-defence.
void Game::SpawnBountyHunters() {
    Rng r((u32)(realTime * 1000) + 41);
    Vec3 ph = PlayerHead(), c = pl.mounted ? horse.a.pose.pos : pl.pos;
    int count = lawBounty >= 80 ? 3 : 2;
    for (int i = 0; i < count; i++) {
        Vec3 p = c;
        for (int tries = 0; tries < 16; tries++) {
            float a = r.Range(0, TAU), d = r.Range(120, 170);
            Vec3 q = c + Vec3(sinf(a) * d, 0, cosf(a) * d);
            q.y = g_world.Height(q.x, q.z);
            if (q.y < kWaterLevel + 0.5f || g_world.Normal(q.x, q.z).y < 0.8f) continue;
            p = q;
            if (!g_world.LineOfSight(q + Vec3(0, 2.2f, 0), ph)) break;
        }
        if (p.x == c.x && p.z == c.z) continue;
        Npc n; n.role = ROLE_OUTLAW; n.camp = -4; n.hunter = true; n.state = NS_ALERT;
        n.outfit = RandomOutfit(r, ROLE_OUTLAW); n.outfit.hasBandana = false; n.outfit.hatStyle = r.Int(0, 2);
        n.name = "Bounty hunter";
        n.pose.pos = p; n.home = p; n.target = c;
        n.pose.weapon = r.Chance(0.5f) ? 2 : 1; n.ammo = n.pose.weapon == 2 ? 8 : 6;
        n.accuracy = 0.34f; n.hp = n.maxHp = 120;
        n.hasHorse = n.mounted = true;
        n.horsePose.pos = p; n.horsePose.yaw = atan2f(c.x - p.x, c.z - p.z); n.horsePose.saddled = true;
        static const Vec3 coats[] = {{0.2f, 0.12f, 0.07f}, {0.08f, 0.07f, 0.06f}, {0.55f, 0.47f, 0.36f}};
        n.horseLook.coat = coats[r.Int(0, 2)]; n.horseLook.mane = n.horseLook.coat * 0.4f;
        n.pose.yaw = n.horsePose.yaw;
        npcs.push_back(n);
    }
    Notify("Bounty hunters", Format("Riders are after the $%d on your head.", lawBounty), 4);
    g_audio.Play(SFX_COCK, 0.6f, 0.85f);
}

// mounted bounty hunter: ride at the player, swing down within range and fight as an outlaw
void Game::UpdateHunter(Npc& n, float dt, float dist) {
    Vec3 goal = pl.mounted ? horse.a.pose.pos : pl.pos;
    if (dist < 30 || n.hp < n.maxHp) {
        n.mounted = false; n.pose.riding = false;
        n.pose.pos = n.horsePose.pos + Vec3(-cosf(n.horsePose.yaw) * 1.2f, 0, sinf(n.horsePose.yaw) * 1.2f);
        g_world.Collide(n.pose.pos, 0.4f);
        n.pose.pos.y = g_world.FloorHeight(n.pose.pos.x, n.pose.pos.z);
        n.horsePose.speed = 0; n.vel = Vec3();
        n.state = NS_COMBAT; n.seesPlayer = true; n.timer = 0;
        n.say = Pick({"Dead or alive, they said. Your pick.", "Easy money, this one.", "Come quiet or come draped over a saddle!"}); n.sayT = 3;
        return;
    }
    Vec3 to = goal - n.horsePose.pos; to.y = 0;
    n.horsePose.yaw += WrapAngle(atan2f(to.x, to.z) - n.horsePose.yaw) * Saturate(dt * 2.5f);
    n.horsePose.speed = Approach(n.horsePose.speed, 10.5f, 4, dt);
    Vec3 fwd(sinf(n.horsePose.yaw), 0, cosf(n.horsePose.yaw));
    Vec3 np = n.horsePose.pos + fwd * n.horsePose.speed * dt, before = np;
    g_world.Collide(np, 0.85f);
    if (DistanceXZ(before, np) > 0.01f) n.horsePose.yaw += dt * 1.5f;
    np.y = g_world.FloorHeight(np.x, np.z);
    if (np.y < kWaterLevel - 0.8f) { np = n.horsePose.pos; n.horsePose.yaw += dt * 2; }
    n.horsePose.pos.x = np.x; n.horsePose.pos.z = np.z;
    n.horsePose.pos.y = Approach(n.horsePose.pos.y, np.y, 20, dt);
    n.horsePose.phase += dt * (0.55f + n.horsePose.speed * 0.105f);
    float hf = g_world.Height(np.x + fwd.x * 1.2f, np.z + fwd.z * 1.2f), hb = g_world.Height(np.x - fwd.x * 1.2f, np.z - fwd.z * 1.2f);
    n.horsePose.pitch = Approach(n.horsePose.pitch, -atan2f(hf - hb, 2.4f), 6, dt);
    n.pose.pos = n.horsePose.pos; n.pose.yaw = n.horsePose.yaw;
    n.pose.riding = true; n.pose.aiming = false; n.vel = fwd * n.horsePose.speed;
}

void Game::UpdateEncounters(float dt) {
    if (state != GS_PLAY || cutActive || chapter == 1) return;
    Vec3 p = pl.mounted ? horse.a.pose.pos : pl.pos;
    // ---- encounters in progress
    for (auto& v : npcs) {
        if (!v.enc || v.role != ROLE_TOWN || v.state == NS_DEAD) continue;
        float d = Distance(v.pose.pos, p);
        if (v.encKind == 0) {   // robbery: the robbers turn on you when you get close or start shooting
            int alive = 0;
            for (auto& o : npcs)
                if (o.enc == v.enc && o.role == ROLE_OUTLAW && o.state != NS_DEAD) {
                    alive++;
                    if (o.state == NS_IDLE) {
                        o.pose.aiming = true; o.vel = Vec3();
                        o.pose.yaw += WrapAngle(atan2f(v.pose.pos.x - o.pose.pos.x, v.pose.pos.z - o.pose.pos.z) - o.pose.yaw) * Saturate(dt * 4);
                        if (d < 32 || combatT < 1) { o.state = NS_COMBAT; o.seesPlayer = true; o.timer = 0; }
                    }
                }
            if (alive == 0 && !v.encDone) {
                v.encDone = true; v.handsUp = 0; v.handsUpT = 0;
                int cash = g_rng.Int(12, 30);
                pl.money += cash;
                NpcSay(v, Pick({"Thank the Lord! Here, take this, it's all I got.", "You saved my hide, stranger. Take this.", "I owe you my life. Please, take it."}), 0.8f);
                Notify("Stranger saved", Format("They gave you $%d.", cash), 4);
                g_audio.Play(SFX_CASH, 0.6f);
                v.encT = 20;
            }
        } else if (v.encKind == 2 && !v.encDone) {   // snakebite: help with a tonic
            if (v.sayT <= 0 && d < 30) { v.say = Pick({"Please... snake bite...", "Help me, mister!", "My leg... I can't walk..."}); v.sayT = 3.5f; }
            if (!pl.mounted && d < 2.6f && talkPrompt.empty()) {
                talkPrompt = pl.tonics > 0 ? "[G] Give a health tonic" : "Needs a health tonic (buy at a general store)";
                if (pl.tonics > 0 && Inp().Pressed('G')) {
                    pl.tonics--; v.encDone = true; v.encT = 25;
                    PlayerSays("Here. Drink this, quick.");
                    int cash = g_rng.Int(15, 40);
                    pl.money += cash;
                    std::string extra;
                    if (g_rng.Chance(0.5f)) { pl.horseTonics++; extra = " and a horse reviver"; }
                    NpcSay(v, Pick({"Bless you. I'd be dead out here.", "Feelin' better already. Take this for your trouble.", "You're a good soul, mister."}), 1.0f);
                    Notify("Stranger helped", Format("They gave you $%d%s.", cash, extra.c_str()), 4);
                    g_audio.Play(SFX_CASH, 0.6f);
                }
            }
        }
        if (v.encDone) {
            v.encT -= dt;
            if (v.encT <= 0 && v.staff) { v.staff = false; v.postSit = false; v.sitting = false; v.state = NS_WANDER; v.town = g_world.NearestTown(v.pose.pos); }
        }
    }
    // tidy up encounters left far behind
    npcs.erase(std::remove_if(npcs.begin(), npcs.end(), [&](const Npc& n) {
        return dialogT <= 0 && (n.enc || n.hunter) && Distance(n.pose.pos, p) > 450 && !n.story;
    }), npcs.end());

    // ---- start a new one: on a road, away from towns and camps
    encounterTimer -= dt;
    bool busy = combatT < 30 || lawState != LAW_CLEAN;
    for (auto& n : npcs) if (n.enc || n.hunter) { if (n.state != NS_DEAD) busy = true; }
    if (encounterTimer < 0) {
        encounterTimer = 25;
        Vec4 bi = g_world.Biome(p.x, p.z);
        bool farFromCamps = true;
        for (auto& c : camps) if (DistanceXZ(p, g_world.places[c.place].pos) < 350) farFromCamps = false;
        if (!busy && bi.w > 0.4f && g_world.TownOf(p, 250) < 0 && farFromCamps) {
            Vec3 fwd = pl.mounted ? YawToDir(horse.a.pose.yaw) : YawToDir(pl.yaw), side(fwd.z, 0, -fwd.x);
            Vec3 at = p + fwd * g_rng.Range(110, 150) + side * g_rng.Range(-6, 6);
            at.y = g_world.Height(at.x, at.z);
            if (at.y > kWaterLevel + 1 && g_world.Normal(at.x, at.z).y > 0.85f) {
                if (g_rng.Chance(0.55f)) SpawnRobberyEncounter(at); else SpawnSnakebiteEncounter(at);
                encounterTimer = g_rng.Range(240, 420);
            }
        }
    }
    // ---- bounty hunters
    hunterTimer -= dt;
    if (hunterTimer < 0) {
        hunterTimer = 30;
        bool huntersOut = false;
        for (auto& n : npcs) if (n.hunter && n.state != NS_DEAD) huntersOut = true;
        if (!huntersOut && lawBounty >= 25 && lawState == LAW_CLEAN && g_world.TownOf(p, 120) < 0 && combatT > 60 && g_rng.Chance(0.35f)) {
            SpawnBountyHunters();
            hunterTimer = g_rng.Range(360, 600);
        }
    }
    UpdateHorseBond(dt);
}

// ------------------------------------------------------------------ the stagecoach
void Game::TakeStagecoach(int t) {
    const Town& T = g_world.towns[t];
    float dist = DistanceXZ(pl.pos, T.center);
    float hours = std::max(1.0f, dist / 2400.0f * 3.0f);
    screen = SCR_NONE;
    env.timeOfDay += hours;
    while (env.timeOfDay >= 24) { env.timeOfDay -= 24; env.day++; }
    env.Recompute();
    Vec3 A(cosf(T.yaw), 0, -sinf(T.yaw));
    float along = Dot(T.stable - T.center, A);
    pl.pos = g_world.TownAt(t, along + 1.5f, -4.0f); pl.pos.y = g_world.FloorHeight(pl.pos.x, pl.pos.z); pl.vel = Vec3(); pl.mounted = false;
    pl.yaw = atan2f(T.center.x - pl.pos.x, T.center.z - pl.pos.z);
    horse.a.pose.pos = g_world.TownAt(t, along - 2.5f, -3.0f); horse.a.pose.yaw = pl.yaw; horse.speed = 0; horse.called = false;
    camYaw = pl.yaw; camSmoothTarget = PlayerHead(); camSmoothYPrev = camSmoothTarget.y; camPullD = 0;
    for (auto& pc : g_world.places) if (pc.name == T.name) pc.discovered = true;
    fadeIn = 1.4f;
    Notify(T.name, Format("The stagecoach rolls in. %s, day %d. %s followed behind.", env.ClockString(), env.day, horse.name.c_str()), 5);
}

// ------------------------------------------------------------------ your horse
void Game::UpdateHorseBond(float dt) {
    horse.brushT = std::max(0.0f, horse.brushT - dt);
    if (pl.mounted && horse.speed > 4) AddHorseBond(dt * 0.08f);
    // on foot beside your horse: brush or pat
    if (!pl.mounted && talkPrompt.empty() && screen == SCR_NONE && Distance(pl.pos, horse.a.pose.pos) < 2.6f) {
        talkPrompt = horse.brushT <= 0 ? "[B] Brush " + horse.name : "[B] Pat " + horse.name;
        if (Inp().Pressed('B')) {
            if (horse.brushT <= 0) {
                horse.brushT = 240; horse.stamina = 100; AddHorseBond(30);
                PlayerSays(Pick({"There you go. Good girl.", "Look at you, all shined up.", "Easy now. That's better."}));
            } else {
                AddHorseBond(2);
                PlayerSays(Pick({"Good girl.", "That's my girl.", "Easy, " + horse.name + "."}));
            }
            g_audio.Play3D(SFX_SNORT, horse.a.pose.pos, 0.5f);
        }
    }
}

void Game::AddHorseBond(float xp) {
    if (horse.bond >= 4) return;
    horse.bondXP += xp;
    if (horse.bondXP >= kBondXP[horse.bond + 1]) {
        horse.bond++;
        Notify("Horse bond level " + std::to_string(horse.bond), horse.name + Pick({" trusts you more. More stamina, faster recovery.", " is warming to you. She'll run harder for you now."}), 4);
        g_audio.Play(SFX_CHIME, 0.5f, 1.1f);
    }
}

// ------------------------------------------------------------------ townsfolk talking among themselves
void Game::UpdateTownChatter(float dt) {
    chatterTimer -= dt;
    if (chatterTimer > 0) return;
    chatterTimer = 1.5f;
    Vec3 p = pl.pos;
    for (size_t i = 0; i < npcs.size(); i++) {
        Npc& a = npcs[i];
        if (a.role != ROLE_TOWN || a.staff || a.story || a.enc || a.state != NS_WANDER || a.chatT > 0 || a.handsUp > 0) continue;
        if (Distance(a.pose.pos, p) > 60) continue;
        for (size_t j = i + 1; j < npcs.size(); j++) {
            Npc& b = npcs[j];
            if (b.role != ROLE_TOWN || b.staff || b.story || b.enc || b.state != NS_WANDER || b.chatT > 0 || b.handsUp > 0) continue;
            if (DistanceXZ(a.pose.pos, b.pose.pos) > 3.5f || g_rng.Chance(0.6f)) continue;
            a.chatT = b.chatT = g_rng.Range(9, 14);
            a.chatAt = b.pose.pos; b.chatAt = a.pose.pos;
            a.chatTurn = 0.3f; b.chatTurn = 2.4f;
            break;
        }
    }
}

std::string Game::SmallTalk(const Npc& n, bool opener) {
    if (opener) return Pick({"How's the family?", "Weather's turnin', I reckon.", "You hear about the stagecoach?", "Prices at the store, I tell ya.", "Seen the new fella in town?",
                             "Sheriff looks tired lately.", "Your boy still workin' the mine?", "Rain'd do us good.", "Saw a wolf out by the creek.", "Heard the railroad men are back."});
    (void)n;
    return Pick({"Can't complain.", "Don't get me started.", "Ain't that the truth.", "Lord, I know it.", "You don't say!", "Heard somethin' like that.",
                 "Mm-hm.", "Well, I'll be.", "That's what I keep sayin'.", "Hah! Ain't that somethin'."});
}
