// Sundown Ridge main story: six chapters told through cinematic conversations,
// built on the open-world systems (camps, bounties, hunting, vistas).
#include "Game.h"

namespace {
const char* kPlayerName = "Eli Calder";
enum StoryId { ST_SHERIFF = 1, ST_MARTHA = 2, ST_ORTEGA = 3, ST_GUS = 6 };
enum StoryCamp { CAMP_RAIDERS = -3, CAMP_STORY = -4 };
const char* kRoman[] = {"", "I", "II", "III", "IV", "V", "VI"};
const char* kTitles[] = {"", "A Stranger in Harlow's Rest", "Smoke at Calloway Farm", "The Gunsmith's Bargain", "Rattler's Den", "Fires on the Horizon",
                         "Sundown at Dry Creek"};
DialogLine L(const char* who, const char* text) { DialogLine d; d.speaker = who; d.text = text; d.player = false; return d; }
DialogLine P(const char* text) { DialogLine d; d.speaker = kPlayerName; d.text = text; d.player = true; return d; }
}

int Game::PlaceIndex(const char* name) const {
    for (size_t i = 0; i < g_world.places.size(); i++) if (g_world.places[i].name == name) return (int)i;
    return -1;
}

int Game::FindStoryNpc(int id) const {
    for (size_t i = 0; i < npcs.size(); i++) if (npcs[i].story == id && npcs[i].state != NS_DEAD) return (int)i;
    return -1;
}

static Vec3 PlacePos(int i) { return i >= 0 ? g_world.places[i].pos : g_world.townCenter; }

// ------------------------------------------------------------------ chapters
void Game::StoryStart() {
    chapter = 0; stage = 0;
    StoryChapter(1);
}

void Game::StoryChapter(int c) {
    chapter = c; stage = 0;
    cardT = 0;
    if (c >= 1 && c <= 6) { cardKicker = std::string("CHAPTER ") + kRoman[c]; cardTitle = kTitles[c]; }
    g_audio.Play(SFX_CHIME, 0.7f, 0.8f);
    switch (c) {
    case 4: {   // Silas Vane holds the deputy at Rattler's Den
        if (bounties.size() > 0 && bounties[0].status < 2) { bounties[0].status = 1; activeBounty = 0; }
        if (!camps.empty()) {
            npcs.erase(std::remove_if(npcs.begin(), npcs.end(), [](const Npc& n) { return n.camp == 0; }), npcs.end());
            camps[0].cleared = false; camps[0].spawned = false; camps[0].respawnAt = 0;
        }
        break;
    }
    case 6: {   // ride in at sundown
        if (env.timeOfDay > 5.5f && env.timeOfDay < 16.8f) {
            env.timeOfDay = 17.4f; env.Recompute(); fadeIn = 1;
            Notify("Hours later", "The sun sinks toward the western peaks.", 4);
        }
        if (bounties.size() > 4 && bounties[4].status < 2) { bounties[4].status = 1; activeBounty = 4; }
        if (camps.size() > 4) {
            npcs.erase(std::remove_if(npcs.begin(), npcs.end(), [](const Npc& n) { return n.camp == 4; }), npcs.end());
            camps[4].cleared = false; camps[4].spawned = false; camps[4].respawnAt = 0;
        }
        break;
    }
    case 7:
        cardKicker = "THE END"; cardTitle = "Sundown Ridge";
        Notify("Thank you for playing", "The frontier is still yours: bounties, hunting and a dozen vistas wait out there.", 10);
        g_audio.SetMusic(MUSIC_CALM);
        break;
    default: break;
    }
    StoryRefresh();
}

void Game::StoryRefresh() {
    hasObjective = chapter >= 1 && chapter <= 6;
    auto npcPos = [&](int id, const Vec3& fallback) { int i = FindStoryNpc(id); return i >= 0 ? npcs[i].pose.pos : fallback; };
    switch (chapter) {
    case 1: objective = "Speak with Sheriff Cole"; objectivePos = npcPos(ST_SHERIFF, TownPoint(-60, -5.8f)); break;
    case 2: {
        Vec3 farm = PlacePos(PlaceIndex("Calloway Farm"));
        if (stage == 0) { objective = "Ride to Calloway Farm"; objectivePos = farm; }
        else if (stage == 1) { objective = "Drive off the raiders"; objectivePos = farm; }
        else { objective = "Talk to Martha Calloway"; objectivePos = npcPos(ST_MARTHA, farm); }
        break;
    }
    case 3:
        if (stage == 0) { objective = "Find Gus Whitaker at the gunsmith"; objectivePos = TownPoint(30, 8.4f); }
        else if (stage == 1) {
            objective = "Hunt a deer and take its pelt";
            // a herd grazing on the prairie east of town
            Vec3 c = RandomLandPoint(TownPoint(150, 0) + YawToDir(g_world.townYaw + PI * 0.5f) * 140, 0, 60);
            objectivePos = c;
            bool any = false;
            for (auto& a : animals) if (a.sp == SP_DEER && a.state != AS_DEAD && DistanceXZ(a.pose.pos, c) < 250) any = true;
            if (!any) SpawnHerd(SP_DEER, c, 4);
        } else { objective = "Bring the deer pelt to Gus Whitaker"; objectivePos = TownPoint(30, 8.4f); }
        break;
    case 4: {
        Vec3 den = camps.empty() ? g_world.townCenter : g_world.places[camps[0].place].pos;
        if (stage == 0) { objective = "Rescue Deputy Ortega at Rattler's Den"; objectivePos = den; }
        else { objective = "Free Deputy Ortega"; objectivePos = npcPos(ST_ORTEGA, den); }
        break;
    }
    case 5: objective = "Scout Dry Creek from Sunset Mesa"; objectivePos = PlacePos(PlaceIndex("Sunset Mesa")); break;
    case 6:
        if (stage == 0) { objective = "Bring Tobias Reed to justice at Dry Creek Camp"; objectivePos = camps.size() > 4 ? g_world.places[camps[4].place].pos : g_world.townCenter; }
        else { objective = "Return to Sheriff Cole"; objectivePos = npcPos(ST_SHERIFF, TownPoint(-60, -5.8f)); }
        break;
    default: objective.clear(); break;
    }
    if (hasObjective) SetWaypoint(objectivePos);
}

void Game::StoryOnRespawn() {
    if (chapter == 2 && stage == 1) {
        npcs.erase(std::remove_if(npcs.begin(), npcs.end(), [](const Npc& n) { return n.camp == CAMP_RAIDERS; }), npcs.end());
        stage = 0;
    }
    dialogT = 0; talkTarget = -1; talkStory = 0;
    StoryRefresh();
}

// ------------------------------------------------------------------ story characters
void Game::StoryEnsureNpcs() {
    Rng r(9001);
    auto spawn = [&](int id, const char* name, const Vec3& at, float yaw, bool sit, NpcRole role, const Outfit& o) {
        Npc n; n.role = role; n.state = NS_IDLE; n.story = id; n.name = name; n.outfit = o;
        n.pose.pos = at; n.pose.pos.y = g_world.Height(at.x, at.z); n.home = n.pose.pos; n.target = n.pose.pos;
        n.pose.yaw = yaw; n.sitting = sit; n.hp = n.maxHp = 150; n.camp = CAMP_STORY;
        npcs.push_back(n);
    };
    if (FindStoryNpc(ST_SHERIFF) < 0) {
        Outfit o = RandomOutfit(r, ROLE_SHERIFF);
        spawn(ST_SHERIFF, "Sheriff Abel Cole", TownPoint(-60, -5.8f), g_world.townYaw + PI, false, ROLE_SHERIFF, o);
        npcs.back().say = "Board's got fresh paper on it, friend."; npcs.back().camp = -1;
    }
    if (FindStoryNpc(ST_GUS) < 0) {
        Outfit o = RandomOutfit(r, ROLE_TOWN);
        o.body = 2; o.beard = true; o.hasCoat = false; o.shirt = Vec3(0.55f, 0.47f, 0.36f); o.hasHat = true; o.hatStyle = 1; o.hair = Vec3(0.45f, 0.43f, 0.40f);
        Vec3 at = TownPoint(30, 8.4f), street = TownPoint(30, 0);
        spawn(ST_GUS, "Gus Whitaker", at, atan2f(street.x - at.x, street.z - at.z), false, ROLE_TOWN, o);
    }
    if (chapter == 2 && FindStoryNpc(ST_MARTHA) < 0) {
        int fi = PlaceIndex("Calloway Farm");
        Vec3 at = PlacePos(fi) + Vec3(5, 0, 4);
        g_world.Collide(at, 0.5f);
        Outfit o = RandomOutfit(r, ROLE_TOWN);
        o.body = 1; o.beard = false; o.stubble = 0; o.hasCoat = true; o.coat = Vec3(0.30f, 0.12f, 0.10f); o.hasHat = false; o.hair = Vec3(0.30f, 0.17f, 0.08f);
        spawn(ST_MARTHA, "Martha Calloway", at, 0, stage < 2, ROLE_TOWN, o);
    }
    if (chapter == 4 && FindStoryNpc(ST_ORTEGA) < 0 && !camps.empty()) {
        Vec3 at = g_world.places[camps[0].place].pos + Vec3(-6, 0, 3);
        g_world.Collide(at, 0.5f);
        Outfit o = RandomOutfit(r, ROLE_TOWN);
        o.body = 0; o.beard = false; o.stubble = 0.6f; o.hasCoat = true; o.coat = Vec3(0.20f, 0.17f, 0.13f); o.hasHat = false;
        spawn(ST_ORTEGA, "Deputy Sam Ortega", at, 0.5f, stage == 0, ROLE_TOWN, o);
    }
}

void Game::UpdateStoryNpc(Npc& n, float dt, float dist) {
    n.pose.weapon = 0;
    if (n.state == NS_DEAD) { n.pose.death = std::min(1.0f, n.pose.death + dt * 0.95f); n.deadTime += dt; n.vel = Vec3(); return; }
    n.pose.sitting = n.sitting;
    n.vel = Approach(n.vel, Vec3(), 8, dt);
    if (DistanceXZ(n.pose.pos, n.home) > 0.8f && !n.sitting) {   // drift back to their spot
        Vec3 to = n.home - n.pose.pos; to.y = 0;
        n.vel = Normalize(to) * 1.3f;
        MoveGround(n.pose.pos, n.vel, dt, 0.35f);
    }
    if (dist < 9 && state == GS_PLAY) {
        Vec3 p = pl.mounted ? horse.a.pose.pos : pl.pos;
        float want = atan2f(p.x - n.pose.pos.x, p.z - n.pose.pos.z);
        if (!n.sitting) n.pose.yaw += WrapAngle(want - n.pose.yaw) * Saturate(dt * 4);
        n.pose.look = WrapAngle(want - n.pose.yaw);
    } else n.pose.look = 0;
}

bool Game::StoryCanTalk(const Npc& n) const {
    switch (n.story) {
    case ST_SHERIFF: return (chapter == 1 && stage == 0) || (chapter == 6 && stage == 1);
    case ST_MARTHA: return chapter == 2 && stage == 2;
    case ST_GUS: return chapter == 3 && (stage == 0 || stage == 2);
    case ST_ORTEGA: return chapter == 4 && stage == 1;
    default: return false;
    }
}

void Game::StartDialog(const std::vector<DialogLine>& lines, int npcIndex, int doneEvent) {
    dialog = lines;
    for (auto& d : dialog) d.dur = 1.8f + d.text.size() * 0.055f;
    dialogIdx = 0; dialogT = 0.001f; dialogEvent = doneEvent;
    talkTarget = npcIndex; talkStory = npcIndex >= 0 ? npcs[npcIndex].story : 0;
    pl.vel = Vec3(); pl.aiming = false; pl.crouch = false; pl.steadyActive = false; cinematic = false;
}

void Game::StoryTalk(int i) {
    const Npc& n = npcs[i];
    const char* cole = "Sheriff Cole";
    const char* martha = "Martha Calloway";
    const char* gus = "Gus Whitaker";
    const char* ortega = "Deputy Ortega";
    if (n.story == ST_SHERIFF && chapter == 1) {
        StartDialog({L(cole, "You'd be the rider folks saw coming down the ridge road. You got a name?"),
                     P("Eli Calder. Just passing through."),
                     L(cole, "Nobody just passes through Harlow's Rest. Not since the Vane gang moved into these hills."),
                     L(cole, "They robbed the stage last week and shot the driver. My deputy rode out after them two days ago. Never came back."),
                     P("Sounds like you need more than a tin star, Sheriff."),
                     L(cole, "I need a gun hand. There's smoke rising out past the river, toward the Calloway place."),
                     L(cole, "Ride out there and see what's what. Here's twenty dollars for the trouble. There's more if you live.")},
                    i, 10);
    } else if (n.story == ST_SHERIFF && chapter == 6) {
        StartDialog({L(cole, "Ortega made it back. Said you were fool enough to ride into Dry Creek alone."),
                     P("Reed won't be robbing any banks."),
                     L(cole, "No. No, he won't. The reward's yours, and the town's adding a hundred on top. Harlow's Rest owes you, Calder."),
                     L(cole, "Town could use a man like you. Pin on a star. Stay a while."),
                     P("Maybe someday. That country out there's still wide, Sheriff. I'd like to see the rest of it."),
                     L(cole, "Then ride careful. And come on back when the board fills up again.")},
                    i, 60);
    } else if (n.story == ST_MARTHA) {
        StartDialog({L(martha, "Lord above... I thought they'd come back to finish us."),
                     P("Are you hurt, ma'am?"),
                     L(martha, "Not where it shows. Ezra Blackwood put the torch to our barn. Said it was a message from Silas Vane."),
                     L(martha, "They had a lawman with them. Young fella, hands tied, a star on his coat."),
                     P("Deputy Ortega. Where did they take him?"),
                     L(martha, "South, to Rattler's Den. There's a dozen of them up there, with rifles. You'll want better than that revolver."),
                     L(martha, "Gus Whitaker, the gunsmith in town, owed my husband a favour. Tell him Martha sent you.")},
                    i, 20);
    } else if (n.story == ST_GUS && stage == 0) {
        StartDialog({L(gus, "Martha Calloway sent you? Then you're about to do something foolish."),
                     P("I'm going after the Vane gang at Rattler's Den."),
                     L(gus, "Foolish, like I said. Here. Lever-action, forty-four. She shoots true if you lead your mark."),
                     L(gus, "I'll want something back. Wolves took two of my mules and my larder's bare. Bring me a fresh deer pelt."),
                     L(gus, "There's a herd grazing on the prairie east of town. Get your practice on deer before you try it on men.")},
                    i, 30);
    } else if (n.story == ST_GUS && stage == 2) {
        StartDialog({L(gus, "Clean shot, clean skinning. You've done this before."),
                     P("Once or twice."),
                     L(gus, "Keep the rifle. And Calder, Silas Vane's no fool. Take the high ground and don't let them flank you.")},
                    i, 31);
    } else if (n.story == ST_ORTEGA) {
        StartDialog({L(ortega, "Took you long enough, whoever you are."),
                     P("Eli Calder. Sheriff Cole sent me. Hold still."),
                     L(ortega, "Vane was only hired muscle. The man paying him is Tobias Reed. Two-Gun Reed."),
                     L(ortega, "They mean to hit the Harlow bank. Reed's whole crew is camped at Dry Creek, out west."),
                     P("How many?"),
                     L(ortega, "More than you and me. Climb Sunset Mesa, you'll see their fires from up there. Scout it before you ride in."),
                     L(ortega, "I'll make my own way back to town. Go.")},
                    i, 40);
    }
}

void Game::StoryEvent(int id) {
    switch (id) {
    case 10: pl.money += 20; g_audio.Play(SFX_CASH, 0.6f); StoryChapter(2); break;
    case 20: StoryChapter(3); break;
    case 30:
        if (!pl.hasRifle) { pl.hasRifle = true; pl.rifleClip = 8; }
        pl.rifleAmmo += 16; pl.weapon = 2;
        g_audio.Play(SFX_COCK, 0.6f, 0.8f);
        Notify("Lever-Action Rifle", "Press 2 or scroll to switch weapons. Hunting: crouch (C) to get close, then aim.", 7);
        stage = 1; storyPelts = pl.pelts[SP_DEER];
        StoryRefresh();
        break;
    case 31: pl.pelts[SP_DEER] = std::max(0, pl.pelts[SP_DEER] - 1); pl.money += 12; g_audio.Play(SFX_CASH, 0.6f); StoryChapter(4); break;
    case 40: {
        int o = FindStoryNpc(ST_ORTEGA);
        if (o >= 0) { npcs[o].sitting = false; npcs[o].home = TownPoint(-56, -7.5f); }
        StoryChapter(5);
        break;
    }
    case 50: StoryChapter(6); break;
    case 60: pl.money += 100; g_audio.Play(SFX_CASH, 0.8f); StoryChapter(7); break;
    default: break;
    }
}

// ------------------------------------------------------------------ per-frame
void Game::StoryUpdate(float dt, float realDt) {
    if (cardT >= 0) { cardT += realDt; if (cardT > (chapter == 7 ? 9.0f : 7.0f)) cardT = -1; }
    storyTimer -= realDt;
    if (storyTimer <= 0) { storyTimer = 1.0f; if (chapter >= 1) StoryEnsureNpcs(); }

    // conversation
    if (dialogT > 0) {
        if (talkStory) talkTarget = FindStoryNpc(talkStory);
        for (auto& n : npcs) n.talking = false;
        dialogT += realDt;
        Input& in = g_platform.in;
        bool skip = dialogT > 0.4f && (in.Pressed('E') || in.Pressed(VK_SPACE) || in.Pressed(VK_RETURN) || in.MousePressed(0) || in.PadPressed(PAD_A | PAD_Y));
        if (dialogIdx < dialog.size() && (skip || dialogT > dialog[dialogIdx].dur)) { dialogIdx++; dialogT = 0.001f; }
        if (dialogIdx >= dialog.size()) {
            dialogT = 0; int ev = dialogEvent; dialogEvent = 0; talkTarget = -1; talkStory = 0;
            StoryEvent(ev);
            return;
        }
        if (talkTarget >= 0) {
            Npc& n = npcs[talkTarget];
            n.talking = !dialog[dialogIdx].player;
            n.vel = Vec3();
            if (!pl.mounted) {   // turn to face each other
                float want = atan2f(n.pose.pos.x - pl.pos.x, n.pose.pos.z - pl.pos.z);
                pl.yaw += WrapAngle(want - pl.yaw) * Saturate(realDt * 5);
                if (!n.sitting) n.pose.yaw += WrapAngle(want + PI - n.pose.yaw) * Saturate(realDt * 5);
            }
        }
        return;
    }
    if (state != GS_PLAY || chapter < 1 || chapter > 6) return;
    Vec3 p = pl.mounted ? horse.a.pose.pos : pl.pos;
    switch (chapter) {
    case 2: {
        Vec3 farm = PlacePos(PlaceIndex("Calloway Farm"));
        if (stage == 0 && DistanceXZ(p, farm) < 150) {
            Rng r((u32)(realTime * 100) + 31);
            for (int i = 0; i < 4; i++) {
                Npc n; n.role = ROLE_OUTLAW; n.camp = CAMP_RAIDERS; n.state = NS_WANDER;
                n.outfit = RandomOutfit(r, ROLE_OUTLAW); n.outfit.hasBandana = true;
                Vec3 q = RandomLandPoint(farm, 6, 22);
                n.pose.pos = q; n.home = q; n.target = q; n.pose.yaw = r.Range(0, TAU);
                n.accuracy = 0.28f; n.pose.weapon = i == 0 ? 2 : 1; n.ammo = n.pose.weapon == 2 ? 8 : 6; n.fireCd = r.Range(1.5f, 2.5f); n.timer = r.Range(1, 4);
                if (i == 0) { n.say = "Burn it all, boys!"; n.sayT = 3.5f; }
                npcs.push_back(n);
            }
            int m = FindStoryNpc(ST_MARTHA);
            if (m >= 0) { npcs[m].say = "Help! Somebody help us!"; npcs[m].sayT = 4; }
            stage = 1; StoryRefresh();
            Notify("Calloway Farm", "Raiders are torching the homestead.", 4);
        } else if (stage == 1) {
            int alive = 0; bool fighting = false;
            for (auto& n : npcs) if (n.camp == CAMP_RAIDERS && n.state != NS_DEAD) { alive++; if (n.state == NS_COMBAT) fighting = true; }
            if (fighting) for (auto& n : npcs) if (n.camp == CAMP_RAIDERS && n.state != NS_DEAD && n.state != NS_COMBAT) { n.state = NS_COMBAT; n.sitting = false; }
            std::string want = alive > 0 ? Format("Drive off the raiders (%d left)", alive) : "Talk to Martha Calloway";
            if (alive == 0) {
                int m = FindStoryNpc(ST_MARTHA);
                if (m >= 0) npcs[m].sitting = false;
                stage = 2; StoryRefresh();
                Notify("The raiders are dead", "See to Martha Calloway.", 4);
                g_audio.Play(SFX_CHIME, 0.6f);
            } else objective = want;
        }
        break;
    }
    case 3:
        if (stage == 1 && pl.pelts[SP_DEER] > storyPelts) { stage = 2; StoryRefresh(); Notify("Deer pelt", "Take it to Gus Whitaker at the gunsmith.", 4); }
        break;
    case 4:
        if (stage == 0 && !camps.empty() && camps[0].cleared) { stage = 1; StoryRefresh(); Notify("Rattler's Den is quiet", "Cut Deputy Ortega loose.", 4); }
        break;
    case 5: {
        int vi = PlaceIndex("Sunset Mesa");
        Vec3 v = PlacePos(vi);
        float d = DistanceXZ(p, v);
        if (vistaPlace < 0 && d < 30 && (vi < 0 || g_world.places[vi].discovered || d < 10)) {
            StartDialog({P("There. Smoke over Dry Creek. A big camp, and horses enough for twenty men."),
                         P("Reed will be right in the middle of it. Best go in at sundown, with the light at my back.")},
                        -1, 50);
        }
        break;
    }
    case 6:
        if (stage == 0 && bounties.size() > 4 && bounties[4].status >= 2) {
            stage = 1; StoryRefresh();
            Notify("Two-Gun Reed is dead", "Ride back to Harlow's Rest and tell Sheriff Cole.", 6);
        }
        break;
    default: break;
    }
}
