// The law, the way the frontier remembers it: a crime only counts if somebody sees it. A witness runs
// for the sheriff (stop them, or stare them down with your iron, and it never happened); a lawman who
// sees it, or a witness who gets through, makes you WANTED. Lawmen ride in and search a red circle
// around where you were last seen: leave it and stay out of sight to slip away. The bounty sticks to
// your name until you pay it at the sheriff's office or the bounty board, and townsfolk who know your
// face will call the law on you again.
#include "Game.h"
#include "Interiors.h"

namespace {
u32 Parch(float a = 1) { return RGBA(0.94f, 0.86f, 0.72f, a); }
bool Lawful(const Npc& n) { return n.role == ROLE_TOWN || n.role == ROLE_SHERIFF || n.role == ROLE_LAWMAN; }
bool LawSide(const Npc& n) { return n.role == ROLE_SHERIFF || n.role == ROLE_LAWMAN; }
}

void Game::CrimeRobbery(Npc& v) { Crime(v, false, "Robbery", 25); }

void Game::Crime(Npc& v, bool killed, const char* whatOverride, int amountOverride) {
    const bool lawVictim = LawSide(v);
    int amount = killed ? (lawVictim ? 60 : 40) : (lawVictim ? 15 : 10);
    std::string what = killed ? (lawVictim ? "Murder of a lawman" : "Murder") : (lawVictim ? "Assaulting a lawman" : "Assault");
    if (whatOverride) { what = whatOverride; amount = amountOverride; }
    // everyone near enough to see or hear it scatters
    for (auto& o : npcs)
        if (o.role == ROLE_TOWN && !o.story && o.state != NS_DEAD && Distance(o.pose.pos, pl.pos) < 60) { o.state = NS_FLEE; o.timer = 10; }
    if (lawState == LAW_WANTED) {
        lawBounty += amount;
        lawCenter = pl.pos; lawUnseenT = 0; lawFlashT = 2.5f;
        lawSpawnT = std::min(lawSpawnT, 4.0f);
        Notify(what, Format("Bounty raised to $%d.", lawBounty), 3);
        return;
    }
    if (lawState == LAW_WITNESSED) {
        if (v.witness && killed) {   // silenced the witness: whatever they saw dies with them, unless someone sees this
            amount += lawPending;
            v.witness = false; lawState = LAW_CLEAN; lawPending = 0;
        } else { lawPending += amount; lawCrime = what; return; }
    }
    // who saw it? (within 45 m with a clear line, or close enough to hear and turn)
    Vec3 ph = PlayerHead();
    Npc* best = nullptr; float bestD = 1e9f; bool lawSaw = false;
    for (auto& o : npcs) {
        if (o.state == NS_DEAD || !Lawful(o) || o.story) continue;
        float d = Distance(o.pose.pos, pl.pos);
        if (d > 45) continue;
        bool sees = d < 12 || g_world.LineOfSight(o.pose.pos + Vec3(0, o.pose.sitting ? 1.1f : 1.6f, 0), ph);
        if (!sees) continue;
        if (LawSide(o)) lawSaw = true;
        else if (d < bestD) { bestD = d; best = &o; }
    }
    if (lawSaw) {
        lawBounty += amount;
        StartWanted(what);
        return;
    }
    if (!best) {
        Notify(what, "Unseen. Nobody saw it.", 3);
        return;
    }
    lawState = LAW_WITNESSED;
    lawPending = amount; lawCrime = what;
    lawWitnessT = 13; lawIntimidT = 0;
    best->witness = true;
    best->state = NS_FLEE; best->timer = 14; best->sitting = false;
    best->say = killed ? "Murder! Somebody fetch the law!" : "Help! Sheriff!"; best->sayT = 3;
    Notify("Witnessed", "Someone saw that and is running for the law.", 4);
    g_audio.Play(SFX_UI_MOVE, 0.6f);
}

void Game::StartWanted(const std::string& why) {
    bool fresh = lawState != LAW_WANTED;
    lawState = LAW_WANTED;
    lawCenter = pl.pos; lawUnseenT = 0; lawFlashT = 3;
    lawRadius = DistanceXZ(pl.pos, TownPoint(0, 0)) < 220 ? 170.0f : 120.0f;
    if (fresh) { lawSpawnT = 5; lawWave = 0; }
    for (auto& o : npcs) if (o.witness) o.witness = false;
    lawPending = 0;
    Notify("WANTED", (why.empty() ? std::string("") : why + ". ") + Format("$%d bounty. Lawmen are coming: leave the red circle and stay out of sight.", lawBounty), 6);
    g_audio.Play(SFX_CHIME, 0.7f, 0.6f);
}

void Game::EndWanted(bool escaped) {
    lawState = LAW_CLEAN; lawUnseenT = 0; lawRecogT = 0;
    for (auto& o : npcs) if (o.role == ROLE_LAWMAN && o.state != NS_DEAD) { o.state = NS_WANDER; o.pose.aiming = false; o.seesPlayer = false; }
    if (escaped) Notify("Escaped", Format("You lost the law. Your $%d bounty stands: pay it at the sheriff's office.", lawBounty), 6);
}

void Game::SpawnLawmen(int count) {
    Rng r((u32)(realTime * 1000) + lawWave * 77);
    Vec3 ph = PlayerHead();
    Vec3 focus = lawCenter;
    for (int i = 0; i < count; i++) {
        // somewhere 110-160 m out that the player can't see, on solid ground
        Vec3 p = focus;
        for (int tries = 0; tries < 16; tries++) {
            float a = r.Range(0, TAU), d = r.Range(110, 160);
            Vec3 q = focus + Vec3(sinf(a) * d, 0, cosf(a) * d);
            q.y = g_world.Height(q.x, q.z);
            if (q.y < kWaterLevel + 0.5f || g_world.Normal(q.x, q.z).y < 0.8f) continue;
            p = q;
            if (!g_world.LineOfSight(q + Vec3(0, 2.2f, 0), ph)) break;
        }
        if (p.x == focus.x && p.z == focus.z) continue;
        Npc n; n.role = ROLE_LAWMAN; n.state = NS_ALERT; n.camp = -1;
        n.outfit = RandomOutfit(r, ROLE_SHERIFF);
        n.outfit.beard = r.Chance(0.5f); n.outfit.hatStyle = r.Int(0, 2);
        n.name = "Lawman";
        n.pose.pos = p; n.home = p; n.target = focus;
        n.pose.weapon = r.Chance(0.55f) ? 2 : 1; n.ammo = n.pose.weapon == 2 ? 8 : 6;
        n.accuracy = 0.32f + 0.04f * std::min(lawWave, 4);
        n.hp = n.maxHp = 110;
        n.hasHorse = n.mounted = true;
        n.horsePose.pos = p; n.horsePose.yaw = atan2f(focus.x - p.x, focus.z - p.z); n.horsePose.saddled = true;
        static const Vec3 coats[] = {{0.36f, 0.2f, 0.1f}, {0.12f, 0.09f, 0.07f}, {0.5f, 0.42f, 0.32f}, {0.26f, 0.13f, 0.06f}};
        n.horseLook.coat = coats[r.Int(0, 3)]; n.horseLook.mane = n.horseLook.coat * 0.4f; n.horseLook.blaze = r.Chance(0.4f);
        n.pose.yaw = n.horsePose.yaw;
        n.timer = r.Range(0, 1);
        npcs.push_back(n);
    }
    lawWave++;
}

void Game::UpdateLawman(Npc& n, float dt, float dist) {
    if (n.state == NS_DEAD) {
        if (n.mounted) {   // thrown from the saddle: the horse stays where it stopped
            n.mounted = false; n.pose.riding = false;
            n.pose.pos = n.horsePose.pos + Vec3(cosf(n.horsePose.yaw) * 1.1f, 0, -sinf(n.horsePose.yaw) * 1.1f);
            n.pose.pos.y = g_world.FloorHeight(n.pose.pos.x, n.pose.pos.z);
            n.horsePose.speed = 0;
        }
        UpdateOutlaw(n, dt, dist);
        return;
    }
    Vec3 head = n.pose.pos + Vec3(0, n.mounted ? 2.4f : 1.6f, 0), ph = PlayerHead();
    n.losTimer -= dt;
    if (n.losTimer < 0) {
        n.losTimer = 0.35f;
        float range = env.night > 0.5f ? 55.0f : 95.0f;
        if (pl.crouch && !pl.mounted) range *= 0.65f;
        n.seesPlayer = lawState == LAW_WANTED && state == GS_PLAY && dist < range && g_world.LineOfSight(head, ph);
    }
    if (n.seesPlayer) { lawSeen = true; n.lostT = 0; } else n.lostT += dt;

    // standing down: ride (or walk) away and be gone
    if (lawState != LAW_WANTED) {
        n.pose.aiming = false;
        Vec3 away = n.pose.pos - pl.pos; away.y = 0;
        Vec3 dir = Normalize(away + Vec3(0.001f, 0, 0));
        float sp = n.mounted ? 6.5f : 2.0f;
        n.vel = Approach(n.vel, dir * sp, 4, dt);
        if (!n.mounted) {
            MoveGround(n.pose.pos, n.vel, dt, 0.4f);
            if (Length(n.vel) > 0.3f) n.pose.yaw += WrapAngle(atan2f(n.vel.x, n.vel.z) - n.pose.yaw) * Saturate(dt * 6);
            return;
        }
    }

    if (n.mounted) {
        Vec3 goal = n.seesPlayer ? pl.pos : lawCenter;
        float dg = DistanceXZ(n.pose.pos, goal);
        if (lawState == LAW_WANTED && (dg < 20 || (n.seesPlayer && dist < 32))) {
            // swing down beside the horse and fight on foot
            n.mounted = false; n.pose.riding = false;
            n.pose.pos = n.horsePose.pos + Vec3(-cosf(n.horsePose.yaw) * 1.2f, 0, sinf(n.horsePose.yaw) * 1.2f);
            g_world.Collide(n.pose.pos, 0.4f);
            n.pose.pos.y = g_world.FloorHeight(n.pose.pos.x, n.pose.pos.z);
            n.horsePose.speed = 0; n.vel = Vec3();
            n.state = n.seesPlayer ? NS_COMBAT : NS_ALERT; n.timer = 0;
            return;
        }
        Vec3 to = goal - n.pose.pos; to.y = 0;
        float want = atan2f(to.x, to.z);
        if (lawState != LAW_WANTED) want = atan2f(n.vel.x, n.vel.z);
        n.horsePose.yaw += WrapAngle(want - n.horsePose.yaw) * Saturate(dt * 2.5f);
        float speedWant = lawState != LAW_WANTED ? 6.5f : (dg > 45 ? 10.5f : 5.0f);
        n.horsePose.speed = Approach(n.horsePose.speed, speedWant, 4, dt);
        Vec3 fwd(sinf(n.horsePose.yaw), 0, cosf(n.horsePose.yaw));
        Vec3 np = n.horsePose.pos + fwd * n.horsePose.speed * dt;
        Vec3 before = np;
        g_world.Collide(np, 0.85f);
        if (DistanceXZ(before, np) > 0.01f) n.horsePose.yaw += dt * 1.5f;   // slide round obstacles
        np.y = g_world.FloorHeight(np.x, np.z);
        if (np.y < kWaterLevel - 0.8f) { np = n.horsePose.pos; n.horsePose.yaw += dt * 2; }
        n.horsePose.pos.x = np.x; n.horsePose.pos.z = np.z;
        n.horsePose.pos.y = Approach(n.horsePose.pos.y, np.y, 20, dt);
        n.horsePose.phase += dt * (0.55f + n.horsePose.speed * 0.105f);
        float hf = g_world.Height(np.x + fwd.x * 1.2f, np.z + fwd.z * 1.2f), hb = g_world.Height(np.x - fwd.x * 1.2f, np.z - fwd.z * 1.2f);
        n.horsePose.pitch = Approach(n.horsePose.pitch, -atan2f(hf - hb, 2.4f), 6, dt);
        n.pose.pos = n.horsePose.pos; n.pose.yaw = n.horsePose.yaw;
        n.pose.riding = true; n.pose.aiming = false; n.vel = fwd * n.horsePose.speed;
        if (lawState != LAW_WANTED) n.vel = fwd * 6.5f;
        return;
    }
    n.pose.riding = false;
    if (n.seesPlayer && n.state != NS_COMBAT) { n.state = NS_COMBAT; n.timer = 0; n.say = "There! Stop right there!"; n.sayT = 2.5f; }
    if (n.state == NS_COMBAT && n.lostT > 4) { n.state = NS_ALERT; n.timer = 0; }
    if (n.state == NS_COMBAT) { UpdateOutlaw(n, dt, dist); return; }
    // searching: work through the circle around where the player was last seen
    n.pose.aiming = false;
    n.timer -= dt;
    if (n.timer < 0 || DistanceXZ(n.pose.pos, n.target) < 2) {
        n.timer = g_rng.Range(4, 8);
        n.target = RandomLandPoint(lawCenter, 0, std::min(40.0f, lawRadius * 0.4f));
    }
    Vec3 to = n.target - n.pose.pos; to.y = 0;
    float len = Length(to);
    n.vel = Approach(n.vel, len > 0.3f ? to / len * 3.4f : Vec3(), 6, dt);
    MoveGround(n.pose.pos, n.vel, dt, 0.4f);
    if (Length(n.vel) > 0.3f) n.pose.yaw += WrapAngle(atan2f(n.vel.x, n.vel.z) - n.pose.yaw) * Saturate(dt * 6);
}

void Game::UpdateLaw(float dt) {
    lawFlashT = std::max(0.0f, lawFlashT - dt);
    Vec3 p = pl.mounted ? horse.a.pose.pos : pl.pos;
    if (lawState == LAW_WITNESSED) {
        Npc* w = nullptr;
        for (auto& o : npcs) if (o.witness) { w = &o; break; }
        if (!w || w->state == NS_DEAD) {
            if (w) w->witness = false;
            lawState = LAW_CLEAN; lawPending = 0;
            Notify("Witness silenced", "Nobody's left to tell it.", 3);
        } else {
            w->state = NS_FLEE; w->timer = std::max(w->timer, 1.0f);
            // staring them down: aim at a witness up close and they'll swear they saw nothing
            Vec3 wh = w->pose.pos + Vec3(0, 1.4f, 0);
            float dw = Distance(wh, cam.pos);
            Vec3 to = (wh - cam.pos) / std::max(dw, 0.01f);
            bool covering = pl.aimBlend > 0.5f && dw < 28 && Dot(to, cam.fwd) > 0.985f;
            lawIntimidT = covering ? lawIntimidT + dt : std::max(0.0f, lawIntimidT - dt * 0.5f);
            if (covering) { w->vel = w->vel * (1 - Saturate(dt * 6)); w->timer = 1.0f; }
            if (lawIntimidT > 1.6f) {
                w->witness = false; w->state = NS_FLEE; w->timer = 6;
                w->say = "I didn't see nothin'! I swear it!"; w->sayT = 3;
                lawState = LAW_CLEAN; lawPending = 0; lawIntimidT = 0;
                Notify("Intimidated", "They won't talk.", 3);
            } else if (!covering) {
                lawWitnessT -= dt;
                if (lawWitnessT <= 0) {
                    w->witness = false;
                    w->say = "That's them, Sheriff!"; w->sayT = 3;
                    lawBounty += lawPending;
                    StartWanted(lawCrime + " reported");
                }
            }
        }
    } else if (lawState == LAW_WANTED) {
        if (lawSeen) { lawCenter = Lerp(lawCenter, p, Saturate(dt * 3)); lawUnseenT = 0; }
        else lawUnseenT += dt;
        lawSeen = false;
        bool outside = DistanceXZ(p, lawCenter) > lawRadius;
        if (outside && lawUnseenT > 6) EndWanted(true);
        int alive = 0;
        for (auto& o : npcs) if (o.role == ROLE_LAWMAN && o.state != NS_DEAD) alive++;
        int cap = 3 + std::min(5, lawBounty / 30);
        lawSpawnT -= dt;
        if (lawSpawnT <= 0 && lawState == LAW_WANTED) {
            if (alive < cap) SpawnLawmen(std::min(3, cap - alive));
            lawSpawnT = alive == 0 ? 14 : 28;
        }
    } else if (lawBounty > 0 && state == GS_PLAY) {
        // known faces: linger in town with a price on your head and someone will place you
        bool watched = false;
        int in = g_world.InteriorAt(p, 0.3f);
        bool atLaw = in >= 0 && g_world.interiors[in].type == INT_SHERIFF;   // walked in to settle up
        if (!atLaw && DistanceXZ(p, TownPoint(-64, -8.2f)) < 5) atLaw = true;
        if (!atLaw && DistanceXZ(p, TownPoint(0, 0)) < 200 && !(pl.crouch && !pl.mounted)) {
            for (auto& o : npcs) {
                if (o.state == NS_DEAD || !Lawful(o) || o.story) continue;
                float d = Distance(o.pose.pos, p);
                if (d < (LawSide(o) ? 24.0f : 10.0f) && g_world.LineOfSight(o.pose.pos + Vec3(0, 1.6f, 0), PlayerHead())) { watched = true; break; }
            }
        }
        lawRecogT = watched ? lawRecogT + dt : std::max(0.0f, lawRecogT - dt * 0.6f);
        if (lawRecogT > 4.5f) { lawRecogT = 0; StartWanted("Recognized"); }
    }
    // tidy up: lawmen who have stood down and ridden off, and old bodies
    if (dialogT <= 0) {
        npcs.erase(std::remove_if(npcs.begin(), npcs.end(), [&](const Npc& o) {
            if (o.role != ROLE_LAWMAN) return false;
            if (o.state == NS_DEAD) return o.deadTime > 90 && Distance(o.pose.pos, p) > 60;
            return lawState != LAW_WANTED && Distance(o.pose.pos, p) > 150;
        }), npcs.end());
    }
}

void Game::LawOnDeath() {
    if (lawState == LAW_WITNESSED) { for (auto& o : npcs) o.witness = false; lawState = LAW_CLEAN; lawPending = 0; }
    if (lawState != LAW_WANTED) return;
    int paid = std::min(pl.money, lawBounty);
    pl.money -= paid; lawBounty -= paid;
    EndWanted(false);
    npcs.erase(std::remove_if(npcs.begin(), npcs.end(), [](const Npc& o) { return o.role == ROLE_LAWMAN; }), npcs.end());
    Notify("The law collected", lawBounty > 0 ? Format("They took $%d. $%d is still owed.", paid, lawBounty) : Format("They took $%d from your pockets. Your name is clear.", paid), 6);
}

void Game::PayBounty() {
    if (lawBounty <= 0) return;
    if (pl.money < lawBounty) { Notify("Not enough money", Format("Your bounty is $%d.", lawBounty), 3); return; }
    pl.money -= lawBounty;
    Notify("Bounty paid", Format("$%d paid. Your name is clear.", lawBounty), 4);
    lawBounty = 0; lawRecogT = 0;
    g_audio.Play(SFX_CHIME, 0.6f);
}

void Game::DrawLawHud() {
    Ui& u = g_ui;
    float cx = u.w * 0.5f, y = u.S(78);
    float pulse = 0.75f + 0.25f * sinf(realTime * 6);
    if (lawState == LAW_WITNESSED) {
        u.Text("WITNESSED", cx, y, u.S(30), RGBA(0.95f, 0.72f, 0.3f, 0.95f), ALIGN_CENTER, FONT_TITLE);
        float k = Saturate(lawWitnessT / 13);
        u.Rect(cx - u.S(90), y + u.S(38), u.S(180), u.S(3), Parch(0.2f));
        u.Rect(cx - u.S(90), y + u.S(38), u.S(180) * k, u.S(3), RGBA(0.95f, 0.72f, 0.3f, 0.9f));
        if (lawIntimidT > 0.05f) u.Text("Hold your aim...", cx, y + u.S(48), u.S(18), Parch(0.75f), ALIGN_CENTER);
        // mark the witness
        for (auto& o : npcs) {
            if (!o.witness) continue;
            Vec3 hp = o.pose.pos + Vec3(0, 2.25f, 0);
            Vec2 sp;
            if (cam.Project(hp, u.w, u.h, sp)) {
                float s = u.S(9);
                u.Circle(sp.x, sp.y, s + u.S(2), RGBA(0, 0, 0, 0.5f));
                u.Circle(sp.x, sp.y, s, RGBA(0.95f, 0.72f, 0.3f, pulse));
                u.Text("!", sp.x, sp.y - u.S(13), u.S(22), RGBA(0.1f, 0.05f, 0.02f, 1), ALIGN_CENTER, FONT_BODY, false);
            }
        }
    } else if (lawState == LAW_WANTED) {
        u32 red = RGBA(0.86f, 0.16f, 0.12f, lawFlashT > 0 ? pulse : 0.95f);
        u.Text("WANTED", cx, y, u.S(36), red, ALIGN_CENTER, FONT_TITLE);
        u.Text(Format("$%d BOUNTY", lawBounty), cx, y + u.S(42), u.S(20), RGBA(0.95f, 0.85f, 0.8f, 0.9f), ALIGN_CENTER);
        Vec3 p = pl.mounted ? horse.a.pose.pos : pl.pos;
        bool outside = DistanceXZ(p, lawCenter) > lawRadius;
        const char* sub = lawUnseenT < 0.5f ? "Lawmen have eyes on you" : (outside ? "Out of the search area: stay hidden" : "Searching: leave the red circle");
        u.Text(sub, cx, y + u.S(66), u.S(18), Parch(0.7f), ALIGN_CENTER);
        if (outside && lawUnseenT > 0.5f) {
            float k = Saturate(lawUnseenT / 6);
            u.Rect(cx - u.S(90), y + u.S(90), u.S(180), u.S(3), Parch(0.2f));
            u.Rect(cx - u.S(90), y + u.S(90), u.S(180) * k, u.S(3), Parch(0.85f));
        }
    } else if (lawBounty > 0) {
        u.Text(Format("BOUNTY $%d", lawBounty), cx, y + u.S(2), u.S(18), RGBA(0.86f, 0.25f, 0.18f, 0.85f), ALIGN_CENTER);
        if (lawRecogT > 0.1f) {
            u.Text("Someone is recognizing you", cx, y + u.S(26), u.S(22), RGBA(0.95f, 0.72f, 0.3f, 0.9f), ALIGN_CENTER);
            u.Rect(cx - u.S(80), y + u.S(54), u.S(160), u.S(3), Parch(0.2f));
            u.Rect(cx - u.S(80), y + u.S(54), u.S(160) * Saturate(lawRecogT / 4.5f), u.S(3), RGBA(0.95f, 0.72f, 0.3f, 0.9f));
        }
    }
}
