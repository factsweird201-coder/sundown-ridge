// Cutscenes: letterboxed scenes told in shots. Each shot has its own camera move, an optional line and
// a script for its actors. They play over the conversation system, so E moves on a shot, the HUD and
// controls stand down, and the story event fires at the end; Esc skips the whole scene.
// Also the Territorial Express coach, and the people and animals of the story's scenes.
#include "Game.h"
#include "Renderer.h"

namespace {
constexpr int kActorCamp = -9;
Vec3 Up(float y) { return Vec3(0, y, 0); }
float Ease(float t) { t = Saturate(t); return t * t * (3 - 2 * t); }
Vec3 Right(float yaw) { return Vec3(cosf(yaw), 0, -sinf(yaw)); }
}

// ------------------------------------------------------------------ looks
Outfit Game::EliOutfit() const {
    Outfit o;
    o.skin = Vec3(0.36f, 0.22f, 0.15f); o.beard = true; o.stubble = 1.0f; o.hair = Vec3(0.24f, 0.14f, 0.055f);
    o.shirt = Vec3(0.30f, 0.20f, 0.13f); o.coat = Vec3(0.17f, 0.11f, 0.07f); o.collar = Vec3(0.50f, 0.42f, 0.31f);
    o.pants = Vec3(0.2f, 0.19f, 0.22f); o.hat = Vec3(0.18f, 0.13f, 0.09f); o.bandana = Vec3(0.55f, 0.12f, 0.08f);
    o.shirtType = 1; o.coatType = 2; o.pantsType = 0; o.body = 0; o.hasCoat = true; o.hasHat = true; o.hasBandana = true;
    return o;
}

Outfit Game::MoseOutfit() const {
    Outfit o;
    o.skin = Vec3(0.40f, 0.26f, 0.19f); o.beard = true; o.stubble = 1.0f; o.hair = Vec3(0.58f, 0.56f, 0.52f);
    o.shirt = Vec3(0.46f, 0.34f, 0.21f); o.shirtType = 1;   // buckskin
    o.coat = Vec3(0.30f, 0.23f, 0.15f); o.coatType = 2; o.collar = Vec3(0.78f, 0.72f, 0.60f);
    o.pants = Vec3(0.24f, 0.21f, 0.17f); o.hat = Vec3(0.21f, 0.17f, 0.12f); o.hatStyle = 0; o.bulk = 1.12f; o.body = 2; o.hasCoat = true; o.hasHat = true;
    return o;
}

Outfit Game::VaneOutfit() const {
    Outfit o;
    o.skin = Vec3(0.44f, 0.30f, 0.22f); o.beard = false; o.stubble = 0.8f; o.hair = Vec3(0.06f, 0.05f, 0.04f);
    o.shirt = Vec3(0.06f, 0.06f, 0.07f); o.shirtType = 0;   // black, head to foot
    o.coat = Vec3(0.05f, 0.05f, 0.06f); o.coatType = 0; o.collar = Vec3(0.08f, 0.08f, 0.09f);
    o.pants = Vec3(0.10f, 0.09f, 0.10f); o.hat = Vec3(0.04f, 0.04f, 0.045f); o.hatStyle = 2;
    o.hasBandana = true; o.bandana = Vec3(0.45f, 0.05f, 0.04f); o.body = 1; o.hasCoat = true; o.hasHat = true;
    return o;
}

Outfit Game::ReedOutfit() const {
    Outfit o;
    o.skin = Vec3(0.48f, 0.33f, 0.25f); o.beard = false; o.stubble = 0.2f; o.hair = Vec3(0.25f, 0.18f, 0.10f);
    o.shirt = Vec3(0.75f, 0.72f, 0.66f); o.shirtType = 0;
    o.coat = Vec3(0.20f, 0.20f, 0.22f); o.coatType = 0; o.collar = Vec3(0.12f, 0.12f, 0.13f);
    o.pants = Vec3(0.14f, 0.14f, 0.16f); o.hat = Vec3(0.10f, 0.09f, 0.09f); o.hatStyle = 1; o.body = 1; o.hasCoat = true; o.hasHat = true;
    return o;
}

HorseLook Game::MuleLook() const {
    HorseLook l; l.coat = Vec3(0.30f, 0.27f, 0.24f); l.mane = Vec3(0.10f, 0.09f, 0.08f); l.socksOn = false; l.blaze = false;
    return l;
}

// ------------------------------------------------------------------ the high road
Vec3 Game::RoadAt(float s, float off) const {
    float L = std::max(1.0f, g_world.passLength);
    Vec2 a = g_world.PassPoint(s / L), b = g_world.PassPoint((s + 2) / L);
    Vec2 dir = Normalize(b - a), perp(-dir.y, dir.x);
    if (Length(dir) < 0.5f) { a = g_world.PassPoint((s - 2) / L); dir = Normalize(b - a); perp = Vec2(-dir.y, dir.x); a = g_world.PassPoint(s / L); }
    Vec2 p = a + perp * off;
    return Vec3(p.x, g_world.Height(p.x, p.y), p.y);
}

float Game::RoadYaw(float s) const {
    float L = std::max(1.0f, g_world.passLength);
    Vec2 a = g_world.PassPoint((s - 3) / L), b = g_world.PassPoint((s + 3) / L);
    return atan2f(b.x - a.x, b.y - a.y);
}

// ------------------------------------------------------------------ actors
Npc* Game::Actor(int id) {
    for (auto& n : npcs) if (n.story == id) return &n;
    return nullptr;
}

Npc& Game::SpawnActor(int id, const char* name, NpcRole role, const Outfit& o, const Vec3& at, float yaw, bool mounted) {
    npcs.erase(std::remove_if(npcs.begin(), npcs.end(), [id](const Npc& n) { return n.story == id; }), npcs.end());
    Npc n; n.role = role; n.state = NS_IDLE; n.story = id; n.scripted = true; n.name = name; n.outfit = o;
    n.pose.pos = at; n.pose.pos.y = g_world.FloorHeight(at.x, at.z); n.home = n.pose.pos; n.target = n.pose.pos;
    n.pose.yaw = n.prevYaw = yaw; n.hp = n.maxHp = 500; n.camp = kActorCamp; n.pose.seed = 0.1f + (id % 7) * 0.12f;
    if (mounted) {
        n.hasHorse = n.mounted = true; n.pose.riding = true;
        n.horsePose.pos = n.pose.pos; n.horsePose.yaw = yaw; n.horsePose.saddled = true;
        Rng r(id * 17 + 5);
        float v = r.Range(0.6f, 1.2f);
        n.horseLook.coat = Vec3(0.30f, 0.18f, 0.10f) * v; n.horseLook.mane = Vec3(0.06f, 0.04f, 0.03f);
        n.horseLook.socksOn = r.Chance(0.4f); n.horseLook.blaze = false;
        if (id == ACT_VANE) { n.horseLook.coat = Vec3(0.035f, 0.03f, 0.03f); n.horseLook.socksOn = false; }
    }
    npcs.push_back(n);
    return npcs.back();
}

void Game::ActorWalk(Npc& n, const Vec3& to, float speed, float dt) {
    Vec3 d = to - n.pose.pos; d.y = 0;
    float L = Length(d);
    if (L < 0.05f || speed <= 0 || dt <= 0) { n.vel = Vec3(); return; }
    float step = std::min(L, speed * dt);
    Vec3 dir = d / L;
    n.pose.pos = n.pose.pos + dir * step;
    n.pose.pos.y = g_world.FloorHeight(n.pose.pos.x, n.pose.pos.z);
    n.vel = dir * (step / dt);
    n.pose.yaw += WrapAngle(atan2f(dir.x, dir.z) - n.pose.yaw) * Saturate(dt * 6);
}

void Game::ActorRide(Npc& n, const Vec3& to, float speed, float dt) {
    Vec3 d = to - n.horsePose.pos; d.y = 0;
    float L = Length(d);
    float moving = 0;
    if (L > 0.05f && speed > 0 && dt > 0) {
        float step = std::min(L, speed * dt);
        Vec3 dir = d / L;
        n.horsePose.pos = n.horsePose.pos + dir * step;
        n.horsePose.yaw += WrapAngle(atan2f(dir.x, dir.z) - n.horsePose.yaw) * Saturate(dt * 4);
        moving = step / dt;
    }
    n.horsePose.speed = Approach(n.horsePose.speed, moving, 6, dt);
    n.horsePose.phase += dt * (n.horsePose.speed > 0.05f ? 0.55f + n.horsePose.speed * 0.105f : 0.0f);
    n.horsePose.pos.y = g_world.Height(n.horsePose.pos.x, n.horsePose.pos.z);
    n.pose.pos = n.horsePose.pos; n.pose.yaw = n.horsePose.yaw; n.vel = Vec3();
}

void Game::ActorFire(Npc& n, const Vec3& at, bool rifle) {
    Vec3 o = n.mounted ? n.horsePose.pos + Up(2.25f) : n.pose.pos + Up(n.pose.sitting ? 0.95f : 1.45f);
    Vec3 dir = Normalize(at - o);
    o = o + dir * 0.7f;
    EmitMuzzle(o, dir);
    g_audio.Play3D(rifle ? SFX_RIFLE : SFX_REVOLVER, o, 1.0f, g_rng.Range(0.94f, 1.06f), 30);
    n.pose.recoil = 1;
    TempLight l; l.pos = o; l.radius = 10; l.life = 0.07f; l.color = Vec3(9, 6, 3);
    tempLights.push_back(l);
}

static void AimActor(Npc& n, const Vec3& target, int weapon) {
    Vec3 o = n.mounted ? n.horsePose.pos + Up(2.25f) : n.pose.pos + Up(1.45f);
    Vec3 d = target - o;
    float want = atan2f(d.x, d.z);
    n.pose.weapon = weapon; n.pose.aiming = true;
    if (!n.mounted && !n.pose.sitting) n.pose.yaw = want;
    n.pose.aimYaw = WrapAngle(want - n.pose.yaw);
    n.pose.aimPitch = -atan2f(d.y, std::max(0.1f, sqrtf(d.x * d.x + d.z * d.z)));
}

static void FaceActor(Npc& n, const Vec3& target) {
    Vec3 d = target - n.pose.pos;
    n.pose.yaw = atan2f(d.x, d.z);
}

int Game::SpawnScriptedAnimal(Species sp, const Vec3& at, float yaw, const HorseLook& look) {
    Animal a; a.sp = sp; a.scripted = true; a.state = AS_GRAZE; a.hp = 1e6f;
    a.pose.pos = at; a.pose.pos.y = g_world.Height(at.x, at.z); a.pose.yaw = yaw; a.look = look;
    animals.push_back(a);
    return (int)animals.size() - 1;
}

static Animal* Tagged(std::vector<Animal>& animals, int tag) {
    for (auto& a : animals) if (a.herd == tag) return &a;
    return nullptr;
}

void Game::ClearActors() {
    npcs.erase(std::remove_if(npcs.begin(), npcs.end(), [](const Npc& n) { return n.story >= 100; }), npcs.end());
    animals.erase(std::remove_if(animals.begin(), animals.end(), [](const Animal& a) { return a.scripted && a.herd != TAG_DUCHESS; }), animals.end());
    coach.active = false;
}

// ------------------------------------------------------------------ the coach
void Game::PlaceCoach(float s, float off) {
    coach.active = true; coach.s = s; coach.off = off;
    UpdateCoach(0);
}

void Game::UpdateCoach(float dt) {
    if (!coach.active) return;
    coach.s -= coach.speed * dt;   // heading down the high road, toward Elk Pass
    coach.wheelTurn += coach.speed * dt;
    coach.pos = RoadAt(coach.s, coach.off);
    coach.yaw = RoadYaw(coach.s) + PI;
    Vec3 f = YawToDir(coach.yaw), r = Right(coach.yaw);
    float fh = g_world.Height(coach.pos.x + f.x * 1.5f, coach.pos.z + f.z * 1.5f), bh = g_world.Height(coach.pos.x - f.x * 1.5f, coach.pos.z - f.z * 1.5f);
    coach.pitch = atan2f(fh - bh, 3.0f);
    coach.pos.y = (fh + bh) * 0.5f;
    // the team, harnessed ahead of the box
    for (int i = 0; i < 2; i++) {
        Animal* h = Tagged(animals, i ? TAG_COACH1 : TAG_COACH0);
        if (!h) {
            HorseLook l; l.coat = i ? Vec3(0.12f, 0.08f, 0.05f) : Vec3(0.26f, 0.15f, 0.08f); l.mane = Vec3(0.05f, 0.04f, 0.03f);
            int k = SpawnScriptedAnimal(SP_HORSE, coach.pos, coach.yaw, l);
            animals[k].herd = i ? TAG_COACH1 : TAG_COACH0;
            h = &animals[k];
        }
        h->pose.pos = coach.pos + f * 3.9f + r * (i ? 0.62f : -0.62f);
        h->pose.pos.y = g_world.Height(h->pose.pos.x, h->pose.pos.z);
        h->pose.yaw = coach.yaw;
        h->pose.speed = coach.speed;
        h->pose.phase += dt * (coach.speed > 0.05f ? 0.55f + coach.speed * 0.105f : 0.0f) + (i ? 0.0f : 0.0001f);
        h->pose.saddled = false;
    }
}

void Game::DrawCoach() {
    if (!coach.active) return;
    DrawOpts o; o.material = MAT_WOOD;
    Mat4 w = Mat4::RotationX(-coach.pitch) * Mat4::RotationZ(coach.roll) * Mat4::RotationY(coach.yaw) * Mat4::Translation(coach.pos);
    g_renderer.Draw(g_world.m.coachBody, w, o);
    // the wheels roll with the road: angle = distance / radius
    struct W { float x, z, r; int mesh; } wheels[4] = {{-0.98f, -1.25f, 0.78f, g_world.m.coachWheelBig}, {0.89f, -1.25f, 0.78f, g_world.m.coachWheelBig},
                                                       {-0.92f, 1.35f, 0.56f, g_world.m.coachWheelSmall}, {0.83f, 1.35f, 0.56f, g_world.m.coachWheelSmall}};
    for (auto& wh : wheels)
        g_renderer.Draw(wh.mesh, Mat4::RotationX(coach.wheelTurn / wh.r) * Mat4::Translation(Vec3(wh.x, wh.r, wh.z)) * w, o);
}

void Game::SetWreckVisible(bool on) {
    static std::vector<Mat4> saved;
    int a = g_world.wreckProp0, b = g_world.wreckProp1;
    if (a < 0 || b <= a) return;
    if (saved.empty()) for (int i = a; i < b; i++) saved.push_back(g_world.props[i].world);
    for (int i = a; i < b; i++) g_world.props[i].world = on ? saved[i - a] : saved[i - a] * Mat4::Translation(Vec3(0, -600, 0));
}

// ------------------------------------------------------------------ playback
void Game::PlayCutscene(std::vector<CutShot> shots, int doneEvent) {
    cutShots = std::move(shots);
    std::vector<DialogLine> lines;
    for (auto& s : cutShots) { DialogLine d; d.speaker = s.who; d.text = s.text; d.player = s.player; lines.push_back(d); }
    StartDialog(lines, -1, doneEvent);
    for (size_t i = 0; i < dialog.size(); i++) dialog[i].dur = cutShots[i].dur;
    cutActive = true; cutShown = (size_t)-1; cutShotT = 0;
    aimLock = false; pl.aiming = false;
}

void Game::UpdateCutscene(float dt, float realDt) {
    if (!cutActive) return;
    if (dialogT <= 0 || dialogIdx >= cutShots.size()) return;
    if (dialogIdx != cutShown) {
        cutShown = dialogIdx; cutShotT = 0;
        if (cutShots[cutShown].start) cutShots[cutShown].start();
    } else cutShotT += realDt;
    if (cutShots[cutShown].tick) cutShots[cutShown].tick(cutShotT, dt);
    UpdateCoach(dt);
}

void Game::EndCutscene() {
    cutActive = false; cutShots.clear(); cutShown = (size_t)-1;
    hidePlayer = false;
}

void Game::SkipCutscene() {
    if (!cutActive || dialogT <= 0) return;
    dialogIdx = dialog.size(); dialogT = 0.001f;   // the conversation finishes (and fires its event) next update
}

bool Game::CutsceneCamera(Vec3& eye, Vec3& at, float& fov) {
    if (!cutActive || cutShown >= cutShots.size() || !cutShots[cutShown].cam) return false;
    fov = 40;
    cutShots[cutShown].cam(cutShotT, eye, at, fov);
    eye.y = std::max(eye.y, g_world.GroundHeight(eye.x, eye.z) + 0.3f);
    return true;
}

void Game::DrawCutsceneOverlay() {
    if (!cutActive || cutShown >= cutShots.size()) return;
    const CutShot& s = cutShots[cutShown];
    float a = 0;
    if (s.black) a = 1;
    else {
        if (s.fadeIn > 0) a = std::max(a, 1 - Saturate(cutShotT / s.fadeIn));
        if (s.fadeOut > 0) a = std::max(a, Saturate((cutShotT - (s.dur - s.fadeOut)) / s.fadeOut));
    }
    if (a > 0.001f) g_ui.Rect(0, 0, g_ui.w, g_ui.h, RGBA(0, 0, 0, a));
}

// ================================================================== the scenes
// The opening: the Territorial Express coming down off the Sawtooth in a blizzard, Silas Vane's ambush,
// and old Mose Tanner finding what's left.
void Game::CutOpening() {
    const float L = g_world.passLength, sW = 0.62f * L;
    const Vec3 wreck = g_world.wreckPos;
    const Vec3 roadAtWreck = RoadAt(sW, 0);
    const Vec3 upRoad = YawToDir(RoadYaw(sW));
    const Vec3 toRoad = Normalize(Vec3(roadAtWreck.x - wreck.x, 0, roadAtWreck.z - wreck.z));
    const Vec3 eliLie = wreck + toRoad * 3.2f - upRoad * 1.0f;
    const Vec3 vaneStand = eliLie + toRoad * 1.5f + upRoad * 0.6f;
    const Vec3 perpW = Vec3(toRoad.z, 0, -toRoad.x);

    // set the stage: dusk, a blizzard, the wreck not yet made
    env.timeOfDay = 17.15f; env.cloudCover = env.cloudTarget = 0.92f; env.rain = env.rainTarget = 0; env.Recompute();
    snowStorm = 0.85f; env.snow = 0.85f;
    hidePlayer = true; horseLost = true;
    pl.pos = RoadAt(sW + 40, 0); pl.mounted = false; pl.vel = Vec3();
    SetWreckVisible(false);
    ClearActors();
    coach.speed = 5; PlaceCoach(sW + 150, -1.2f);
    Rng hr(42);
    Outfit hollisO = RandomOutfit(hr, ROLE_TOWN);
    hollisO.beard = true; hollisO.hair = Vec3(0.55f, 0.53f, 0.50f); hollisO.shirt = Vec3(0.30f, 0.36f, 0.48f); hollisO.coat = Vec3(0.42f, 0.33f, 0.20f); hollisO.coatType = 0; hollisO.hasHat = true; hollisO.hatStyle = 0;
    hollisO.body = 2;
    SpawnActor(ACT_ELI, "Eli Calder", ROLE_TOWN, EliOutfit(), coach.pos, coach.yaw, false);
    SpawnActor(ACT_HOLLIS, "Hollis Pratt", ROLE_TOWN, hollisO, coach.pos, coach.yaw, false);
    Rng gr(77);
    SpawnActor(ACT_VANE, "Silas Vane", ROLE_OUTLAW, VaneOutfit(), RoadAt(sW - 40, -0.5f), RoadYaw(sW), true);
    const int gang[3] = {ACT_GANG1, ACT_GANG2, ACT_GANG3};
    const float gangOff[3] = {-4.0f, 2.0f, 4.5f};
    for (int i = 0; i < 3; i++) {
        Outfit o = RandomOutfit(gr, ROLE_OUTLAW); o.hasBandana = true;
        SpawnActor(gang[i], "Vane gang", ROLE_OUTLAW, o, RoadAt(sW - 44 - i * 3, gangOff[i]), RoadYaw(sW), true);
    }
    // the two on the box ride with the coach
    auto seat = [this](int id, float x, bool sit) {
        Npc* n = Actor(id); if (!n) return;
        Vec3 f = YawToDir(coach.yaw), r = Right(coach.yaw);
        n->sitting = n->pose.sitting = sit;
        n->pose.pos = coach.pos + r * x + f * (sit ? 1.08f : 1.2f) + Up(sit ? 1.92f - 0.48f : 1.62f);
        if (sit) n->pose.yaw = coach.yaw;
        n->vel = Vec3();
    };
    auto onBox = [this, seat](float, float) {
        seat(ACT_ELI, -0.36f, true); seat(ACT_HOLLIS, 0.36f, true);
        if (Npc* e = Actor(ACT_ELI)) { e->pose.weapon = 2; e->pose.aiming = false; }
    };
    auto boxHead = [this](float x) {
        Vec3 f = YawToDir(coach.yaw), r = Right(coach.yaw);
        return coach.pos + r * x + f * 1.05f + Up(2.62f);
    };
    auto setRiders = [this, sW, gangOff, gang](float k) {
        if (Npc* v = Actor(ACT_VANE)) { v->horsePose.pos = RoadAt(Lerp(sW - 40, sW + 13, Ease(k)), -0.5f); v->horsePose.yaw = RoadYaw(sW); v->pose.pos = v->horsePose.pos; v->pose.yaw = v->horsePose.yaw; }
        for (int i = 0; i < 3; i++)
            if (Npc* g = Actor(gang[i])) { g->horsePose.pos = RoadAt(Lerp(sW - 44 - i * 3, sW + 10 - i * 0.8f, Ease(k)), gangOff[i]); g->horsePose.yaw = RoadYaw(sW); g->pose.pos = g->horsePose.pos; g->pose.yaw = g->horsePose.yaw; }
    };
    auto riders = [this, setRiders, gang](float k, float dt) {   // k: 0 waiting down the road .. 1 across it ahead of the coach
        setRiders(k);
        for (int id : {(int)ACT_VANE, gang[0], gang[1], gang[2]})
            if (Npc* g = Actor(id)) {
                g->horsePose.speed = Approach(g->horsePose.speed, (dt > 0 && k < 0.99f) ? 9.0f : 0.0f, 5, std::max(dt, 1e-3f));
                g->horsePose.phase += dt * (g->horsePose.speed > 0.05f ? 0.55f + g->horsePose.speed * 0.105f : 0.0f);
            }
    };
    auto coachAt = [this](float s, float speed) { coach.speed = speed; coach.off = -1.2f; PlaceCoach(s, -1.2f); };
    auto vaneHead = [this]() { Npc* v = Actor(ACT_VANE); return v ? (v->mounted ? v->horsePose.pos + Up(2.5f) : v->pose.pos + Up(1.62f)) : coach.pos; };

    std::vector<CutShot> s;
    {   // 1: the pass in the storm, the coach small below
        CutShot c; c.dur = 6.5f; c.fadeIn = 2.5f; c.who = ""; c.text = "The Sawtooth Pass. Winter, 1887.";
        c.start = [=]() { coachAt(sW + 150, 5); setRiders(0); };
        c.tick = [=](float t, float dt) { (void)t; onBox(t, dt); };
        c.cam = [=](float t, Vec3& eye, Vec3& at, float& fov) {
            eye = Lerp(RoadAt(sW + 70, -48) + Up(30), RoadAt(sW + 95, -42) + Up(22), Ease(t / 6.5f));
            at = coach.pos + Up(1.5f); fov = 46;
        };
        s.push_back(c);
    }
    {   // 2: alongside, the team labouring through the drifts
        CutShot c; c.dur = 5.5f; c.who = "Hollis Pratt"; c.text = "Snow's comin' in sideways, Calder. Whitepine silver don't care much for the weather.";
        c.start = [=]() { coachAt(sW + 117.5f, 5); };
        c.tick = [=](float t, float dt) { onBox(t, dt); };
        c.cam = [=](float t, Vec3& eye, Vec3& at, float& fov) {
            Vec3 f = YawToDir(coach.yaw), r = Right(coach.yaw);
            eye = coach.pos + r * 5.6f + f * (2.2f - t * 0.35f) + Up(2.2f); at = coach.pos + Up(1.9f) + f * 0.9f; fov = 44;
        };
        s.push_back(c);
    }
    {   // 3: Eli, rifle across his knees
        CutShot c; c.dur = 4.5f; c.who = "Eli Calder"; c.player = true; c.text = "Silver doesn't freeze, Hollis. We do. Keep 'em moving.";
        c.start = [=]() { coachAt(sW + 90, 5); };
        c.tick = [=](float t, float dt) { onBox(t, dt); };
        c.cam = [=](float t, Vec3& eye, Vec3& at, float& fov) {
            Vec3 f = YawToDir(coach.yaw), r = Right(coach.yaw), h = boxHead(-0.36f);
            eye = h + f * 2.1f - r * 1.15f + Up(-0.15f) + f * (t * 0.04f); at = h + Up(-0.05f); fov = 36;
        };
        s.push_back(c);
    }
    {   // 4: Hollis, the reins in his fists
        CutShot c; c.dur = 5.5f; c.who = "Hollis Pratt"; c.text = "Last run, then I'm done. Thirty years on this box. My Ruthie's got the stew on in Elk Pass.";
        c.start = [=]() { coachAt(sW + 67.5f, 5); };
        c.tick = [=](float t, float dt) { onBox(t, dt); };
        c.cam = [=](float t, Vec3& eye, Vec3& at, float& fov) {
            Vec3 f = YawToDir(coach.yaw), r = Right(coach.yaw), h = boxHead(0.36f);
            eye = h + f * 2.0f + r * 1.2f + Up(-0.1f); at = h + Up(-0.05f) - r * 0.1f * t; fov = 36;
        };
        s.push_back(c);
    }
    {   // 5: head-on, the coach looming out of the snow
        CutShot c; c.dur = 3.6f; c.who = "Eli Calder"; c.player = true; c.text = "You said that last winter.";
        c.start = [=]() { coachAt(sW + 40, 5); };
        c.tick = [=](float t, float dt) { onBox(t, dt); };
        c.cam = [=](float t, Vec3& eye, Vec3& at, float& fov) {
            (void)t; Vec3 f = YawToDir(coach.yaw), r = Right(coach.yaw);
            eye = coach.pos + f * 11.0f + r * 1.6f + Up(1.1f); at = coach.pos + Up(2.2f) + f * 1.2f; fov = 40;
        };
        s.push_back(c);
    }
    {   // 6: riders out of the white, across the road ahead
        CutShot c; c.dur = 3.6f;
        c.start = [=]() { coachAt(sW + 27.5f, 4); setRiders(0.25f); combatT = 0; g_audio.Play3D(SFX_WHINNY, coach.pos + YawToDir(coach.yaw) * 4, 0.9f); };
        c.tick = [=](float t, float dt) {
            onBox(t, dt);
            coach.speed = 4.0f * (1 - Saturate(t / 3.0f));
            riders(Lerp(0.25f, 1.0f, Saturate(t / 3.4f)), dt);
            combatT = 0;
        };
        c.cam = [=](float t, Vec3& eye, Vec3& at, float& fov) {
            Vec3 f = YawToDir(coach.yaw), r = Right(coach.yaw);
            eye = coach.pos - f * 4.5f + r * 1.3f + Up(3.5f); at = RoadAt(sW + 8, 0) + Up(1.8f) + Up(t * 0.05f); fov = 42;
        };
        s.push_back(c);
    }
    {   // 7: Silas Vane
        CutShot c; c.dur = 4.6f; c.who = "Silas Vane"; c.text = "Evenin', gentlemen. The Lord's tithe is due, and I'm feelin' awful holy.";
        c.start = [=]() { coachAt(sW + 22, 0); setRiders(1); combatT = 0; };
        c.tick = [=](float t, float dt) {
            onBox(t, dt); combatT = 0;
            if (Npc* v = Actor(ACT_VANE)) { v->pose.weapon = 1; v->pose.aiming = t > 1.4f; if (v->pose.aiming) AimActor(*v, boxHead(0.36f), 1); v->pose.talk = 0.8f; }
            for (int id : {ACT_GANG1, ACT_GANG2, ACT_GANG3}) if (Npc* g = Actor(id)) { if (t > 0.8f) AimActor(*g, boxHead(0), 1); else g->pose.weapon = 1; }
        };
        c.cam = [=](float t, Vec3& eye, Vec3& at, float& fov) {
            Vec3 vh = vaneHead(); Vec3 d = Normalize(Vec3(coach.pos.x - vh.x, 0, coach.pos.z - vh.z)), side(d.z, 0, -d.x);
            eye = vh + d * (3.4f - t * 0.12f) + side * 2.0f + Up(-0.2f); at = vh + Up(-0.05f) + side * 0.3f; fov = 34;
        };
        s.push_back(c);
    }
    {   // 8: Hollis knows the name
        CutShot c; c.dur = 2.6f; c.who = "Hollis Pratt"; c.text = "Vane...";
        c.tick = [=](float t, float dt) { onBox(t, dt); combatT = 0; };
        c.cam = [=](float t, Vec3& eye, Vec3& at, float& fov) {
            Vec3 f = YawToDir(coach.yaw), r = Right(coach.yaw), h = boxHead(0.36f);
            eye = h + f * (1.4f - t * 0.1f) + r * 0.6f; at = h; fov = 30;
        };
        s.push_back(c);
    }
    {   // 9: Eli goes for the rifle; the gang opens up
        CutShot c; c.dur = 2.6f; c.who = "Eli Calder"; c.player = true; c.text = "Hollis, get down!";
        c.start = [=]() { coachAt(sW + 22, 0); setRiders(1); };
        c.tick = [=](float t, float dt) {
            (void)dt; combatT = 0;
            seat(ACT_HOLLIS, 0.36f, true);
            seat(ACT_ELI, -0.4f, false);
            if (Npc* e = Actor(ACT_ELI)) { e->pose.yaw = coach.yaw; AimActor(*e, vaneHead() - Up(0.4f), 2); }
            static int shots = 0;
            if (t < 0.05f) shots = 0;
            const float when[6] = {0.9f, 1.05f, 1.2f, 1.45f, 1.7f, 2.1f};
            while (shots < 6 && t >= when[shots]) {
                int k = shots++;
                if (k == 2) { if (Npc* e = Actor(ACT_ELI)) ActorFire(*e, vaneHead(), true); }
                else if (k == 0 || k == 4) { if (Npc* v = Actor(ACT_VANE)) ActorFire(*v, boxHead(0.36f), false); }
                else { int ids[3] = {ACT_GANG1, ACT_GANG2, ACT_GANG3}; if (Npc* g = Actor(ids[k % 3])) ActorFire(*g, boxHead(-0.2f), true); }
                if (k == 0) if (Npc* h = Actor(ACT_HOLLIS)) { h->pose.hurt = 1; h->pose.hurtSide = -1; }
            }
            if (Npc* h = Actor(ACT_HOLLIS)) if (t > 0.9f) h->pose.hurt = std::max(h->pose.hurt, 0.8f);
        };
        c.cam = [=](float t, Vec3& eye, Vec3& at, float& fov) {
            (void)t; Vec3 r = Right(coach.yaw), vh = vaneHead();
            Vec3 mid = (coach.pos + Up(2.0f) + vh) * 0.5f;
            eye = mid - r * 13.0f + Up(1.2f); at = mid + (coach.pos - vh) * 0.15f; fov = 48;
        };
        s.push_back(c);
    }
    {   // 10: the team bolts; the coach goes over the edge
        CutShot c; c.dur = 2.8f; c.fadeOut = 0.5f;
        c.start = [=]() {
            coachAt(sW + 22, 2);
            npcs.erase(std::remove_if(npcs.begin(), npcs.end(), [](const Npc& n) { return n.story == ACT_HOLLIS; }), npcs.end());
            g_audio.Play3D(SFX_WHINNY, coach.pos, 1.0f, 0.9f);
        };
        c.tick = [=](float t, float dt) {
            combatT = 0;
            coach.speed = std::min(11.0f, 2 + t * 7);
            coach.off = Lerp(-1.2f, 9.0f, Ease(t / 2.8f));
            coach.roll = -0.35f * Ease((t - 1.6f) / 1.2f);
            seat(ACT_ELI, -0.4f, false);
            if (Npc* e = Actor(ACT_ELI)) { e->pose.aiming = false; e->pose.hurt = Saturate(t - 1.0f); }
            for (int id : {ACT_VANE, ACT_GANG1, ACT_GANG2, ACT_GANG3}) if (Npc* g = Actor(id)) {   // scatter out of its way
                Vec3 away = g->horsePose.pos + Right(g->horsePose.yaw) * (id == ACT_GANG2 || id == ACT_GANG3 ? 6.0f : -6.0f);
                ActorRide(*g, away, 5.0f, dt);
                g->pose.aiming = false;
            }
            static bool crashed = false;
            if (t < 0.05f) crashed = false;
            if (!crashed && t > 2.6f) { crashed = true; g_audio.Play(SFX_THUNDER, 0.9f, 1.6f); g_audio.Play(SFX_HIT, 1.0f, 0.5f); shake = 1.0f; }
        };
        c.cam = [=](float t, Vec3& eye, Vec3& at, float& fov) {
            (void)t; eye = RoadAt(sW + 14, -16) + Up(3.6f); at = coach.pos + Up(1.4f); fov = 46;
        };
        s.push_back(c);
    }
    {   // 11: in the dark
        CutShot c; c.dur = 4.6f; c.black = true; c.who = "Silas Vane"; c.text = "Take the box. Leave the guard for the wolves.";
        c.start = [=]() {
            coach.active = false; coach.roll = 0; SetWreckVisible(true);
            animals.erase(std::remove_if(animals.begin(), animals.end(), [](const Animal& a) { return a.herd == TAG_COACH0 || a.herd == TAG_COACH1; }), animals.end());
            if (!Tagged(animals, TAG_DEADHORSE)) {
                HorseLook l; l.coat = Vec3(0.26f, 0.15f, 0.08f);
                int k = SpawnScriptedAnimal(SP_HORSE, wreck + upRoad * 4.5f + toRoad * 1.5f, RoadYaw(sW) + 1.2f, l);
                animals[k].herd = TAG_DEADHORSE; animals[k].state = AS_DEAD; animals[k].pose.death = 1; animals[k].scripted = false;
            }
            Npc* e = Actor(ACT_ELI);
            if (e) { e->sitting = e->pose.sitting = false; e->pose.pos = eliLie; e->pose.pos.y = g_world.Height(eliLie.x, eliLie.z); e->pose.death = 1; e->pose.deathSide = 1; e->pose.aiming = false; e->pose.weapon = 0; e->pose.yaw = atan2f(upRoad.x, upRoad.z) + PI * 0.5f; e->pose.hurt = 0; }
            for (int id : {ACT_GANG1, ACT_GANG2, ACT_GANG3}) if (Npc* g = Actor(id)) { g->horsePose.pos = vaneStand + toRoad * 9 + perpW * (id - ACT_GANG2) * 3.0f; g->horsePose.pos.y = g_world.Height(g->horsePose.pos.x, g->horsePose.pos.z); g->horsePose.yaw = atan2f(-toRoad.x, -toRoad.z); g->horsePose.speed = 0; g->pose.pos = g->horsePose.pos; g->pose.aiming = false; }
            if (Npc* v = Actor(ACT_VANE)) {   // on foot now, standing over him
                v->mounted = false; v->hasHorse = true; v->pose.riding = false;
                v->horsePose.pos = vaneStand + toRoad * 4.0f; v->horsePose.pos.y = g_world.Height(v->horsePose.pos.x, v->horsePose.pos.z); v->horsePose.speed = 0;
                v->pose.pos = vaneStand; v->pose.pos.y = g_world.Height(vaneStand.x, vaneStand.z);
                FaceActor(*v, eliLie); v->pose.weapon = 1; v->pose.aiming = false;
            }
        };
        c.cam = [=](float, Vec3& eye, Vec3& at, float& fov) { eye = eliLie + Up(2); at = eliLie; fov = 40; };
        s.push_back(c);
    }
    {   // 12: Vane over the wreck
        CutShot c; c.dur = 5.6f; c.fadeIn = 1.4f; c.who = "Silas Vane"; c.text = "Territorial Express. You boys never do learn to stay home.";
        c.tick = [=](float t, float) {
            if (Npc* v = Actor(ACT_VANE)) { FaceActor(*v, eliLie); if (t > 2.5f) AimActor(*v, eliLie + Up(0.3f), 1); v->pose.talk = 0.6f; }
            combatT = 0;
        };
        c.cam = [=](float t, Vec3& eye, Vec3& at, float& fov) {
            Vec3 d = Normalize(Vec3(eliLie.x - vaneStand.x, 0, eliLie.z - vaneStand.z));
            eye = eliLie + Up(0.32f) + d * 0.5f + Vec3(d.z, 0, -d.x) * 0.45f; at = vaneStand + Up(1.55f + t * 0.01f); fov = 46;
        };
        s.push_back(c);
    }
    {   // 13: the shot
        CutShot c; c.dur = 1.7f; c.fadeOut = 0.25f;
        c.tick = [=](float t, float) {
            static bool fired = false;
            if (t < 0.05f) fired = false;
            if (Npc* v = Actor(ACT_VANE)) { AimActor(*v, eliLie + Up(0.25f), 1); if (!fired && t > 0.75f) { fired = true; ActorFire(*v, eliLie + Up(0.25f), false); } }
        };
        c.cam = [=](float, Vec3& eye, Vec3& at, float& fov) { eye = eliLie + perpW * 3.6f + Up(1.2f) - upRoad * 1.0f; at = (eliLie + vaneStand) * 0.5f + Up(0.7f); fov = 42; };
        s.push_back(c);
    }
    {   // 14: dark, and the cold
        CutShot c; c.dur = 6.0f; c.black = true; c.who = "Eli Calder"; c.player = true;
        c.text = "They say freezing's a gentle way to go. You just get warm, then sleepy. They lied.";
        c.start = [=]() {
            for (int id : {ACT_VANE, ACT_GANG1, ACT_GANG2, ACT_GANG3}) npcs.erase(std::remove_if(npcs.begin(), npcs.end(), [id](const Npc& n) { return n.story == id; }), npcs.end());
            env.timeOfDay = 21.4f; env.Recompute(); snowStorm = 0.55f;
            Vec3 mp = eliLie + upRoad * 11.0f + perpW * 0.6f;
            SpawnActor(ACT_MOSE, "Mose Tanner", ROLE_TOWN, MoseOutfit(), mp, atan2f(-upRoad.x, -upRoad.z), false);
            if (!Tagged(animals, TAG_DUCHESS)) { int k = SpawnScriptedAnimal(SP_HORSE, mp + upRoad * 2.6f, atan2f(-upRoad.x, -upRoad.z), MuleLook()); animals[k].herd = TAG_DUCHESS; }
        };
        c.cam = [=](float, Vec3& eye, Vec3& at, float& fov) { eye = eliLie + Up(2); at = eliLie; fov = 40; };
        s.push_back(c);
    }
    auto lantern = [this](Npc& m) {
        Vec3 f = YawToDir(m.pose.yaw), r = Right(m.pose.yaw);
        TempLight l; l.pos = m.pose.pos + r * 0.35f + f * 0.25f + Up(m.pose.crouch > 0.5f ? 0.6f : 1.0f); l.radius = 8; l.life = 0.001f; l.color = Vec3(2.0f, 1.25f, 0.5f);
        tempLights.push_back(l);
    };
    {   // 15: a lantern comes down the road
        CutShot c; c.dur = 6.0f; c.fadeIn = 1.8f; c.who = "Mose Tanner";
        c.text = "Well, Duchess. Either that's a dead man, or the stubbornest corpse in the territory.";
        c.tick = [=](float t, float dt) {
            (void)t;
            if (Npc* m = Actor(ACT_MOSE)) {
                ActorWalk(*m, eliLie - perpW * 1.5f + upRoad * 0.3f, 1.35f, dt); lantern(*m);
                if (Animal* d = Tagged(animals, TAG_DUCHESS)) {
                    Vec3 to = m->pose.pos + upRoad * 2.6f, dd = to - d->pose.pos; dd.y = 0;
                    float l = Length(dd);
                    if (l > 0.3f) { d->pose.pos = d->pose.pos + dd / l * std::min(l, 1.35f * dt); d->pose.speed = 1.35f; d->pose.phase += dt * 0.7f; }
                    else d->pose.speed = 0;
                    d->pose.pos.y = g_world.Height(d->pose.pos.x, d->pose.pos.z);
                }
            }
        };
        c.cam = [=](float t, Vec3& eye, Vec3& at, float& fov) {
            eye = eliLie + Up(0.6f) + perpW * 2.4f + upRoad * 0.3f;
            Npc* m = Actor(ACT_MOSE); at = (m ? m->pose.pos : eliLie) + Up(1.45f - t * 0.02f); fov = 44;
        };
        s.push_back(c);
    }
    {   // 16: Mose kneels
        CutShot c; c.dur = 6.6f; c.who = "Mose Tanner";
        c.text = "Breathin'. Barely. Come on, son, you ain't dyin' on my mountain. I'd have to dig a hole, and the ground's froze.";
        c.start = [=]() { if (Npc* m = Actor(ACT_MOSE)) { m->pose.pos = eliLie - upRoad * 0.45f - perpW * 0.8f; m->pose.pos.y = g_world.Height(m->pose.pos.x, m->pose.pos.z); FaceActor(*m, eliLie); m->vel = Vec3(); } };
        c.tick = [=](float t, float) { if (Npc* m = Actor(ACT_MOSE)) { m->pose.crouch = 1.5f * Saturate(t * 1.2f); m->pose.talk = 0.6f; lantern(*m); } };
        c.cam = [=](float t, Vec3& eye, Vec3& at, float& fov) {
            eye = eliLie + perpW * (2.7f + t * 0.03f) + upRoad * 0.5f + Up(1.0f); at = eliLie - upRoad * 0.35f + Up(0.5f); fov = 40;
        };
        s.push_back(c);
    }
    {   // 17: snow closing over the lantern
        CutShot c; c.dur = 3.4f; c.fadeOut = 2.8f;
        c.tick = [=](float, float) { if (Npc* m = Actor(ACT_MOSE)) lantern(*m); };
        c.cam = [=](float t, Vec3& eye, Vec3& at, float& fov) { eye = eliLie + perpW * 9.0f - upRoad * 7.0f + Up(5.5f + t * 0.6f); at = eliLie + Up(0.5f); fov = 44; };
        s.push_back(c);
    }
    PlayCutscene(std::move(s), 100);
}

// Coming down out of the snow at Elk Pass.
void Game::CutElkPass() {
    if (g_world.towns.size() < 2) return;
    const Town& T = g_world.towns[1];
    Vec3 p = pl.mounted ? horse.a.pose.pos : pl.pos;
    Vec3 toTown = Normalize(Vec3(T.center.x - p.x, 0, T.center.z - p.z));
    Vec3 south = Normalize(Vec3(g_world.townCenter.x - T.center.x, 0, g_world.townCenter.z - T.center.z));
    std::vector<CutShot> s;
    {
        CutShot c; c.dur = 6.0f; c.who = "Eli Calder"; c.player = true;
        c.text = "Elk Pass. A church, a saloon, and nobody shooting at me. Civilization, near enough.";
        c.cam = [=](float t, Vec3& eye, Vec3& at, float& fov) {
            eye = T.center - toTown * 140 + Up(55 - t * 2) + Vec3(toTown.z, 0, -toTown.x) * 40; at = T.center + Up(4); fov = 42;
        };
        s.push_back(c);
    }
    {
        CutShot c; c.dur = 7.0f; c.who = "Eli Calder"; c.player = true;
        c.text = "Mose says Vane's gang winters down in the low country, past Harlow's Rest. That's where the law is. That's where I'm going.";
        c.cam = [=](float t, Vec3& eye, Vec3& at, float& fov) {
            Vec3 q = pl.mounted ? horse.a.pose.pos : pl.pos;
            Vec3 sd(south.z, 0, -south.x);
            eye = q - south * 4.2f + sd * 1.3f + Up(2.9f); at = q + south * 300 + Up(-20 + t); fov = 48;
        };
        s.push_back(c);
    }
    PlayCutscene(std::move(s), 110);
}

// Rattler's Den: Silas Vane sees who has come for him.
void Game::CutRattlersDen(int leader) {
    if (leader < 0) return;
    npcs[leader].story = ACT_VANE; npcs[leader].scripted = true; npcs[leader].vel = Vec3();
    Vec3 eye0 = pl.mounted ? horse.a.pose.pos : pl.pos;
    std::vector<CutShot> s;
    auto vhead = [this]() { Npc* v = Actor(ACT_VANE); return v ? v->pose.pos + Up(1.62f) : PlayerHead(); };
    auto faceEli = [this](float, float) { if (Npc* v = Actor(ACT_VANE)) { FaceActor(*v, pl.mounted ? horse.a.pose.pos : pl.pos); v->pose.talk = 0.7f; v->pose.weapon = 1; } };
    {
        CutShot c; c.dur = 4.0f; c.tick = faceEli;
        c.cam = [=](float t, Vec3& eye, Vec3& at, float& fov) {
            Vec3 vh = vhead(); Vec3 d = Normalize(Vec3(vh.x - eye0.x, 0, vh.z - eye0.z));
            eye = eye0 - d * 3.0f + Vec3(d.z, 0, -d.x) * 2.0f + Up(2.6f + t * 0.1f); at = vh; fov = 40;
        };
        s.push_back(c);
    }
    {
        CutShot c; c.dur = 5.4f; c.who = "Silas Vane"; c.tick = faceEli;
        c.text = "Well, I'll be damned. The Express man. I put a bullet in you and left you for the wolves.";
        c.cam = [=](float t, Vec3& eye, Vec3& at, float& fov) {
            Vec3 vh = vhead(); Vec3 d = Normalize(Vec3(PlayerHead().x - vh.x, 0, PlayerHead().z - vh.z));
            eye = vh + d * (2.6f - t * 0.1f) + Vec3(d.z, 0, -d.x) * 0.7f + Up(-0.1f); at = vh; fov = 34;
        };
        s.push_back(c);
    }
    {
        CutShot c; c.dur = 3.6f; c.who = "Eli Calder"; c.player = true; c.text = "You should've stayed to watch, Vane."; c.tick = faceEli;
        c.cam = [=](float, Vec3& eye, Vec3& at, float& fov) {
            Vec3 ph = PlayerHead(); Vec3 d = Normalize(Vec3(vhead().x - ph.x, 0, vhead().z - ph.z));
            eye = ph + d * 2.0f + Vec3(d.z, 0, -d.x) * -0.6f; at = ph; fov = 34;
        };
        s.push_back(c);
    }
    {
        CutShot c; c.dur = 3.8f; c.who = "Silas Vane"; c.text = "Boys! Bury this one proper. Six feet down, this time.";
        c.tick = [=](float t, float dt) { faceEli(t, dt); combatT = 0; if (Npc* v = Actor(ACT_VANE)) if (t > 1.5f) AimActor(*v, PlayerHead(), 1); };
        c.cam = [=](float t, Vec3& eye, Vec3& at, float& fov) {
            Vec3 vh = vhead(); Vec3 d = Normalize(Vec3(PlayerHead().x - vh.x, 0, PlayerHead().z - vh.z));
            eye = vh + d * 5.5f + Vec3(d.z, 0, -d.x) * 2.5f + Up(0.3f); at = vh + Up(-0.3f) + d * t * 0.1f; fov = 44;
        };
        s.push_back(c);
    }
    PlayCutscene(std::move(s), 41);
}

// Dry Creek: Tobias Reed, in his good suit, explains the railroad's arithmetic.
void Game::CutDryCreek(int leader) {
    if (leader < 0) return;
    npcs[leader].story = ACT_REED; npcs[leader].scripted = true; npcs[leader].vel = Vec3();
    std::vector<CutShot> s;
    auto rhead = [this]() { Npc* v = Actor(ACT_REED); return v ? v->pose.pos + Up(1.62f) : PlayerHead(); };
    auto faceEli = [this](float, float) { if (Npc* v = Actor(ACT_REED)) { FaceActor(*v, pl.mounted ? horse.a.pose.pos : pl.pos); v->pose.talk = 0.7f; v->pose.weapon = 1; } };
    auto reedShot = [=](float push) {
        return [=](float t, Vec3& eye, Vec3& at, float& fov) {
            Vec3 vh = rhead(); Vec3 d = Normalize(Vec3(PlayerHead().x - vh.x, 0, PlayerHead().z - vh.z));
            eye = vh + d * (push - t * 0.08f) + Vec3(d.z, 0, -d.x) * 0.8f + Up(-0.1f); at = vh; fov = 34;
        };
    };
    auto eliShot = [=](float t, Vec3& eye, Vec3& at, float& fov) {
        (void)t; Vec3 ph = PlayerHead(); Vec3 d = Normalize(Vec3(rhead().x - ph.x, 0, rhead().z - ph.z));
        eye = ph + d * 2.0f + Vec3(d.z, 0, -d.x) * -0.6f; at = ph; fov = 34;
    };
    {
        CutShot c; c.dur = 5.6f; c.who = "Tobias Reed"; c.tick = faceEli; c.cam = reedShot(3.2f);
        c.text = "Mr. Calder. You've cost me a good deal of money, and a better man than you'll ever be.";
        s.push_back(c);
    }
    {
        CutShot c; c.dur = 4.6f; c.who = "Eli Calder"; c.player = true; c.tick = faceEli; c.cam = eliShot;
        c.text = "Vane? He shot an old man off a coach for a box of silver.";
        s.push_back(c);
    }
    {
        CutShot c; c.dur = 7.0f; c.who = "Tobias Reed"; c.tick = faceEli; c.cam = reedShot(2.7f);
        c.text = "Vane was a tool. So are you. When the rails come through, this valley is worth a fortune, and nobody remembers the names of the men under the tracks.";
        s.push_back(c);
    }
    {
        CutShot c; c.dur = 3.2f; c.who = "Eli Calder"; c.player = true; c.tick = faceEli; c.cam = eliShot;
        c.text = "I'll remember yours.";
        s.push_back(c);
    }
    {
        CutShot c; c.dur = 3.4f; c.who = "Tobias Reed"; c.text = "Gentlemen. Kill him.";
        c.tick = [=](float t, float dt) { faceEli(t, dt); combatT = 0; if (Npc* v = Actor(ACT_REED)) if (t > 1.2f) AimActor(*v, PlayerHead(), 1); };
        c.cam = [=](float t, Vec3& eye, Vec3& at, float& fov) {
            Vec3 vh = rhead(); Vec3 d = Normalize(Vec3(PlayerHead().x - vh.x, 0, PlayerHead().z - vh.z));
            eye = vh + d * 6.0f + Vec3(d.z, 0, -d.x) * -2.6f + Up(0.4f); at = vh + Up(-0.3f) + d * t * 0.1f; fov = 44;
        };
        s.push_back(c);
    }
    PlayCutscene(std::move(s), 51);
}

// Spring thaw: back up the high road to Tanner's cabin.
void Game::CutEnding() {
    int mi = FindStoryNpc(ST_MOSE);
    if (mi < 0) return;
    npcs[mi].scripted = true; npcs[mi].vel = Vec3();
    {   // Eli gets down and walks up to him
        Vec3 mp = npcs[mi].pose.pos, q = pl.mounted ? horse.a.pose.pos : pl.pos;
        Vec3 d = q - mp; d.y = 0; d = Length(d) > 0.1f ? Normalize(d) : YawToDir(g_world.tannerYaw + PI);
        Vec3 sd(d.z, 0, -d.x);
        if (pl.mounted) { pl.mounted = false; horse.speed = 0; horse.a.pose.pos = mp + d * 7.0f + sd * 3.0f; horse.a.pose.pos.y = g_world.Height(horse.a.pose.pos.x, horse.a.pose.pos.z); horse.a.pose.yaw = atan2f(-d.x, -d.z); }
        pl.pos = mp + d * 2.3f; pl.pos.y = g_world.FloorHeight(pl.pos.x, pl.pos.z); pl.vel = Vec3();
        pl.yaw = atan2f(-d.x, -d.z); npcs[mi].pose.yaw = atan2f(d.x, d.z);
    }
    const Vec3 cabin = g_world.tannerCabin;
    const Vec3 front = YawToDir(g_world.tannerYaw + PI);   // the door side
    const Vec3 side = Right(g_world.tannerYaw);
    env.timeOfDay = std::max(env.timeOfDay, 17.4f); if (env.timeOfDay > 18.6f) env.timeOfDay = 17.6f;
    env.cloudCover = env.cloudTarget = 0.25f; env.Recompute(); snowStorm = 0;
    auto mose = [this]() -> Npc* { int i = FindStoryNpc(ST_MOSE); return i >= 0 ? &npcs[i] : nullptr; };
    auto talkTo = [=](float, float) { if (Npc* m = mose()) { FaceActor(*m, pl.mounted ? horse.a.pose.pos : pl.pos); m->pose.talk = 0.7f; } };
    auto mhead = [=]() { Npc* m = mose(); return m ? m->pose.pos + Up(1.6f) : cabin + Up(1.6f); };
    auto twoShot = [=](float sgn) {
        return [=](float t, Vec3& eye, Vec3& at, float& fov) {
            Vec3 a = mhead(), b = PlayerHead(); Vec3 d = Normalize(Vec3(b.x - a.x, 0, b.z - a.z)), sd(d.z, 0, -d.x);
            eye = (a + b) * 0.5f + sd * (sgn * (3.9f + t * 0.05f)) + Up(0.25f); at = (a + b) * 0.5f - Up(0.1f); fov = 40;
        };
    };
    auto overMose = [=](float t, Vec3& eye, Vec3& at, float& fov) {
        (void)t; Vec3 a = mhead(), b = PlayerHead(); Vec3 d = Normalize(Vec3(b.x - a.x, 0, b.z - a.z));
        eye = a - d * 1.1f + Vec3(d.z, 0, -d.x) * 0.55f + Up(0.1f); at = b; fov = 36;
    };
    auto onMose = [=](float t, Vec3& eye, Vec3& at, float& fov) {
        (void)t; Vec3 a = mhead(), b = PlayerHead(); Vec3 d = Normalize(Vec3(a.x - b.x, 0, a.z - b.z));
        eye = b - d * 0.0f + d * 1.0f + Vec3(d.z, 0, -d.x) * -0.5f + Up(0.05f); at = a; fov = 34;
    };
    std::vector<CutShot> s;
    { CutShot c; c.dur = 5.4f; c.who = "Mose Tanner"; c.text = "Well, look what the thaw dragged up the mountain."; c.tick = talkTo; c.cam = twoShot(1); s.push_back(c); }
    { CutShot c; c.dur = 3.8f; c.who = "Eli Calder"; c.player = true; c.text = "Told you I'd pay for the coffee."; c.tick = talkTo; c.cam = overMose; s.push_back(c); }
    { CutShot c; c.dur = 6.4f; c.who = "Mose Tanner"; c.text = "Chicory. And I heard. Vane, Reed, the whole rotten bunch. You didn't turn into 'em, then."; c.tick = talkTo; c.cam = onMose; s.push_back(c); }
    { CutShot c; c.dur = 3.4f; c.who = "Eli Calder"; c.player = true; c.text = "Came close, a time or two."; c.tick = talkTo; c.cam = overMose; s.push_back(c); }
    { CutShot c; c.dur = 6.2f; c.who = "Mose Tanner"; c.text = "Close only counts in horseshoes, son. Sit down. Stay for supper. Duchess has been askin' after you."; c.tick = talkTo; c.cam = twoShot(-1); s.push_back(c); }
    {
        CutShot c; c.dur = 11.0f; c.fadeOut = 3.5f; c.who = "Eli Calder"; c.player = true;
        c.text = "I stayed for supper. Then for the spring. The frontier was still out there, wide as ever... but for the first time in a long while, I wasn't running across it.";
        c.tick = talkTo;
        c.cam = [=](float t, Vec3& eye, Vec3& at, float& fov) {
            eye = cabin + front * (13 + t * 1.3f) + side * 8 + Up(3.2f + t * 0.55f); at = cabin + Up(2.4f) - side * 2; fov = 48;
        };
        s.push_back(c);
    }
    PlayCutscene(std::move(s), 70);
}
