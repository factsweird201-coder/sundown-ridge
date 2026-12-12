// Sundown Ridge main story: ten chapters, from a blizzard on the Sawtooth Pass down to Harlow's Rest,
// after the stolen Express silver to Copper Gulch, to Hollis's widow at Elk Pass, and back up the mountain
// in the spring. Told through cutscenes (Cutscene.cpp) and conversations,
// on top of the open-world systems (camps, bounties, hunting, vistas).
#include "Game.h"

namespace {
const char* kPlayerName = "Eli Calder";
enum StoryCamp { CAMP_RAIDERS = -3, CAMP_STORY = -4 };
enum StoryFlag { F_WRECK = 1, F_DEN_CUT = 2, F_REED_CUT = 4, F_WOLVES = 8, F_VANE_LINE = 16, F_HAINES_LINE = 32 };
constexpr int kHainesCamp = 2;   // Buzzard Rock, out past Copper Gulch
const char* kRoman[] = {"", "I", "II", "III", "IV", "V", "VI", "VII", "VIII", "IX", "X"};
const char* kTitles[] = {"", "Whiteout", "A Stranger in Harlow's Rest", "Smoke at Calloway Farm", "The Gunsmith's Bargain", "Rattler's Den",
                         "Fires on the Horizon", "Sundown at Dry Creek", "The Express Box", "Ruthie", "Spring Thaw"};
DialogLine L(const char* who, const char* text) { DialogLine d; d.speaker = who; d.text = text; d.player = false; return d; }
DialogLine P(const char* text) { DialogLine d; d.speaker = kPlayerName; d.text = text; d.player = true; return d; }
Vec3 MoseOutside() {
    const Vec3 front = YawToDir(g_world.tannerYaw + PI), side(cosf(g_world.tannerYaw), 0, -sinf(g_world.tannerYaw));
    Vec3 p = g_world.tannerCabin + front * 4.6f + side * 1.6f;
    p.y = g_world.Height(p.x, p.z);
    return p;
}
// Hattie Bloom on the boardwalk outside the assay office in Copper Gulch; Ruth Pratt at her gate in Elk Pass
Vec3 TownSpot(int t, float along, float side) {
    if (t >= (int)g_world.towns.size()) t = 0;
    return g_world.TownAt(t, along, side);
}
float FaceStreet(int t, float along, const Vec3& at) {
    if (t >= (int)g_world.towns.size()) t = 0;
    Vec3 st = g_world.TownAt(t, along, 0);
    return atan2f(st.x - at.x, st.z - at.z);
}
Vec3 HattieSpot() { return TownSpot(2, -34, 10.4f); }
Vec3 RuthSpot() { return TownSpot(1, 22, -10.4f); }
Vec3 MuleSpot() {
    const Vec3 front = YawToDir(g_world.tannerYaw + PI), side(cosf(g_world.tannerYaw), 0, -sinf(g_world.tannerYaw));
    Vec3 p = g_world.tannerCabin - side * 5.6f + front * 1.4f;
    p.y = g_world.Height(p.x, p.z);
    return p;
}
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

Vec3 Game::JuniperSpot() const { return RoadAt(0.665f * g_world.passLength, 30.0f); }

// ------------------------------------------------------------------ chapters
void Game::StoryStart() {
    chapter = 1; stage = 0; storyFlags = 0;
    hasObjective = false; objective.clear();
    CutOpening();
}

void Game::StorySkipPrologue() {
    if (cutActive) EndCutscene();
    dialogT = 0; dialogIdx = 0; talkTarget = -1; talkStory = 0;
    ClearActors();
    animals.erase(std::remove_if(animals.begin(), animals.end(), [](const Animal& a) { return a.herd == TAG_DUCHESS || a.herd == TAG_DEADHORSE; }), animals.end());
    SetWreckVisible(true);
    hidePlayer = false; horseLost = false; snowStorm = 0; env.snow = 0;
    env.timeOfDay = 15.8f; env.cloudCover = env.cloudTarget = 0.3f; env.Recompute();
    pl.pos = g_world.spawnPoint; pl.pos.y = g_world.Height(pl.pos.x, pl.pos.z);
    Vec3 toTown = g_world.townCenter - pl.pos;
    pl.yaw = atan2f(toTown.x, toTown.z); pl.mounted = false; pl.vel = Vec3();
    horse.a.pose.pos = pl.pos + Vec3(cosf(pl.yaw) * 3.0f, 0, -sinf(pl.yaw) * 3.0f);
    horse.a.pose.pos.y = g_world.Height(horse.a.pose.pos.x, horse.a.pose.pos.z);
    horse.a.pose.yaw = pl.yaw; horse.speed = 0;
    StartPlaying();
    StoryChapter(2);
}

void Game::StoryChapter(int c) {
    chapter = c; stage = 0;
    cardT = 0;
    if (c >= 1 && c < kFinalChapter) { cardKicker = std::string("CHAPTER ") + kRoman[c]; cardTitle = kTitles[c]; }
    g_audio.Play(SFX_CHIME, 0.7f, 0.8f);
    switch (c) {
    case 5: {   // Silas Vane holds the deputy at Rattler's Den
        if (bounties.size() > 0 && bounties[0].status < 2) { bounties[0].status = 1; activeBounty = 0; }
        if (!camps.empty()) {
            npcs.erase(std::remove_if(npcs.begin(), npcs.end(), [](const Npc& n) { return n.camp == 0; }), npcs.end());
            camps[0].cleared = false; camps[0].spawned = false; camps[0].respawnAt = 0;
        }
        break;
    }
    case 7: {   // ride in at sundown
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
    case 8:   // after the Express silver: Cutter Haines and the last of Vane's crew hold Buzzard Rock
        if ((int)camps.size() > kHainesCamp) {
            npcs.erase(std::remove_if(npcs.begin(), npcs.end(), [](const Npc& n) { return n.camp == kHainesCamp; }), npcs.end());
            camps[kHainesCamp].cleared = false; camps[kHainesCamp].spawned = false; camps[kHainesCamp].respawnAt = 0;
        }
        storyFlags &= ~F_HAINES_LINE;
        break;
    case 9:
        Notify("Hollis's watch", "Still ticking. Elk Pass is at the foot of the high road, north of Harlow's Rest.", 7);
        break;
    case 10:
        Notify("Spring", "The snow is going off the high country. Somebody up on the Sawtooth is owed a visit.", 7);
        break;
    case kFinalChapter:
        cardKicker = "THE END"; cardTitle = "Sundown Ridge";
        Notify("Thank you for playing", "The frontier is still yours: seven towns, bounties, hunting and twenty vistas wait out there.", 10);
        g_audio.SetMusic(MUSIC_CALM);
        break;
    default: break;
    }
    StoryRefresh();
}

void Game::StoryRefresh() {
    hasObjective = chapter >= 1 && chapter < kFinalChapter && !(chapter == 1 && stage == 0);
    auto npcPos = [&](int id, const Vec3& fallback) { int i = FindStoryNpc(id); return i >= 0 ? npcs[i].pose.pos : fallback; };
    switch (chapter) {
    case 1:
        switch (stage) {
        case 1: objective = "Talk to Mose Tanner"; objectivePos = npcPos(ST_MOSE, g_world.tannerCabin); break;
        case 2: objective = "Find Juniper up the valley"; objectivePos = JuniperSpot(); break;
        case 3: objective = "Calm Juniper and mount up"; objectivePos = horse.a.pose.pos; break;
        case 4: objective = "Ride back to Tanner's Cabin"; objectivePos = npcPos(ST_MOSE, MoseOutside()); break;
        case 5: objective = "Ride down the high road to Elk Pass"; objectivePos = g_world.towns.size() > 1 ? g_world.towns[1].center : g_world.townCenter; break;
        default: objective.clear(); break;
        }
        break;
    case 2: objective = "Ride to Harlow's Rest and find Sheriff Cole"; objectivePos = npcPos(ST_SHERIFF, TownPoint(-60, -5.8f)); break;
    case 3: {
        Vec3 farm = PlacePos(PlaceIndex("Calloway Farm"));
        if (stage == 0) { objective = "Ride to Calloway Farm"; objectivePos = farm; }
        else if (stage == 1) { objective = "Drive off the raiders"; objectivePos = farm; }
        else { objective = "Talk to Martha Calloway"; objectivePos = npcPos(ST_MARTHA, farm); }
        break;
    }
    case 4:
        if (stage == 0) { objective = "Find Gus Whitaker at the gunsmith"; objectivePos = TownPoint(30, 8.4f); }
        else if (stage == 1) {
            objective = "Hunt a deer and take its pelt";
            Vec3 c = RandomLandPoint(TownPoint(150, 0) + YawToDir(g_world.townYaw + PI * 0.5f) * 140, 0, 60);
            objectivePos = c;
            bool any = false;
            for (auto& a : animals) if (a.sp == SP_DEER && a.state != AS_DEAD && DistanceXZ(a.pose.pos, c) < 250) any = true;
            if (!any) SpawnHerd(SP_DEER, c, 4);
        } else { objective = "Bring the deer pelt to Gus Whitaker"; objectivePos = TownPoint(30, 8.4f); }
        break;
    case 5: {
        Vec3 den = camps.empty() ? g_world.townCenter : g_world.places[camps[0].place].pos;
        if (stage == 0) { objective = "Rescue Deputy Ortega at Rattler's Den"; objectivePos = den; }
        else { objective = "Free Deputy Ortega"; objectivePos = npcPos(ST_ORTEGA, den); }
        break;
    }
    case 6: objective = "Scout Dry Creek from Sunset Mesa"; objectivePos = PlacePos(PlaceIndex("Sunset Mesa")); break;
    case 7:
        if (stage == 0) { objective = "Bring Tobias Reed to justice at Dry Creek Camp"; objectivePos = camps.size() > 4 ? g_world.places[camps[4].place].pos : g_world.townCenter; }
        else { objective = "Return to Sheriff Cole"; objectivePos = npcPos(ST_SHERIFF, TownPoint(-60, -5.8f)); }
        break;
    case 8: {
        Vec3 rock = (int)camps.size() > kHainesCamp ? g_world.places[camps[kHainesCamp].place].pos : g_world.townCenter;
        if (stage == 0) { objective = "Find Hattie Bloom, the assayer in Copper Gulch"; objectivePos = npcPos(ST_HATTIE, HattieSpot()); }
        else if (stage == 1) { objective = "Take the Express silver back from Cutter Haines at Buzzard Rock"; objectivePos = rock; }
        else { objective = "Search Buzzard Rock for the strongbox"; objectivePos = rock; }
        break;
    }
    case 9: objective = "Take Hollis's watch to Ruth Pratt in Elk Pass"; objectivePos = npcPos(ST_RUTH, RuthSpot()); break;
    case 10: objective = "Ride up the high road to Tanner's Cabin"; objectivePos = npcPos(ST_MOSE, MoseOutside()); break;
    default: objective.clear(); break;
    }
    if (hasObjective) SetWaypoint(objectivePos);
}

// the morning after: Mose's cabin, coffee on, Juniper somewhere up the valley with the wolves
void Game::PrologueMorning(bool resume) {
    ClearActors();
    SetWreckVisible(true);
    hidePlayer = false; horseLost = true;
    if (resume) {   // loading a save made that morning: the scene, but the player stays where they saved
        snowStorm = 0.3f; stage = 1;
        horse.a.pose.pos = JuniperSpot(); horse.speed = 0; horse.called = false;
        return;
    }
    env.timeOfDay = 8.7f; env.day = 3; env.cloudCover = env.cloudTarget = 0.72f; env.rain = env.rainTarget = 0; env.Recompute();
    snowStorm = 0.3f;
    pl.money = 4; pl.health = 70; pl.mounted = false; pl.vel = Vec3(); pl.crouch = false;
    if (g_world.tannerInterior >= 0) {
        pl.pos = g_world.InteriorPoint(g_world.tannerInterior, 1.1f, 0.7f);
        Vec3 m = g_world.InteriorPoint(g_world.tannerInterior, -1.3f, 0.2f);
        pl.yaw = atan2f(m.x - pl.pos.x, m.z - pl.pos.z);
    } else pl.pos = MoseOutside();
    Vec3 js = JuniperSpot();
    horse.a.pose.pos = js; horse.a.pose.yaw = g_rng.Range(0, TAU); horse.speed = 0; horse.called = false; horse.stamina = 60;
    stage = 1;
    StoryEnsureNpcs();
    StartPlaying();
    cardT = 0; cardKicker = "CHAPTER I"; cardTitle = kTitles[1];
    StoryRefresh();
    Notify("Tanner's Cabin", "Two days later. Somebody's put coffee on.", 6);
}

void Game::StoryResume() {
    snowStorm = 0; horseLost = false;
    if (chapter == 1) {
        horseLost = stage < 3;
        snowStorm = stage < 5 ? 0.3f : 0.0f;
        if (stage == 0) { PrologueMorning(); return; }
        if (stage == 1) { PrologueMorning(true); return; }
        if (stage == 2) storyFlags &= ~F_WOLVES;
    }
    SetWreckVisible(chapter > 1 || stage > 0);
}

void Game::StoryOnRespawn() {
    if (chapter == 3 && stage == 1) {
        npcs.erase(std::remove_if(npcs.begin(), npcs.end(), [](const Npc& n) { return n.camp == CAMP_RAIDERS; }), npcs.end());
        stage = 0;
    }
    if (chapter == 1) {   // Mose came looking and patched you up where you lay
        if (horseLost) horse.a.pose.pos = JuniperSpot();
        if (stage == 2) storyFlags &= ~F_WOLVES;
        notes.clear();
        Notify("You came to", "Mose found you, stitched you up and poured whiskey on it. Mostly on it.", 6);
    }
    dialogT = 0; talkTarget = -1; talkStory = 0;
    StoryRefresh();
}

// ------------------------------------------------------------------ story characters
void Game::StoryEnsureNpcs() {
    Rng r(9001);
    auto spawn = [&](int id, const char* name, const Vec3& at, float yaw, bool sit, NpcRole role, const Outfit& o) {
        Npc n; n.role = role; n.state = NS_IDLE; n.story = id; n.name = name; n.outfit = o;
        n.pose.pos = at; n.pose.pos.y = g_world.FloorHeight(at.x, at.z); n.home = n.pose.pos; n.target = n.pose.pos;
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
    // Mose Tanner keeps to his mountain: inside by the stove the first morning, out front after that
    if (chapter >= 1 && FindStoryNpc(ST_MOSE) < 0 && !(chapter == 1 && stage == 0) && g_world.tannerInterior >= 0) {
        bool inside = chapter == 1 && stage <= 1;
        Vec3 at = inside ? g_world.InteriorPoint(g_world.tannerInterior, -1.3f, 0.2f) : MoseOutside();
        spawn(ST_MOSE, "Mose Tanner", at, g_world.tannerYaw + PI, false, ROLE_TOWN, MoseOutfit());
        npcs.back().hp = npcs.back().maxHp = 400;
    }
    if (chapter >= 1 && !(chapter == 1 && stage == 0)) {
        bool have = false;
        for (auto& a : animals) if (a.herd == TAG_DUCHESS) have = true;
        if (!have) { int k = SpawnScriptedAnimal(SP_HORSE, MuleSpot(), g_world.tannerYaw + PI * 0.5f, MuleLook()); animals[k].herd = TAG_DUCHESS; }
        have = false;
        for (auto& a : animals) if (a.herd == TAG_DEADHORSE) have = true;
        if (!have && chapter <= 2) {
            HorseLook l; l.coat = Vec3(0.26f, 0.15f, 0.08f);
            Vec3 up = YawToDir(RoadYaw(0.62f * g_world.passLength));
            int k = SpawnScriptedAnimal(SP_HORSE, g_world.wreckPos + up * 4.5f, RoadYaw(0.62f * g_world.passLength) + 1.2f, l);
            animals[k].herd = TAG_DEADHORSE; animals[k].state = AS_DEAD; animals[k].pose.death = 1; animals[k].scripted = false;
        }
    }
    if (chapter == 3 && FindStoryNpc(ST_MARTHA) < 0) {
        int fi = PlaceIndex("Calloway Farm");
        Vec3 at = PlacePos(fi) + Vec3(5, 0, 4);
        g_world.Collide(at, 0.5f);
        Outfit o = RandomOutfit(r, ROLE_TOWN);
        o.body = 5; o.beard = false; o.stubble = 0; o.hasCoat = true; o.coat = Vec3(0.30f, 0.12f, 0.10f); o.hasHat = false; o.hair = Vec3(0.30f, 0.17f, 0.08f);
        spawn(ST_MARTHA, "Martha Calloway", at, 0, stage < 2, ROLE_TOWN, o);
    }
    if (chapter == 8 && FindStoryNpc(ST_HATTIE) < 0 && g_world.towns.size() > 2) {
        Outfit o = RandomOutfit(r, ROLE_TOWN);
        o.body = 5; o.beard = false; o.stubble = 0; o.hasCoat = true; o.coat = Vec3(0.16f, 0.18f, 0.24f); o.hasHat = false;
        o.hair = Vec3(0.12f, 0.08f, 0.05f); o.shirt = Vec3(0.78f, 0.74f, 0.66f);
        Vec3 at = HattieSpot();
        g_world.Collide(at, 0.5f);
        spawn(ST_HATTIE, "Hattie Bloom", at, FaceStreet(2, -34, at), false, ROLE_TOWN, o);
    }
    if (chapter == 9 && FindStoryNpc(ST_RUTH) < 0 && g_world.towns.size() > 1) {
        Outfit o = RandomOutfit(r, ROLE_TOWN);
        o.body = 5; o.beard = false; o.stubble = 0; o.hasCoat = true; o.coat = Vec3(0.10f, 0.09f, 0.09f); o.hasHat = false;
        o.hair = Vec3(0.62f, 0.60f, 0.57f); o.shirt = Vec3(0.30f, 0.27f, 0.30f);
        Vec3 at = RuthSpot();
        g_world.Collide(at, 0.5f);
        spawn(ST_RUTH, "Ruth Pratt", at, FaceStreet(1, 22, at), false, ROLE_TOWN, o);
    }
    if (chapter == 5 && FindStoryNpc(ST_ORTEGA) < 0 && !camps.empty()) {
        Vec3 at = g_world.places[camps[0].place].pos + Vec3(-6, 0, 3);
        g_world.Collide(at, 0.5f);
        Outfit o = RandomOutfit(r, ROLE_TOWN);
        o.body = 0; o.beard = false; o.stubble = 0.6f; o.hasCoat = true; o.coat = Vec3(0.20f, 0.17f, 0.13f); o.hasHat = false;
        spawn(ST_ORTEGA, "Deputy Sam Ortega", at, 0.5f, stage == 0, ROLE_TOWN, o);
    }
}

void Game::UpdateStoryNpc(Npc& n, float dt, float dist) {
    if (n.state == NS_DEAD) { n.pose.death = std::min(1.0f, n.pose.death + dt * 0.95f); n.deadTime += dt; n.vel = Vec3(); return; }
    if (n.scripted) { n.pose.sitting = n.sitting; return; }   // a cutscene is posing them
    n.pose.weapon = 0;
    n.pose.sitting = n.sitting;
    n.vel = Approach(n.vel, Vec3(), 8, dt);
    if (DistanceXZ(n.pose.pos, n.home) > 0.8f && dist > 30 && !n.sitting) { n.pose.pos = n.home; n.vel = Vec3(); }   // moved on while you weren't looking
    else if (DistanceXZ(n.pose.pos, n.home) > 0.8f && !n.sitting) {   // drift back to their spot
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
    if (n.scripted) return false;
    switch (n.story) {
    case ST_MOSE: return chapter == 1 && (stage == 1 || stage == 4);
    case ST_SHERIFF: return (chapter == 2 && stage == 0) || (chapter == 7 && stage == 1);
    case ST_MARTHA: return chapter == 3 && stage == 2;
    case ST_GUS: return chapter == 4 && (stage == 0 || stage == 2);
    case ST_ORTEGA: return chapter == 5 && stage == 1;
    case ST_HATTIE: return chapter == 8 && stage == 0;
    case ST_RUTH: return chapter == 9 && stage == 0;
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
    const char* mose = "Mose Tanner";
    const char* hattie = "Hattie Bloom";
    const char* ruth = "Ruth Pratt";
    if (n.story == ST_MOSE && chapter == 1 && stage == 1) {
        StartDialog({L(mose, "Sun's up, and so are you. Coffee's on. It's mostly chicory, but it's hot."),
                     P("How long was I out?"),
                     L(mose, "Two nights. You talked the whole time. Somebody named Hollis owes you four dollars, and you don't care for turnips."),
                     P("Hollis is dead. Silas Vane shot him off the box."),
                     L(mose, "Vane. Figured. Him and his boys have been bleedin' this pass all winter. You'd be the Express guard, then."),
                     P("Eli Calder. And you're the man who dragged me out of the snow."),
                     L(mose, "Mose Tanner. Trapper, prospector, and once, for about a week, a dentist. The mule outside's Duchess. She's the brains."),
                     L(mose, "Your horse, big bay, white socks? She bolted up the valley past the wreck when the shootin' started. Wolves been singin' up that way since."),
                     L(mose, "Found your iron in the snow, too. Vane's boys forgot it. Careless of 'em."),
                     P("Then I'd best go and get her before the wolves do."),
                     L(mose, "Go careful. Wolves is just dogs with big ideas. But there's a lot of 'em.")},
                    i, 101);
    } else if (n.story == ST_MOSE && chapter == 1 && stage == 4) {
        StartDialog({L(mose, "You found her! Or she found you, by the look of it. Wolves?"),
                     P("Three fewer than this morning."),
                     L(mose, "Huh. Maybe you ain't as dead as you looked."),
                     L(mose, "Vane's bunch rode down the high road toward Elk Pass, then on to the low country. Word is they winter down past Harlow's Rest."),
                     L(mose, "Sheriff there's a man named Cole. Honest, mostly. Tired, completely. If anybody's got paper on Vane, it's him."),
                     P("Then that's where I'm going."),
                     L(mose, "Thought you might. Calder... when you find 'em, don't turn into 'em. I've buried men who did."),
                     P("I'll come back, Mose. Pay you for the coffee."),
                     L(mose, "The chicory, you mean. Go on, now. Duchess hates a long goodbye.")},
                    i, 103);
    } else if (n.story == ST_SHERIFF && chapter == 2) {
        StartDialog({L(cole, "You've got the look of a man who's been dead a while and didn't care for it."),
                     P("Eli Calder. Territorial Express. Silas Vane hit my coach up on the Sawtooth Pass."),
                     L(cole, "That was your coach? Lord. Word came down the driver didn't make it."),
                     P("Hollis Pratt. Thirty years on the box. Vane shot him like he was swatting a fly."),
                     L(cole, "Vane's been bleedin' this county white. Robbed the Harlow stage, burned two farms. My deputy, Sam Ortega, rode out after him a week ago. Hasn't come back."),
                     L(cole, "I'd go myself, but I'm fifty-six, my knee's shot, and I'm the only law between here and the river."),
                     P("Then deputize me, Sheriff. I want Vane."),
                     L(cole, "I don't pin stars on men with revenge in their eyes. But I'll pay one. Here's twenty dollars."),
                     L(cole, "There's smoke rising out toward the Calloway place. Ride out and see what's what. If it's Vane's doing, you've got your trail.")},
                    i, 10);
    } else if (n.story == ST_SHERIFF && chapter == 7) {
        StartDialog({L(cole, "Ortega made it back. Said you rode into Dry Creek alone, like a damned fool."),
                     P("Reed won't be buying any more land."),
                     L(cole, "No. No, he won't. The reward's yours, and the town's put a hundred on top. Harlow's Rest owes you, Calder."),
                     L(cole, "Found this in Reed's coat. A bill of sale, signed Cutter Haines. One Territorial Express strongbox, contents as found."),
                     P("That's my box. Off my coach."),
                     L(cole, "Haines rode for Vane. Last I heard he was down in Copper Gulch, trying to sell stamped silver to an assayer who wouldn't touch it. Hattie Bloom. Sharp as a tack and twice as honest."),
                     L(cole, "I said I don't pin stars on men with revenge in their eyes. Turns out I was wrong about which kind you are. It's yours, if you want it."),
                     P("Give it to Ortega. I've a box to fetch, and a debt up the mountain."),
                     L(cole, "Then ride careful. Copper Gulch is south, past the Den. And come on back when the board fills up again.")},
                    i, 60);
    } else if (n.story == ST_MARTHA) {
        StartDialog({L(martha, "Stop right there! ...Oh. You're not one of them. Lucky for you. I'm out of shells."),
                     P("Are you hurt, ma'am?"),
                     L(martha, "My pride, my barn and my best laying hen. Ezra Blackwood put a torch to the lot. Said it was a message from Silas Vane."),
                     L(martha, "Message received, I told him. Then I shot his hat off."),
                     L(martha, "They had a lawman with them. Young fella, hands tied, star on his coat. Mouthing off the whole way."),
                     P("Deputy Ortega. Where did they take him?"),
                     L(martha, "South, to Rattler's Den. A dozen of 'em up there, with rifles. That pea-shooter of yours won't cut it."),
                     L(martha, "Gus Whitaker, the gunsmith in town, owed my late husband a favour. Tell him Martha sent you. And tell him he still owes me a ham.")},
                    i, 20);
    } else if (n.story == ST_GUS && stage == 0) {
        StartDialog({L(gus, "Martha sent you? Then you're either a fool or a friend of hers. Usually it's both."),
                     P("I'm going after the Vane gang at Rattler's Den."),
                     L(gus, "Fool, then. Here. This is Constance. Lever-action, forty-four. She shoots true if you treat her kindly. Don't you dare scratch her."),
                     L(gus, "I'll want paying. Wolves took two of my mules and my larder's bare. Bring me a fresh deer pelt."),
                     L(gus, "There's a herd grazing on the prairie east of town. Practice on deer before you try it on men. Deer don't shoot back.")},
                    i, 30);
    } else if (n.story == ST_GUS && stage == 2) {
        StartDialog({L(gus, "Clean shot, clean skinning. You've done this before."),
                     P("Once or twice."),
                     L(gus, "Keep Constance. She likes you, I can tell. She never liked me."),
                     L(gus, "And Calder, Vane holds the high rocks at the Den. Take the high ground and don't let 'em get around you.")},
                    i, 31);
    } else if (n.story == ST_HATTIE) {
        StartDialog({L(hattie, "If you're selling, I'm not buying. If you're buying, I'm not selling. If you're a friend of Cutter Haines, the door's behind you."),
                     P("Eli Calder, Territorial Express. Haines took that silver off my coach."),
                     L(hattie, "Then you're the first honest thing to walk in here all week. He came by Tuesday with bars still wearing the Express stamp. Wanted them melted down, no questions."),
                     L(hattie, "I asked a great many questions. He didn't care for that. Put a bullet through my good scale on his way out."),
                     P("Where did he go?"),
                     L(hattie, "Buzzard Rock, northeast of here. Him and what's left of Vane's crew, waiting on a railroad buyer who isn't coming, on account of Mr. Reed being dead."),
                     L(hattie, "Haines rides a grey and shoots left-handed. Keep to his right. And bring that box back with the stamp still on it.")},
                    i, 80);
    } else if (n.story == ST_RUTH) {
        StartDialog({L(ruth, "You'll be the Express man. Calder. Hollis wrote about you. Said you were the only guard who never once complained about his singing."),
                     P("Mrs. Pratt. I'm sorry. I should have come before now."),
                     L(ruth, "You came. That's more than the company managed. They sent a letter. Two lines, and they spelled his name wrong."),
                     P("This was his. They took it off him up on the pass. I got it back."),
                     L(ruth, "Oh... it's still running. He wound it every night. Said a man who lets his watch run down has given up on tomorrow."),
                     L(ruth, "Keep it wound for him, would you? I'd sooner it went on riding than sat in a drawer with me."),
                     P("I will. And the Express will pay you his wages through the spring. I'll see that they do."),
                     L(ruth, "Thirty years he gave them. I'll take their money and I won't thank them for it. But I'll thank you, Eli Calder."),
                     L(ruth, "Now go and see whoever it is up that mountain you keep looking at. The snow's going off. Hollis always said spring was for paying debts.")},
                    i, 90);
    } else if (n.story == ST_ORTEGA) {
        StartDialog({L(ortega, "About time. I was starting to think I'd have to rescue myself. Again."),
                     P("Eli Calder. Sheriff Cole sent me. Hold still."),
                     L(ortega, "Vane was only the hired gun. The man paying him is Tobias Reed. Two-Gun Reed. Railroad money, and a devil in a good suit."),
                     L(ortega, "Reed means to hit the Harlow bank, then burn the town so the railroad buys the land for pennies. His whole crew's camped at Dry Creek, out west."),
                     P("How many?"),
                     L(ortega, "More than you and me. Climb Sunset Mesa and you'll see their fires. Scout it before you ride in."),
                     L(ortega, "I'll make my own way back to Cole. Tell him I'm sorry about his horse. He'll know what I mean.")},
                    i, 40);
    }
}

void Game::StoryEvent(int id) {
    switch (id) {
    case 100: PrologueMorning(); break;
    case 101: {   // go and find Juniper
        stage = 2;
        int m = FindStoryNpc(ST_MOSE);
        if (m >= 0) npcs[m].home = MoseOutside();
        Notify("Revolver", "Mose kept it dry. Q to aim (tap to lock), click to fire, R to reload.", 6);
        StoryRefresh();
        break;
    }
    case 102: stage = 4; horseLost = false; StoryRefresh(); break;
    case 103:
        stage = 5; StoryRefresh();
        Notify("The high road", "Follow it down out of the Sawtooth. Elk Pass is at the bottom.", 6);
        break;
    case 110: StoryChapter(2); break;
    case 10: pl.money += 20; g_audio.Play(SFX_CASH, 0.6f); StoryChapter(3); break;
    case 20: StoryChapter(4); break;
    case 30:
        if (!pl.hasRifle) { pl.hasRifle = true; pl.rifleClip = 8; }
        pl.rifleAmmo += 16; pl.weapon = 2;
        g_audio.Play(SFX_COCK, 0.6f, 0.8f);
        Notify("Lever-Action Rifle", "Constance. Press 2 or scroll to switch weapons. Hunting: crouch (C) to get close, then aim.", 7);
        stage = 1; storyPelts = pl.pelts[SP_DEER];
        StoryRefresh();
        break;
    case 31: pl.pelts[SP_DEER] = std::max(0, pl.pelts[SP_DEER] - 1); pl.money += 12; g_audio.Play(SFX_CASH, 0.6f); StoryChapter(5); break;
    case 41: case 51: {   // the boss stops talking and starts shooting
        int who = id == 41 ? ACT_VANE : ACT_REED;
        if (Npc* v = Actor(who)) { v->story = 0; v->scripted = false; v->state = NS_COMBAT; v->pose.talk = 0; }
        AlertCamp(id == 41 ? 0 : 4, pl.mounted ? horse.a.pose.pos : pl.pos);
        combatT = 0;
        break;
    }
    case 40: {
        int o = FindStoryNpc(ST_ORTEGA);
        if (o >= 0) { npcs[o].sitting = false; npcs[o].home = TownPoint(-56, -7.5f); }
        StoryChapter(6);
        break;
    }
    case 50: StoryChapter(7); break;
    case 60: pl.money += 100; g_audio.Play(SFX_CASH, 0.8f); StoryChapter(8); break;
    case 80: stage = 1; StoryRefresh(); Notify("Buzzard Rock", "Cutter Haines and the last of Vane's crew. Expect rifles.", 5); break;
    case 81: StoryChapter(9); break;
    case 90: g_audio.Play(SFX_CHIME, 0.5f, 0.7f); StoryChapter(10); break;
    case 70: {
        int m = FindStoryNpc(ST_MOSE);
        if (m >= 0) npcs[m].scripted = false;
        pl.money = std::max(0, pl.money - 1);
        StoryChapter(kFinalChapter);
        break;
    }
    default: break;
    }
}

// ------------------------------------------------------------------ per-frame
void Game::StoryUpdate(float dt, float realDt) {
    if (cardT >= 0) { cardT += realDt; if (cardT > (chapter == kFinalChapter ? 9.0f : 7.0f)) cardT = -1; }
    g_world.snowLift = chapter >= 10 ? 520.0f : 0.0f;   // spring thaw on the high country
    storyTimer -= realDt;
    if (storyTimer <= 0) { storyTimer = 1.0f; if (chapter >= 1) StoryEnsureNpcs(); }
    UpdateCutscene(dt, realDt);

    // conversation (and cutscenes, which play over it)
    if (dialogT > 0) {
        if (talkStory) talkTarget = FindStoryNpc(talkStory);
        for (auto& n : npcs) n.talking = false;
        dialogT += realDt;
        Input& in = g_platform.in;
        bool skip = dialogT > 0.4f && (in.Pressed('E') || in.Pressed(VK_SPACE) || in.Pressed(VK_RETURN) || in.MousePressed(0) || in.PadPressed(PAD_A | PAD_Y));
        if (dialogIdx < dialog.size() && (skip || dialogT > dialog[dialogIdx].dur)) { dialogIdx++; dialogT = 0.001f; }
        if (dialogIdx >= dialog.size()) {
            dialogT = 0; int ev = dialogEvent; dialogEvent = 0; talkTarget = -1; talkStory = 0;
            if (cutActive) EndCutscene();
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
    if (state != GS_PLAY || chapter < 1 || chapter >= kFinalChapter) return;
    Vec3 p = pl.mounted ? horse.a.pose.pos : pl.pos;
    switch (chapter) {
    case 1: {
        // the snow eases as the high road drops out of the mountains
        snowStorm = stage >= 5 ? 0.3f * Saturate((p.z - 1850) / 500) : 0.3f;
        if (stage >= 2 && stage <= 5 && !(storyFlags & F_WRECK) && DistanceXZ(p, g_world.wreckPos) < 22) {
            storyFlags |= F_WRECK;
            StartDialog({P("The coach. They took the strongbox... and left Hollis for the snow."),
                         P("Thirty years on that box. He was going home to his Ruthie.")},
                        -1, 104);
            break;
        }
        if (stage == 2) {
            Vec3 js = JuniperSpot();
            if (!(storyFlags & F_WOLVES)) {   // the pack circling the mare
                storyFlags |= F_WOLVES;
                animals.erase(std::remove_if(animals.begin(), animals.end(), [](const Animal& a) { return a.herd == TAG_PROLOGUE_WOLF; }), animals.end());
                size_t before = animals.size();
                SpawnHerd(SP_WOLF, js + Vec3(9, 0, -6), 3);
                for (size_t k = before; k < animals.size(); k++) { animals[k].herd = TAG_PROLOGUE_WOLF; animals[k].state = AS_STALK; animals[k].timer = 900; }
                horse.a.pose.pos = js; horse.speed = 0;
            }
            int left = 0;
            for (auto& a : animals) if (a.herd == TAG_PROLOGUE_WOLF && a.state != AS_DEAD && a.state != AS_FLEE) left++;
            if (DistanceXZ(p, js) < 140 && left > 0) for (auto& a : animals) if (a.herd == TAG_PROLOGUE_WOLF && a.state == AS_GRAZE) { a.state = AS_STALK; a.timer = 900; }
            if (left == 0) {
                stage = 3; StoryRefresh();
                Notify("The wolves are gone", "Juniper's spooked. Walk up slowly and mount her (E).", 5);
                g_audio.Play(SFX_CHIME, 0.6f);
            }
        } else if (stage == 3) {
            horseLost = false;
            objectivePos = horse.a.pose.pos;
            if (pl.mounted) {
                StartDialog({P("Easy, girl. Easy now."), P("They didn't get you either, did they? Come on. Let's go and thank the old man.")}, -1, 102);
            }
        } else if (stage == 4) {
            int m = FindStoryNpc(ST_MOSE);
            if (m >= 0) npcs[m].home = MoseOutside();
        } else if (stage == 5 && g_world.towns.size() > 1 && DistanceXZ(p, g_world.towns[1].center) < 125) {
            snowStorm = 0;
            CutElkPass();
        }
        break;
    }
    case 3: {
        Vec3 farm = PlacePos(PlaceIndex("Calloway Farm"));
        if (stage == 0 && DistanceXZ(p, farm) < 150) {
            Rng r((u32)(realTime * 100) + 31);
            for (int i = 0; i < 4; i++) {
                Npc n; n.role = ROLE_OUTLAW; n.camp = CAMP_RAIDERS; n.state = NS_WANDER;
                n.outfit = RandomOutfit(r, ROLE_OUTLAW); n.outfit.hasBandana = true;
                Vec3 q = RandomLandPoint(farm, 6, 22);
                n.pose.pos = q; n.home = q; n.target = q; n.pose.yaw = r.Range(0, TAU);
                n.accuracy = 0.28f; n.pose.weapon = i == 0 ? 2 : 1; n.ammo = n.pose.weapon == 2 ? 8 : 6; n.fireCd = r.Range(1.5f, 2.5f); n.timer = r.Range(1, 4);
                if (i == 0) { n.say = "Burn it all, boys! Vane wants it ash!"; n.sayT = 3.5f; n.name = "Ezra Blackwood"; }
                npcs.push_back(n);
            }
            int m = FindStoryNpc(ST_MARTHA);
            if (m >= 0) { npcs[m].say = "Get off my land, you yellow dogs!"; npcs[m].sayT = 4; }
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
    case 4:
        if (stage == 1 && pl.pelts[SP_DEER] > storyPelts) { stage = 2; StoryRefresh(); Notify("Deer pelt", "Take it to Gus Whitaker at the gunsmith.", 4); }
        break;
    case 5: {
        if (stage == 0 && !camps.empty()) {
            Vec3 den = g_world.places[camps[0].place].pos;
            if (!(storyFlags & F_DEN_CUT) && camps[0].spawned && DistanceXZ(p, den) < 95) {
                storyFlags |= F_DEN_CUT;
                int leader = -1; bool alerted = false;
                for (size_t i = 0; i < npcs.size(); i++)
                    if (npcs[i].camp == 0 && npcs[i].state != NS_DEAD) {
                        if (npcs[i].role == ROLE_LEADER) leader = (int)i;
                        if (npcs[i].state == NS_COMBAT) alerted = true;
                    }
                if (leader >= 0 && !alerted) { CutRattlersDen(leader); break; }
            }
            if (!(storyFlags & F_VANE_LINE) && bounties.size() > 0 && bounties[0].status >= 2) {
                storyFlags |= F_VANE_LINE;
                Notify("Silas Vane is dead", "\"That one's for Hollis.\"", 6);
            }
            if (camps[0].cleared) { stage = 1; StoryRefresh(); Notify("Rattler's Den is quiet", "Cut Deputy Ortega loose.", 4); }
        }
        break;
    }
    case 6: {
        int vi = PlaceIndex("Sunset Mesa");
        Vec3 v = PlacePos(vi);
        float d = DistanceXZ(p, v);
        if (vistaPlace < 0 && d < 30 && (vi < 0 || g_world.places[vi].discovered || d < 10)) {
            StartDialog({P("There. Smoke over Dry Creek. A big camp, and horses enough for twenty men."),
                         P("Reed will be right in the middle of it, in his good suit. Best go in at sundown, with the light at my back.")},
                        -1, 50);
        }
        break;
    }
    case 7:
        if (stage == 0 && camps.size() > 4) {
            Vec3 dc = g_world.places[camps[4].place].pos;
            if (!(storyFlags & F_REED_CUT) && camps[4].spawned && DistanceXZ(p, dc) < 105) {
                storyFlags |= F_REED_CUT;
                int leader = -1; bool alerted = false;
                for (size_t i = 0; i < npcs.size(); i++)
                    if (npcs[i].camp == 4 && npcs[i].state != NS_DEAD) {
                        if (npcs[i].role == ROLE_LEADER) leader = (int)i;
                        if (npcs[i].state == NS_COMBAT) alerted = true;
                    }
                if (leader >= 0 && !alerted) { CutDryCreek(leader); break; }
            }
        }
        if (stage == 0 && bounties.size() > 4 && bounties[4].status >= 2) {
            stage = 1; StoryRefresh();
            Notify("Two-Gun Reed is dead", "Ride back to Harlow's Rest and tell Sheriff Cole.", 6);
        }
        break;
    case 8: {
        if ((int)camps.size() <= kHainesCamp) break;
        Camp& c = camps[kHainesCamp];
        Vec3 rock = g_world.places[c.place].pos;
        if (stage == 1) {
            // one of the crew is Haines: the camp spawns plain outlaws, so promote the first one once it is up
            if (c.spawned && !c.cleared) {
                bool have = false;
                for (auto& n : npcs) if (n.camp == kHainesCamp && n.name == "Cutter Haines") have = true;
                if (!have)
                    for (auto& n : npcs)
                        if (n.camp == kHainesCamp && n.state != NS_DEAD && !n.sitting && n.role == ROLE_OUTLAW) {
                            n.role = ROLE_LEADER; n.name = "Cutter Haines"; n.hp = n.maxHp = 230; n.accuracy = 0.5f;
                            n.pose.weapon = 2; n.ammo = 8; n.outfit.hasCoat = true; n.outfit.coat = Vec3(0.24f, 0.24f, 0.25f);
                            n.outfit.hasBandana = false; n.outfit.beard = true;
                            break;
                        }
                for (auto& n : npcs)
                    if (n.camp == kHainesCamp && n.name == "Cutter Haines" && n.state != NS_DEAD && !(storyFlags & F_HAINES_LINE) && DistanceXZ(p, n.pose.pos) < 60) {
                        storyFlags |= F_HAINES_LINE;
                        n.say = "That's the Express man! We left you for dead in the snow!"; n.sayT = 4.5f;
                    }
            }
            if (c.cleared) {
                stage = 2; StoryRefresh();
                Notify("Buzzard Rock is quiet", "The strongbox has to be here somewhere.", 5);
            }
        } else if (stage == 2 && DistanceXZ(p, rock) < 8) {
            StartDialog({P("There you are. Express stamp, lock shot off... and the silver's still in it. Every bar."),
                         P("And this. Hollis's watch. They took it off him in the snow."),
                         P("\"To H., for thirty years. Your Ruthie.\" ...He said she'd have the stew on in Elk Pass.")},
                        -1, 81);
        }
        break;
    }
    case 9: break;
    case 10: {
        int m = FindStoryNpc(ST_MOSE);
        if (m >= 0 && DistanceXZ(p, npcs[m].pose.pos) < 16) CutEnding();
        break;
    }
    default: break;
    }
}
