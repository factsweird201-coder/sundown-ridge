// Core gameplay: states, player, horse, camera, gunplay, interactions, shops, saving.
#include "Game.h"
#include "Ui.h"
#include "Interiors.h"
#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#include <cstring>
#endif

Game g_game;

static Input& Inp() { return g_platform.in; }
static bool RaySphere(const Vec3& o, const Vec3& d, const Vec3& c, float r, float& t) {
    Vec3 oc = o - c;
    float b = Dot(oc, d), cc = Dot(oc, oc) - r * r, h = b * b - cc;
    if (h < 0) return false;
    h = sqrtf(h);
    float t0 = -b - h;
    if (t0 < 0) t0 = -b + h;
    if (t0 < 0) return false;
    t = t0; return true;
}
static float GameHours(const Environment& e) { return e.day * 24.0f + e.timeOfDay; }

bool Game::Act(int vk, u32 padButton) const { return Inp().Pressed(vk) || (padButton && Inp().PadPressed(padButton)); }

Vec3 Game::TownPoint(float along, float side) const {
    float y = g_world.townYaw;
    Vec3 A(cosf(y), 0, -sinf(y)), N(sinf(y), 0, cosf(y));
    Vec3 p = g_world.townCenter + A * along + N * side;
    p.y = g_world.Height(p.x, p.z);
    return p;
}
bool Game::InTown(const Vec3& p, float extra) const { return g_world.TownOf(p, extra) >= 0; }

Vec3 Game::PlayerHead() const {
    if (pl.mounted) return horse.a.pose.pos + Vec3(0, 2.55f, 0);
    return pl.pos + Vec3(0, pl.crouch ? 1.15f : 1.6f, 0);
}
bool Game::AimTarget(const Npc& n) const {
    return n.role == ROLE_OUTLAW || n.role == ROLE_LEADER || (n.role == ROLE_LAWMAN && lawState == LAW_WANTED);
}

Vec3 Game::PlayerAimOrigin() const { return PlayerHead() - Vec3(0, 0.12f, 0) + cam.right * 0.25f + cam.fwd * 0.5f; }

void Game::Notify(const std::string& title, const std::string& text, float dur) {
    Note n; n.title = title; n.text = text; n.dur = dur;
    notes.push_back(n);
    if (notes.size() > 4) notes.erase(notes.begin());
}

// ------------------------------------------------------------------ init / states
void Game::Init() {
    LoadSettings();
    SetupWorldState();
    FILE* f = fopen("save.txt", "r");
    hasSave = f != nullptr;
    if (f) fclose(f);
    env.timeOfDay = 17.55f; env.cloudCover = env.cloudTarget = 0.32f; env.Recompute();
    state = GS_TITLE; screen = SCR_TITLE_MENU;
    titleSel = 0; titleT = 0; fadeIn = 1;
    g_audio.SetMusic(MUSIC_TITLE);
}

void Game::NewGame(bool opening) {
    pl = Player();
    lawState = LAW_CLEAN; lawBounty = 0; lawPending = 0; lawRecogT = 0;
    pl.outfit.coat = Vec3(0.24f, 0.16f, 0.1f); pl.outfit.shirt = Vec3(0.72f, 0.66f, 0.55f); pl.outfit.pants = Vec3(0.2f, 0.19f, 0.22f);
    pl.outfit.hat = Vec3(0.18f, 0.13f, 0.09f); pl.outfit.skin = Vec3(0.36f, 0.22f, 0.15f); pl.outfit.beard = true;
    pl.outfit.bandana = Vec3(0.55f, 0.12f, 0.08f);
    pl.outfit.stubble = 1.0f; pl.outfit.shirtType = 1; pl.outfit.coatType = 2; pl.outfit.pantsType = 0;
    pl.outfit.shirt = Vec3(0.30f, 0.20f, 0.13f); pl.outfit.coat = Vec3(0.17f, 0.11f, 0.07f); pl.outfit.collar = Vec3(0.50f, 0.42f, 0.31f);
    pl.outfit.body = 0;   // realistic "drifter" body
    pl.outfit.hair = Vec3(0.24f, 0.14f, 0.055f);   // dirty blond, sun-bleached
    pl.pos = g_world.spawnPoint;
    Vec3 toTown = g_world.townCenter - pl.pos;
    pl.yaw = atan2f(toTown.x, toTown.z);
    horse = PlayerHorse();
    horse.a.sp = SP_HORSE; horse.a.hp = 1e9f;
    horse.a.look.coat = Vec3(0.42f, 0.25f, 0.13f); horse.a.look.mane = Vec3(0.09f, 0.06f, 0.04f);
    horse.a.look.socksOn = true; horse.a.look.blaze = true;
    horse.a.pose.pos = pl.pos + Vec3(cosf(pl.yaw) * 3.0f, 0, -sinf(pl.yaw) * 3.0f);
    horse.a.pose.pos.y = g_world.Height(horse.a.pose.pos.x, horse.a.pose.pos.z);
    horse.a.pose.yaw = pl.yaw;
    horse.a.pose.saddled = true;
    for (auto& p : g_world.places) p.discovered = p.type == 0;
    for (auto& c : camps) { c.cleared = false; c.spawned = false; c.discovered = false; c.respawnAt = 0; }
    for (auto& b : bounties) b.status = 0;
    activeBounty = -1; hasWaypoint = false;
    npcs.clear(); animals.clear(); particles.clear(); notes.clear();
    env = Environment();
    env.timeOfDay = 15.8f; env.day = 1; env.cloudCover = env.cloudTarget = 0.3f; env.Recompute();
    SpawnTownsfolk();
    dialogT = 0; talkTarget = -1; talkStory = 0; cardT = -1;
    StartPlaying();
    if (opening) StoryStart();
}

void Game::StartPlaying() {
    state = GS_PLAY; screen = SCR_NONE;
    camYaw = pl.mounted ? horse.a.pose.yaw : pl.yaw; camPitch = 0.1f;
    camSmoothTarget = PlayerHead(); camSmoothYPrev = camSmoothTarget.y; camPullD = 0;
    fadeIn = 1;
    g_audio.SetMusic(MUSIC_CALM);
}

// ------------------------------------------------------------------ settings
void Game::ApplyQuality(int q) {
    GfxSettings& s = g_renderer.settings;
    opts.quality = q;
    switch (q) {
    case 0: s.renderScale = 0.7f; s.shadowQuality = 1; s.shadowDistance = 160; s.grassDensity = 1; s.reflections = false; s.godRays = false; s.ao = false; s.treeDistance = 900; break;
    case 1: s.renderScale = 0.85f; s.shadowQuality = 1; s.shadowDistance = 220; s.grassDensity = 2; s.reflections = true; s.godRays = true; s.ao = true; s.treeDistance = 1200; break;
    case 2: s.renderScale = 1.0f; s.shadowQuality = 2; s.shadowDistance = 260; s.grassDensity = 2; s.reflections = true; s.godRays = true; s.ao = true; s.treeDistance = 1400; break;
    default: s.renderScale = 1.0f; s.shadowQuality = 2; s.shadowDistance = 360; s.grassDensity = 3; s.reflections = true; s.godRays = true; s.ao = true; s.treeDistance = 2000; break;
    }
    static const float kHair[4] = {0.3f, 0.6f, 1.0f, 1.0f};
    s.hairDetail = kHair[q < 0 ? 0 : (q > 3 ? 3 : q)];
    g_renderer.OnResize();
}

#ifdef __EMSCRIPTEN__
// ?set=ao=0,clouds=0 overrides graphics settings for this page load (testing / comparisons)
static void ApplyUrlSettings(GfxSettings& s) {
    char buf[256] = {0};
    EM_ASM({ var m = /[?&]set=([^&]*)/.exec(location.search); stringToUTF8(m ? decodeURIComponent(m[1]) : '', $0, 256); }, buf);
    for (char* tok = strtok(buf, ","); tok; tok = strtok(nullptr, ",")) {
        char* eq = strchr(tok, '='); if (!eq) continue;
        *eq = 0; std::string k = tok; float v = (float)atof(eq + 1);
        if (k == "ao") s.ao = v != 0;
        else if (k == "clouds") s.volumetricClouds = v != 0;
        else if (k == "taa") s.fxaa = v != 0;
        else if (k == "godRays") s.godRays = v != 0;
        else if (k == "bloom") s.bloom = v != 0;
        else if (k == "shadows") s.shadowQuality = (int)v;
        else if (k == "reflections") s.reflections = v != 0;
        else if (k == "scale") s.renderScale = Clamp(v, 0.5f, 1.0f);
        else if (k == "grass") s.grassDensity = (int)v;
        else if (k == "hair") s.hairDetail = Clamp(v, 0.15f, 1.0f);
    }
}
#endif

void Game::LoadSettings() {
#ifdef __EMSCRIPTEN__
    struct UrlOverride { ~UrlOverride() { ApplyUrlSettings(g_renderer.settings); g_renderer.OnResize(); } } urlOverride;
#endif
    FILE* f = fopen("settings.txt", "r");
#ifdef __EMSCRIPTEN__
    if (!f) { ApplyQuality(1); return; }   // first visit in a browser: the Medium preset suits most laptops
#endif
    if (!f) return;
    GfxSettings& s = g_renderer.settings;
    char key[64]; float v;
    while (fscanf(f, "%63s %f", key, &v) == 2) {
        std::string k = key;
        if (k == "quality") opts.quality = (int)v;
        else if (k == "renderScale") s.renderScale = Clamp(v, 0.5f, 1.0f);
        else if (k == "shadows") s.shadowQuality = (int)v;
        else if (k == "shadowDistance") s.shadowDistance = v;
        else if (k == "grass") s.grassDensity = (int)v;
        else if (k == "hair") s.hairDetail = Clamp(v, 0.15f, 1.0f);
        else if (k == "reflections") s.reflections = v != 0;
        else if (k == "godRays") s.godRays = v != 0;
        else if (k == "bloom") s.bloom = v != 0;
        else if (k == "ao") s.ao = v != 0;
        else if (k == "clouds") s.volumetricClouds = v != 0;
        else if (k == "fxaa") s.fxaa = v != 0;
        else if (k == "vsync") s.vsync = v != 0;
        else if (k == "treeDistance") s.treeDistance = v;
        else if (k == "fov") s.fovDeg = v;
        else if (k == "mouseSens") opts.mouseSens = v;
        else if (k == "invertY") opts.invertY = v != 0;
        else if (k == "master") g_audio.master = v;
        else if (k == "music") g_audio.music = v;
        else if (k == "sfx") g_audio.sfx = v;
#ifndef __EMSCRIPTEN__
        else if (k == "fullscreen" && v != 0) g_platform.SetFullscreen(true);
#endif
    }
    fclose(f);
    g_renderer.OnResize();
}

void Game::SaveSettings() {
    FILE* f = fopen("settings.txt", "w");
    if (!f) return;
    const GfxSettings& s = g_renderer.settings;
    fprintf(f, "quality %d\nrenderScale %.2f\nshadows %d\nshadowDistance %.0f\ngrass %d\nreflections %d\ngodRays %d\nbloom %d\nfxaa %d\nvsync %d\n",
            opts.quality, s.renderScale, s.shadowQuality, s.shadowDistance, s.grassDensity, s.reflections, s.godRays, s.bloom, s.fxaa, s.vsync);
    fprintf(f, "treeDistance %.0f\nfov %.0f\nmouseSens %.2f\ninvertY %d\nmaster %.2f\nmusic %.2f\nsfx %.2f\nfullscreen %d\n", s.treeDistance, s.fovDeg,
            opts.mouseSens, opts.invertY, g_audio.master, g_audio.music, g_audio.sfx, g_platform.fullscreen);
    fclose(f);
    PersistFile("settings.txt");
}

// ------------------------------------------------------------------ save / load
bool Game::SaveGame() {
    FILE* f = fopen("save.txt", "w");
    if (!f) return false;
    Vec3 p = pl.mounted ? horse.a.pose.pos : pl.pos;
    fprintf(f, "version 1\n");
    fprintf(f, "pos %.2f %.2f %.2f %.3f\n", p.x, p.y, p.z, pl.yaw);
    fprintf(f, "stats %d %.1f %.1f %d %d %d %d %d %d %d %d %d %d\n", pl.money, pl.health, pl.steady, pl.weapon, pl.revolverClip, pl.revolverAmmo,
            pl.hasRifle, pl.rifleClip, pl.rifleAmmo, pl.longBarrel, pl.steadyUpgrade, pl.tonics, pl.horseTonics);
    fprintf(f, "pelts %d %d %d %d %d\n", pl.pelts[0], pl.pelts[1], pl.pelts[2], pl.pelts[3], pl.pelts[4]);
    fprintf(f, "record %d %d %d\n", pl.kills, pl.animalsHunted, pl.bountiesDone);
    fprintf(f, "time %d %.3f %.2f\n", env.day, env.timeOfDay, env.cloudCover);
    fprintf(f, "horse %.2f %.2f %.2f %.3f %.1f\n", horse.a.pose.pos.x, horse.a.pose.pos.y, horse.a.pose.pos.z, horse.a.pose.yaw, horse.stamina);
    fprintf(f, "bond %d %.1f\n", horse.bond, horse.bondXP);
    fprintf(f, "places ");
    for (auto& pc : g_world.places) fputc(pc.discovered ? '1' : '0', f);
    fprintf(f, "\n");
    for (size_t i = 0; i < camps.size(); i++) fprintf(f, "camp %zu %d %.2f %d\n", i, camps[i].cleared, camps[i].respawnAt, camps[i].discovered);
    for (size_t i = 0; i < bounties.size(); i++) fprintf(f, "bounty %zu %d\n", i, bounties[i].status);
    fprintf(f, "active %d\n", activeBounty);
    fprintf(f, "waypoint %d %.1f %.1f\n", hasWaypoint, waypoint.x, waypoint.z);
    fprintf(f, "story3 %d %d %d %d\n", chapter, stage, storyPelts, storyFlags);
    fprintf(f, "law %d\n", lawBounty);
    fclose(f);
    PersistFile("save.txt");
    hasSave = true;
    autosaveT = 0; savedChapter = chapter; savedStage = stage;
    return true;
}

bool Game::LoadGame() {
    FILE* f = fopen("save.txt", "r");
    if (!f) return false;
    if (cutActive) EndCutscene();
    ClearActors();
    dialog.clear(); dialogIdx = 0; dialogT = 0; dialogEvent = 0; talkTarget = -1; talkStory = 0;
    NewGame(false);
    notes.clear();
    char line[4096];
    while (fgets(line, sizeof line, f)) {
        char key[32] = {};
        if (sscanf(line, "%31s", key) != 1) continue;
        std::string k = key;
        const char* rest = line + strlen(key);
        if (k == "pos") { sscanf(rest, "%f %f %f %f", &pl.pos.x, &pl.pos.y, &pl.pos.z, &pl.yaw); }
        else if (k == "stats") {
            int hr = 0, lb = 0, su = 0;
            sscanf(rest, "%d %f %f %d %d %d %d %d %d %d %d %d %d", &pl.money, &pl.health, &pl.steady, &pl.weapon, &pl.revolverClip, &pl.revolverAmmo, &hr,
                   &pl.rifleClip, &pl.rifleAmmo, &lb, &su, &pl.tonics, &pl.horseTonics);
            pl.hasRifle = hr; pl.longBarrel = lb; pl.steadyUpgrade = su;
        } else if (k == "pelts") sscanf(rest, "%d %d %d %d %d", &pl.pelts[0], &pl.pelts[1], &pl.pelts[2], &pl.pelts[3], &pl.pelts[4]);
        else if (k == "record") sscanf(rest, "%d %d %d", &pl.kills, &pl.animalsHunted, &pl.bountiesDone);
        else if (k == "time") { sscanf(rest, "%d %f %f", &env.day, &env.timeOfDay, &env.cloudCover); env.cloudTarget = env.cloudCover; }
        else if (k == "horse") sscanf(rest, "%f %f %f %f %f", &horse.a.pose.pos.x, &horse.a.pose.pos.y, &horse.a.pose.pos.z, &horse.a.pose.yaw, &horse.stamina);
        else if (k == "bond") { sscanf(rest, "%d %f", &horse.bond, &horse.bondXP); horse.bond = std::max(1, std::min(horse.bond, 4)); }
        else if (k == "places") {
            char bits[1024] = {};
            sscanf(rest, "%1023s", bits);
            for (size_t i = 0; i < g_world.places.size() && bits[i]; i++) g_world.places[i].discovered = bits[i] == '1';
        } else if (k == "camp") {
            int i, c, d; float r;
            if (sscanf(rest, "%d %d %f %d", &i, &c, &r, &d) == 4 && i >= 0 && i < (int)camps.size()) { camps[i].cleared = c; camps[i].respawnAt = r; camps[i].discovered = d; }
        } else if (k == "bounty") {
            int i, s;
            if (sscanf(rest, "%d %d", &i, &s) == 2 && i >= 0 && i < (int)bounties.size()) bounties[i].status = s;
        } else if (k == "active") sscanf(rest, "%d", &activeBounty);
        else if (k == "waypoint") { int h; sscanf(rest, "%d %f %f", &h, &waypoint.x, &waypoint.z); hasWaypoint = h; }
        else if (k == "story3") sscanf(rest, "%d %d %d %d", &chapter, &stage, &storyPelts, &storyFlags);
        else if (k == "story2") {   // before The Express Box and Ruthie: Spring Thaw and the end move up two
            sscanf(rest, "%d %d %d %d", &chapter, &stage, &storyPelts, &storyFlags);
            if (chapter >= 8) chapter += 2;
        }
        else if (k == "story") {   // a save from before the Sawtooth prologue: chapters move up one, and the end is 9
            sscanf(rest, "%d %d %d", &chapter, &stage, &storyPelts);
            if (chapter >= 7) chapter = kFinalChapter; else if (chapter >= 1) chapter++;
        }
        else if (k == "law") sscanf(rest, "%d", &lawBounty);
    }
    fclose(f);
    pl.pos.y = g_world.FloorHeight(pl.pos.x, pl.pos.z);
    horse.a.pose.pos.y = g_world.Height(horse.a.pose.pos.x, horse.a.pose.pos.z);
    camYaw = pl.yaw;
    env.Recompute();
    npcs.clear();
    SpawnTownsfolk();
    StartPlaying();
    if (chapter == 3 && stage == 1) stage = 0;
    if (cutActive) EndCutscene();
    StoryResume();
    StoryEnsureNpcs();
    StoryRefresh();
    if (chapter >= 1 && chapter < kFinalChapter) { cardT = 0; cardKicker = "CHAPTER " + std::to_string(chapter); cardTitle = objective; } else cardT = -1;
    Notify("Welcome back", Format("Day %d, %s. You have $%d.", env.day, env.ClockString(), pl.money), 5);
    autosaveT = 0; savedChapter = chapter; savedStage = stage;
    return true;
}

// ------------------------------------------------------------------ main update
void Game::Update(float realDt) {
    realDt = std::min(realDt, 0.1f);
    realTime += realDt;
    uiTime += realDt;
    Input& in = Inp();
    hideUiThisFrame = false;
    if (in.Pressed(VK_F12) && state != GS_PHOTO) { g_renderer.RequestScreenshot(); flashT = 0.25f; g_audio.Play(SFX_UI_CLICK, 0.6f); }
    flashT = std::max(0.0f, flashT - realDt);
    saveIconT = std::max(0.0f, saveIconT - realDt);
    fadeIn = std::max(0.0f, fadeIn - realDt * 0.6f);
    for (auto& n : notes) n.t += realDt;
    notes.erase(std::remove_if(notes.begin(), notes.end(), [](const Note& n) { return n.t > n.dur; }), notes.end());

    // mouse capture follows the state
    bool wantCapture = (state == GS_PLAY && screen == SCR_NONE) || state == GS_PHOTO;
    if (wantCapture != g_platform.mouseCaptured && g_platform.focused) g_platform.CaptureMouse(wantCapture);

    switch (state) {
    case GS_LOADING: break;
    case GS_TITLE:
        UpdateTitle(realDt);
        if (in.Pressed(VK_ESCAPE) && (screen == SCR_SETTINGS || screen == SCR_CONTROLS)) { screen = SCR_TITLE_MENU; SaveSettings(); g_audio.Play(SFX_UI_MOVE); }
        break;
    case GS_PLAY: {
        if (screen == SCR_NONE) {
            if (vistaPlace < 0) {
                if (cutActive && dialogT > 0 && Act(VK_ESCAPE, PAD_START | PAD_B)) { SkipCutscene(); g_audio.Play(SFX_UI_MOVE); break; }
                if (Act(VK_ESCAPE, PAD_START)) { screen = SCR_PAUSE; pauseSel = 0; g_audio.Play(SFX_UI_MOVE); break; }
                if (Act('M', PAD_BACK)) { screen = SCR_MAP; Vec3 p = pl.mounted ? horse.a.pose.pos : pl.pos; mapCenter = Vec2(p.x, p.z); mapZoom = 1.6f; g_audio.Play(SFX_UI_MOVE); break; }
                if (Act('P', 0)) { state = GS_PHOTO; photoPos = cam.pos; photoYaw = cam.yaw; photoPitch = cam.pitch; photoFov = g_renderer.settings.fovDeg; g_audio.Play(SFX_UI_CLICK); break; }
                if (in.Pressed(VK_F5)) {
                    if (combatT > 8 && dialogT <= 0 && SaveGame()) Notify("Game saved", "Your progress has been written to save.txt.", 3);
                    else Notify("Can't save now", "Not while you're in a gunfight.", 3);
                }
            }
            float dt = realDt * timeScale;
            UpdatePlay(dt, realDt);
            // autosave: every minute of calm play, and straight after any story progress
            autosaveT += realDt;
            if (!noAutosave && state == GS_PLAY && screen == SCR_NONE && vistaPlace < 0 && combatT > 8 && dialogT <= 0 && !cutActive &&
                !pl.swimming && pl.health > 0 && !(chapter == 1 && stage == 0) &&
                (autosaveT > 60 || chapter != savedChapter || stage != savedStage) && SaveGame())
                saveIconT = 2.5f;
        } else {
            if (in.Pressed(VK_ESCAPE) || (screen == SCR_PAUSE && in.PadPressed(PAD_B | PAD_START))) {
                if (screen == SCR_SETTINGS || screen == SCR_CONTROLS) { screen = settingsReturn; SaveSettings(); }
                else screen = SCR_NONE;
                g_audio.Play(SFX_UI_MOVE);
            } else if (screen == SCR_MAP && (in.Pressed('M') || in.PadPressed(PAD_BACK | PAD_B))) { screen = SCR_NONE; g_audio.Play(SFX_UI_MOVE); }
            else if (screen == SCR_SHOP && in.PadPressed(PAD_B)) screen = SCR_NONE;
            UpdateCamera(0);
        }
        break;
    }
    case GS_PHOTO: UpdatePhoto(realDt); break;
    case GS_DEAD: {
        deathT += realDt;
        timeScale = 0.3f;
        float dt = realDt * timeScale;
        worldTime += dt;
        env.Update(dt, 30, true);
        UpdateNpcs(dt); UpdateAnimals(dt); UpdateBirds(dt); UpdateParticles(dt); UpdateHorse(dt);
        UpdateAmbience(realDt);
        // camera slowly rises away from the body
        float k = Saturate(deathT / 5);
        Vec3 target = pl.pos + Vec3(0, 0.4f, 0);
        cam.pos = target + Vec3(sinf(camYaw + deathT * 0.15f) * (3 + k * 3), 2.0f + k * 5, cosf(camYaw + deathT * 0.15f) * (3 + k * 3));
        cam.pos.y = std::max(cam.pos.y, g_world.GroundHeight(cam.pos.x, cam.pos.z) + 0.5f);
        cam.LookAt(cam.pos, target);
        cam.fov = g_renderer.settings.fovDeg * PI / 180;
        cam.Update((float)g_gfx.width / g_gfx.height);
        if (deathT > 4 && (in.Pressed(VK_RETURN) || in.Pressed(VK_SPACE) || in.Pressed('E') || in.MousePressed(0) || in.PadPressed(PAD_A))) Respawn();
        break;
    }
    }

    // post-processing driven by gameplay
    PostParams& pp = g_renderer.post;
    pp.letterbox = Approach(pp.letterbox, (state == GS_TITLE || vistaPlace >= 0 || (dialogT > 0 && state == GS_PLAY) || (cinematic && pl.mounted && state == GS_PLAY) ||
                                           (state == GS_PHOTO && photoLetterbox)) ? 0.11f : 0.0f, 3.0f, realDt);
    pp.steady = Approach(pp.steady, pl.steadyActive ? 1.0f : 0.0f, 6.0f, realDt);
    pp.damage = Approach(pp.damage, state == GS_DEAD ? 1.0f : Saturate(pl.hurtT * 0.8f + (1 - pl.health / 100) * 0.55f), 4.0f, realDt);
    if (state != GS_TITLE) pp.fade = state == GS_DEAD ? Saturate((deathT - 2.5f) / 1.5f) * 0.85f : std::min(1.0f, fadeIn);
    // filmic grade; golden hour pushes the warmth and colour as the sun gets low
    float golden = Saturate(1.0f - env.sunDir.y * 3.5f) * Saturate(env.sunDir.y * 8.0f + 0.6f) * (1 - env.night);
    float sat = 1.0f + golden * 0.08f, warm = 0.14f + golden * 0.22f, con = 1.16f;
    if (state == GS_PHOTO) {
        switch (photoFilter) {
        case 1: warm = 0.6f; sat = 1.15f; break;
        case 2: warm = 0.9f; sat = 0.35f; con = 1.12f; break;
        case 3: sat = 0.0f; con = 1.18f; warm = 0.0f; break;
        case 4: sat = 1.35f; con = 1.1f; warm = 0.3f; break;
        default: break;
        }
    }
    if (state == GS_DEAD) sat = Lerp(1.0f, 0.2f, Saturate(deathT / 3));
    pp.saturation = sat; pp.warmth = warm; pp.contrast = con;

    // listener
    g_audio.Update(realDt, cam.pos, cam.right);
}

void Game::UpdatePlay(float dt, float realDt) {
    worldTime += dt;
    env.Update(dt, 30, true);
    timeScale = pl.steadyActive ? 0.35f : 1.0f;
    UpdatePlayer(dt, realDt);
    UpdateHorse(dt);
    UpdateCombat(dt, realDt);
    UpdateNpcs(dt);
    if (state == GS_PLAY) UpdateLaw(dt);
    UpdateAnimals(dt);
    UpdateBirds(dt);
    UpdateSpawning(dt);
    UpdateInteractions();
    UpdateTalk(dt);
    UpdateEncounters(dt);
    UpdateTownChatter(dt);
    StoryUpdate(dt, realDt);
    UpdateDiscovery(realDt);
    UpdateParticles(dt);
    UpdateAmbience(realDt);
    UpdateCamera(realDt);
}

// ------------------------------------------------------------------ player on foot
void Game::UpdatePlayer(float dt, float realDt) {
    Input& in = Inp();
    bool control = vistaPlace < 0 && dialogT <= 0;
    pl.hurtT = std::max(0.0f, pl.hurtT - dt);
    pl.drunk = std::max(0.0f, pl.drunk - dt / 40);
    pl.regenDelay -= dt;
    // slow core drain; cores scale regeneration
    pl.healthCore = std::max(0.0f, pl.healthCore - dt * 0.012f);
    pl.staminaCore = std::max(0.0f, pl.staminaCore - dt * 0.016f);
    if (pl.regenDelay <= 0 && pl.health < 100) pl.health = std::min(100.0f, pl.health + dt * (2.5f + pl.healthCore * 0.05f));
    if (!pl.steadyActive) pl.steady = std::min(100.0f, pl.steady + dt * (0.4f + pl.steadyCore * 0.012f));

    // items
    if (control && Act('T', PAD_UP)) {
        if (pl.tonics > 0 && (pl.health < 99 || pl.healthCore < 90)) {
            pl.tonics--; pl.health = 100; pl.healthCore = 100; pl.staminaCore = std::min(100.0f, pl.staminaCore + 40);
            g_audio.Play(SFX_CHIME, 0.5f, 1.3f);
            Notify("Health tonic", Format("Health restored. %d left.", pl.tonics), 3);
        } else if (pl.tonics == 0) Notify("No tonics", "Buy more at the general store.", 3);
    }
    if (control && Act('H', PAD_RB) && !pl.mounted && horseLost) {
        g_audio.Play(SFX_WHISTLE, 0.8f);
        Notify("Juniper", "She's too far off to hear, and too spooked to come. Go and find her.", 4);
    } else if (control && Act('H', PAD_RB) && !pl.mounted) {
        g_audio.Play(SFX_WHISTLE, 0.8f);
        horse.called = true;
        float d = DistanceXZ(horse.a.pose.pos, pl.pos);
        if (d > 300) {   // the horse "was nearby": bring it in from just out of view
            Vec3 back = pl.pos - cam.fwd * 70;
            back.y = g_world.Height(back.x, back.z);
            if (!g_world.InWater(back.x, back.z)) horse.a.pose.pos = back;
        }
    }
    if (control) {
        if (in.Pressed('1')) pl.weapon = 1;
        if (in.Pressed('2') && pl.hasRifle) pl.weapon = 2;
        if ((in.wheel != 0 || in.PadPressed(PAD_LEFT | PAD_RIGHT)) && pl.hasRifle && !pl.aiming) { pl.weapon = pl.weapon == 1 ? 2 : 1; g_audio.Play(SFX_COCK, 0.4f); }
    }

    if (pl.mounted) {
        pl.pos = horse.a.pose.pos; pl.yaw = horse.a.pose.yaw; pl.vel = Vec3(); pl.speed = horse.speed;
        pl.stamina = std::min(100.0f, pl.stamina + dt * 20);
        return;
    }

    // movement input relative to the camera
    Vec2 mv;
    if (control) {
        if (in.Down('W')) mv.y += 1;
        if (in.Down('S')) mv.y -= 1;
        if (in.Down('D')) mv.x += 1;
        if (in.Down('A')) mv.x -= 1;
        if (Length(in.padL) > 0.2f) mv = in.padL;
        if (Act('C', PAD_B)) pl.crouch = !pl.crouch;
    }
    float mvLen = std::min(1.0f, Length(mv));
    Vec3 f = YawToDir(camYaw), r(cosf(camYaw), 0, -sinf(camYaw));
    Vec3 wish = mvLen > 0.01f ? Normalize(f * mv.y + r * mv.x) : Vec3();
    bool wantSprint = (in.Down(VK_SHIFT) || in.PadDown(PAD_A | PAD_LS)) && mvLen > 0.3f && !pl.aiming;
    // winded: once the stamina is spent, no sprinting until it has come back a good way (it used to flick
    // on and off every few frames at empty, pulsing the speed and the FOV: a shaky camera)
    if (pl.stamina <= 1) pl.winded = true;
    if (pl.stamina > 30) pl.winded = false;
    if (pl.winded) wantSprint = false;
    if (wantSprint && pl.crouch) pl.crouch = false;
    pl.sprinting = wantSprint;
    float wh = g_world.Height(pl.pos.x, pl.pos.z);
    float depth = kWaterLevel - wh;
    pl.swimming = depth > 1.35f;
    float maxSpeed = pl.swimming ? 1.7f : (pl.crouch ? 1.5f : (pl.aiming ? 2.1f : (pl.sprinting ? 6.6f : 3.7f)));
    if (depth > 0.4f && !pl.swimming) maxSpeed *= 0.65f;
    // mountains: anything short of a cliff can be climbed, but steep ground is a slow, tiring scramble
    if (!pl.swimming && pl.grounded && mvLen > 0.05f) {
        Vec3 q = pl.pos + wish * 1.2f;
        float grade = (g_world.Height(q.x, q.z) - wh) / 1.2f;
        float slow = SmoothStep(0.45f, 1.7f, grade);
        maxSpeed *= 1 - slow * 0.6f;
        if (pl.sprinting) pl.stamina -= dt * 10 * slow;
        float snowDepth = SmoothStep(g_world.SnowLine(pl.pos.x, pl.pos.z) - 30, g_world.SnowLine(pl.pos.x, pl.pos.z) + 120, wh);
        maxSpeed *= 1 - snowDepth * 0.18f;   // wading through drifts
    }
    if (pl.drunk > 0.2f) wish = Normalize(wish + Vec3(sinf(realTime * 1.3f), 0, cosf(realTime * 0.9f)) * pl.drunk * 0.5f) * (mvLen > 0 ? 1.0f : 0.0f);
    Vec3 targetVel = wish * maxSpeed * mvLen;
    float accel = pl.grounded || pl.swimming ? 10.0f : 1.5f;
    pl.vel.x = Approach(pl.vel.x, targetVel.x, accel, dt);
    pl.vel.z = Approach(pl.vel.z, targetVel.z, accel, dt);
    if (pl.sprinting) { pl.stamina -= dt * 13; pl.regenDelay = std::max(pl.regenDelay, 0.0f); }
    else pl.stamina = std::min(100.0f, pl.stamina + dt * (8 + pl.staminaCore * 0.14f));
    pl.stamina = std::max(0.0f, pl.stamina);

    if (control && pl.grounded && !pl.swimming && Act(VK_SPACE, PAD_X) && pl.stamina > 5) {
        pl.vel.y = 4.8f; pl.grounded = false; pl.stamina -= 6; pl.crouch = false;
        g_audio.Play3D(SFX_GRUNT, pl.pos, 0.25f);
    }
    // horizontal move with slope limit
    Vec3 horiz(pl.vel.x, 0, pl.vel.z);
    Vec3 np = pl.pos + horiz * dt;
    float h0 = g_world.Height(pl.pos.x, pl.pos.z), h1 = g_world.Height(np.x, np.z);
    float step = Length(horiz * dt);
    if (step > 1e-4f && (h1 - h0) / step > 1.9f && pl.grounded) {
        // too steep: try sliding along each axis
        Vec3 ax(np.x, pl.pos.y, pl.pos.z), az(pl.pos.x, pl.pos.y, np.z);
        if ((g_world.Height(ax.x, ax.z) - h0) / std::max(1e-4f, fabsf(np.x - pl.pos.x)) < 1.9f) np = ax;
        else if ((g_world.Height(az.x, az.z) - h0) / std::max(1e-4f, fabsf(np.z - pl.pos.z)) < 1.9f) np = az;
        else np = pl.pos;
    }
    pl.pos.x = np.x; pl.pos.z = np.z;
    pl.pos.x = Clamp(pl.pos.x, -kPlayHalf - 250, kPlayHalf + 250);
    pl.pos.z = Clamp(pl.pos.z, -kPlayHalf - 250, kPlayHalf + 250);
    g_world.Collide(pl.pos, 0.35f);
    // vertical
    float ground = g_world.FloorHeight(pl.pos.x, pl.pos.z);
    if (pl.swimming) {
        float target = kWaterLevel - 1.3f;
        pl.pos.y = Approach(pl.pos.y, target, 6, dt);
        pl.vel.y = 0; pl.grounded = true;
    } else {
        pl.vel.y -= 18.0f * dt;
        pl.pos.y += pl.vel.y * dt;
        if (pl.pos.y <= ground) {
            if (!pl.grounded && pl.vel.y < -11) DamagePlayer((-pl.vel.y - 11) * 9, pl.pos);   // falls hurt
            pl.pos.y = ground; pl.vel.y = 0; pl.grounded = true;
        } else if (pl.pos.y > ground + 0.35f) pl.grounded = false;
        else if (pl.grounded) { pl.pos.y = ground; pl.vel.y = 0; }   // downhill: stay planted, no fall speed build-up
    }
    // facing
    pl.speed = Length(Vec3(pl.vel.x, 0, pl.vel.z));
    if (pl.aiming) pl.yaw = camYaw + 0.05f;
    else if (pl.speed > 0.3f) {
        float want = atan2f(pl.vel.x, pl.vel.z);
        pl.yaw += WrapAngle(want - pl.yaw) * Saturate(dt * 10);
    }
    // animation: bank into turns, airborne tuck, landing dip
    {
        float rate = dt > 0 ? WrapAngle(pl.yaw - pl.prevYaw) / dt : 0;
        pl.prevYaw = pl.yaw;
        pl.lean = Approach(pl.lean, Clamp(rate * pl.speed * 0.035f, -0.22f, 0.22f), 8, dt);
        bool wasAir = pl.air > 0.5f;
        pl.air = Approach(pl.air, (!pl.grounded && !pl.swimming) ? 1.0f : 0.0f, pl.grounded ? 14.0f : 6.0f, dt);
        if (wasAir && pl.grounded) pl.land = 1;
        pl.land = std::max(0.0f, pl.land - dt * 4.0f);
    }
    // footsteps
    float prevPhase = pl.walkPhase;
    if (pl.speed > 0.15f) pl.walkPhase += dt * (2.2f + pl.speed * 1.75f);
    if (floorf(prevPhase / PI) != floorf(pl.walkPhase / PI) && pl.grounded) {
        if (depth > 0.2f) g_audio.Play3D(SFX_SPLASH, pl.pos, 0.18f + pl.speed * 0.03f, g_rng.Range(0.9f, 1.2f));
        else g_audio.Play3D(SFX_STEP, pl.pos, 0.18f + pl.speed * 0.05f, g_rng.Range(0.85f, 1.15f));
        if (pl.sprinting) {
            Vec4 bi = g_world.Biome(pl.pos.x, pl.pos.z);
            if (bi.x + bi.w > 0.5f) EmitDust(pl.pos, 0.3f, Vec3(0.7f, 0.55f, 0.4f));
        }
    }
}

// ------------------------------------------------------------------ horse
void Game::UpdateHorse(float dt) {
    Animal& a = horse.a;
    Input& in = Inp();
    a.pose.saddled = true;
    horse.bumpT = std::max(0.0f, horse.bumpT - dt);
    a.pose.rear = horse.bumpT > 0 ? sinf((1 - horse.bumpT / 1.1f) * PI) : 0;
    float target = 0, turn = 0;
    Vec3 dir = YawToDir(a.pose.yaw);
    bool control = pl.mounted && vistaPlace < 0 && state == GS_PLAY;

    if (pl.mounted) {
        bool fwd = control && (in.Down('W') || in.padL.y > 0.3f);
        bool back = control && (in.Down('S') || in.padL.y < -0.5f);
        if (control && (in.Pressed(VK_SHIFT) || in.PadPressed(PAD_A))) {
            if (horse.stamina > 3) { horse.gallopBoost = std::min(1.0f, horse.gallopBoost + 0.34f); if (horse.gallopBoost > 0.9f && g_rng.Chance(0.2f)) g_audio.Play3D(SFX_SNORT, a.pose.pos, 0.4f); }
            else if (g_rng.Chance(0.5f)) g_audio.Play3D(SFX_WHINNY, a.pose.pos, 0.4f, 1.1f);
        }
        bool holdBoost = control && (in.Down(VK_SHIFT) || in.PadDown(PAD_A));
        horse.gallopBoost = std::max(0.0f, horse.gallopBoost - dt * (holdBoost ? 0.03f : 0.2f));
        if (horse.stamina <= 0.5f) horse.gallopBoost = std::min(horse.gallopBoost, 0.45f);
        if (control && in.Pressed('V')) { cinematic = !cinematic; cineT = 0; Notify(cinematic ? "Cinematic camera" : "Cinematic camera off", cinematic ? (hasWaypoint ? "Hold W and Juniper will follow your waypoint." : "Set a waypoint on the map (M) for auto-riding.") : "", 3); }
        if (fwd) target = Lerp(4.6f, 14.5f, horse.gallopBoost);
        else if (back) target = horse.speed > 0.6f ? 0.0f : -1.3f;
        if (control) {
            if (in.Down('A')) turn -= 1;
            if (in.Down('D')) turn += 1;
            if (fabsf(in.padL.x) > 0.2f) turn = in.padL.x;
        }
        if (cinematic && hasWaypoint && fwd && fabsf(turn) < 0.1f) {
            // auto-steer towards the waypoint, avoiding water and cliffs
            float bestYaw = a.pose.yaw, bestScore = -1e9f;
            Vec3 toW = waypoint - a.pose.pos;
            float wantYaw = atan2f(toW.x, toW.z);
            for (int k = -6; k <= 6; k++) {
                float y = wantYaw + k * 0.2f;
                Vec3 d = YawToDir(y);
                float score = -fabsf(k) * 0.25f - fabsf(WrapAngle(y - a.pose.yaw)) * 0.3f;
                for (float s = 6; s <= 30; s += 8) {
                    Vec3 p = a.pose.pos + d * s;
                    if (g_world.InWater(p.x, p.z, 1.2f)) score -= 3;
                    float g = (g_world.Height(p.x, p.z) - a.pose.pos.y) / s;
                    if (fabsf(g) > 0.55f) score -= 2;
                }
                if (score > bestScore) { bestScore = score; bestYaw = y; }
            }
            turn = Clamp(WrapAngle(bestYaw - a.pose.yaw) * 2.0f, -1, 1);
            target = std::max(target, 8.5f);
            if (DistanceXZ(a.pose.pos, waypoint) < 25) { hasWaypoint = false; cinematic = false; Notify("Arrived", "You've reached your waypoint.", 3); }
        }
        if (horse.gallopBoost > 0.55f && horse.speed > 10) horse.stamina = std::max(0.0f, horse.stamina - dt * 7 * horse.gallopBoost * (1.15f - 0.13f * horse.bond));
        else horse.stamina = std::min(100.0f, horse.stamina + dt * (horse.speed < 6 ? 7.0f : 2.5f) * (0.85f + 0.15f * horse.bond));
    } else {
        // riderless: come when called, otherwise graze
        float d = DistanceXZ(a.pose.pos, pl.pos);
        if (horse.called && state != GS_DEAD) {
            Vec3 to = pl.pos - a.pose.pos;
            float want = atan2f(to.x, to.z);
            turn = Clamp(WrapAngle(want - a.pose.yaw) * 2, -1, 1);
            target = d > 25 ? 12.0f : (d > 8 ? 5.0f : (d > 3.2f ? 1.8f : 0.0f));
            if (d < 3.2f) { horse.called = false; g_audio.Play3D(SFX_SNORT, a.pose.pos, 0.6f); }
        } else {
            horse.idleT -= dt;
            if (horse.idleT < 0) { horse.idleT = g_rng.Range(4, 10); if (g_rng.Chance(0.3f) && DistanceXZ(a.pose.pos, cam.pos) < 40) g_audio.Play3D(SFX_SNORT, a.pose.pos, 0.35f); }
        }
        horse.stamina = std::min(100.0f, horse.stamina + dt * 8);
    }
    if (horse.bumpT > 0) target = 0;

    // slope and water limits
    float h0 = g_world.Height(a.pose.pos.x, a.pose.pos.z);
    float sgn = horse.speed >= 0 ? 1.0f : -1.0f;
    Vec3 ahead = a.pose.pos + dir * 2.5f * sgn;
    float grade = (g_world.Height(ahead.x, ahead.z) - h0) / 2.5f;
    if (grade > 0.5f) target = std::min(target, Lerp(9.0f, 2.2f, SmoothStep(0.5f, 0.95f, grade)));   // horses pick their way up
    if (grade > 1.3f) target = std::min(target, 0.0f);
    float depth = kWaterLevel - h0;
    bool swimming = depth > 1.5f;
    if (swimming) target = Clamp(target, -1.0f, 2.6f);
    else if (depth > 0.5f) target = std::min(target, 5.0f);

    float rate = target > horse.speed ? 2.2f : 3.5f;
    horse.speed = Approach(horse.speed, target, rate, dt);
    if (fabsf(horse.speed) < 0.02f && target == 0) horse.speed = 0;
    float turnRate = Lerp(2.3f, 1.05f, Saturate(fabsf(horse.speed) / 14));
    if (fabsf(horse.speed) < 0.3f && pl.mounted) turnRate = 1.6f;   // turn on the spot
    a.pose.yaw = WrapAngle(a.pose.yaw + turn * turnRate * dt);
    dir = YawToDir(a.pose.yaw);
    Vec3 np = a.pose.pos + dir * horse.speed * dt;
    np.x = Clamp(np.x, -kPlayHalf - 250, kPlayHalf + 250);
    np.z = Clamp(np.z, -kPlayHalf - 250, kPlayHalf + 250);
    Vec3 before = np;
    g_world.Collide(np, 0.85f);
    if (DistanceXZ(before, np) > 0.02f && horse.speed > 8.5f && horse.bumpT <= 0) {
        horse.bumpT = 1.1f; horse.speed = 0; horse.gallopBoost = 0;
        g_audio.Play3D(SFX_WHINNY, np, 0.9f);
        shake = 0.5f;
    }
    a.pose.pos.x = np.x; a.pose.pos.z = np.z;
    float ground = g_world.FloorHeight(np.x, np.z);
    a.pose.pos.y = swimming ? Approach(a.pose.pos.y, kWaterLevel - 1.25f, 5, dt) : Approach(a.pose.pos.y, ground, 25, dt);
    // pitch to the slope, roll into turns
    float hf = g_world.Height(np.x + dir.x * 1.2f, np.z + dir.z * 1.2f), hb = g_world.Height(np.x - dir.x * 1.2f, np.z - dir.z * 1.2f);
    float pitchWant = swimming ? 0 : -atanf((hf - hb) / 2.4f) * 0.85f;
    a.pose.pitch = Approach(a.pose.pitch, pitchWant, 8, dt);
    a.pose.roll = Approach(a.pose.roll, -turn * Saturate(horse.speed / 10) * 0.12f, 4, dt);
    a.pose.speed = fabsf(horse.speed);
    a.pose.headLow = Approach(a.pose.headLow, (!pl.mounted && !horse.called && fabsf(horse.speed) < 0.1f && fmodf(worldTime, 14) < 8) ? 1.0f : 0.0f, 1.5f, dt);
    float prevPhase = a.pose.phase;
    a.pose.phase += dt * (fabsf(horse.speed) > 0.05f ? 0.55f + fabsf(horse.speed) * 0.105f : 0.0f);
    // hooves
    int beats = a.pose.speed > 7 ? 4 : 2;
    if (floorf(prevPhase * beats) != floorf(a.pose.phase * beats)) {
        if (swimming || depth > 0.3f) g_audio.Play3D(SFX_SPLASH, a.pose.pos, 0.3f, g_rng.Range(0.8f, 1.1f));
        else g_audio.Play3D(SFX_HOOF, a.pose.pos, 0.25f + a.pose.speed * 0.04f, g_rng.Range(0.85f, 1.15f), 16);
        if (a.pose.speed > 6 && !swimming) {
            Vec4 bi = g_world.Biome(a.pose.pos.x, a.pose.pos.z);
            float dusty = bi.x + bi.w * 0.8f + 0.15f;
            EmitDust(a.pose.pos - dir * 0.8f, Saturate(dusty) * (a.pose.speed / 14), Vec3(0.72f, 0.58f, 0.42f));
        }
    }
}

// ------------------------------------------------------------------ camera
void Game::UpdateCamera(float realDt) {
    Input& in = Inp();
    float aspect = (float)g_gfx.width / std::max(1u, g_gfx.height);
    GfxSettings& gs = g_renderer.settings;
    if (realDt <= 0) { cam.Update(aspect); return; }
    bool look = vistaPlace < 0 && state == GS_PLAY && dialogT <= 0;
    float sens = 0.0022f * opts.mouseSens * (pl.aiming ? 0.6f : 1.0f);
    float dx = 0, dy = 0;
    if (look && g_platform.mouseCaptured) { dx = in.mouseDX * sens; dy = in.mouseDY * sens; }
    if (look && Length(in.padR) > 0.15f) { dx += in.padR.x * 2.6f * realDt * (pl.aiming ? 0.5f : 1.0f); dy -= in.padR.y * 1.8f * realDt * (pl.aiming ? 0.5f : 1.0f); }
    if (opts.invertY) dy = -dy;
    // aim assist: raising the gun swings the view onto the nearest threat near the reticle; while aiming,
    // the look slows over a target and drifts onto it.
    float assistW = 0, aYaw = 0, aPitch = 0;
    const bool snapping = look && aimSnapT > 0;
    if (look && (snapping || (pl.aiming && pl.aimBlend > 0.5f))) {
        const float cone = snapping ? 0.6f : 0.12f;   // raising the gun swings onto a threat within ~35 degrees; after that ~7
        float best = cone, cp = cosf(camPitch);
        auto consider = [&](const Vec3& t) {
            Vec3 d = t - cam.pos; float L = Length(d);
            if (L < 2.0f || L > 130.0f) return;
            d = d / L;
            float ey = WrapAngle(atan2f(d.x, d.z) - camYaw), ep = -asinf(Clamp(d.y, -1.0f, 1.0f)) - camPitch;
            float a = sqrtf(ey * ey * cp * cp + ep * ep);
            if (a < best && g_world.LineOfSight(cam.pos, t)) { best = a; aYaw = ey; aPitch = ep; assistW = 1 - a / cone; }
        };
        for (auto& n : npcs)
            if (n.state != NS_DEAD && AimTarget(n)) consider(n.pose.pos + Vec3(0, n.pose.sitting ? 0.85f : 1.3f, 0));
        for (auto& a : animals)
            if (a.state != AS_DEAD && !a.hits.empty() && !a.scripted && a.herd != TAG_DUCHESS) consider(a.hits[0].c);
    }
    float friction = 1 - 0.45f * assistW;
    dx *= friction; dy *= friction;
    camYaw = WrapAngle(camYaw + dx);
    camPitch = Clamp(camPitch + dy, -1.15f, 1.2f);
    if (assistW > 0) {
        float k = snapping ? Saturate(realDt * 16.0f) : Saturate(realDt * 4.0f) * assistW * 0.8f;
        camYaw = WrapAngle(camYaw + aYaw * k); camPitch = Clamp(camPitch + aPitch * k, -1.15f, 1.2f);
    }
    if (fabsf(dx) + fabsf(dy) > 1e-4f) camIdle = 0; else camIdle += realDt;
    if (pl.mounted && horse.speed > 2 && camIdle > 1.6f && !pl.aiming) {
        camYaw += WrapAngle(horse.a.pose.yaw - camYaw) * Saturate(realDt * 1.4f);
        camPitch = Approach(camPitch, 0.12f, 1.0f, realDt);
    }
    float distWant = pl.mounted ? (pl.aiming ? 3.0f : 5.4f + fabsf(horse.speed) * 0.09f) : (pl.aiming ? 2.2f : (pl.crouch ? 2.9f : 3.4f));
    if (state == GS_DEAD) distWant = 4;
    camDist = Approach(camDist, distWant, 6, realDt);
    float shoulderWant = pl.aiming ? 0.85f : (pl.mounted ? 0.35f : 0.6f);
    camShoulder = Approach(camShoulder, shoulderWant, 6, realDt);
    Vec3 target = PlayerHead() + Vec3(0, (pl.mounted ? 0.15f : 0.08f) + pl.aimBlend * 0.14f, 0);
    if (Distance(camSmoothTarget, target) > 6) camSmoothTarget = target;
    camSmoothTarget = Approach(camSmoothTarget, target, pl.mounted ? 14.0f : 20.0f, realDt);
    // height follows softer than the ground: running over bumps and up the porch step shouldn't jolt the view
    float yRate = pl.mounted ? 9.0f : (pl.grounded ? 8.0f : 14.0f);
    if (fabsf(camSmoothYPrev - target.y) > 4) camSmoothYPrev = target.y;
    camSmoothTarget.y = Approach(camSmoothYPrev, target.y, yRate, realDt);
    camSmoothYPrev = camSmoothTarget.y;
    Vec3 fwd = YawPitchToDir(camYaw, camPitch);
    Vec3 right(cosf(camYaw), 0, -sinf(camYaw));
    Vec3 pivot = camSmoothTarget + right * camShoulder;
    Vec3 back = -fwd;
    float maxD = camDist, t;
    if (g_world.Raycast(pivot, back, maxD + 0.4f, t)) maxD = std::min(maxD, t - 0.4f);
    float tp = g_world.RaycastProps(pivot, back, maxD + 0.3f, nullptr);
    if (tp < maxD + 0.3f) maxD = std::min(maxD, tp - 0.3f);
    // indoors: pull the camera in and keep it under the ceiling
    int inside = g_world.InteriorAt(pl.pos, 0.3f);
    if (inside >= 0 && !pl.mounted) maxD = std::min(maxD, 2.3f);
    maxD = std::max(0.4f, maxD);
    // pull in at once when something gets between us (no clipping), ease back out: posts and rails
    // sliding past used to snap the camera in and out every few steps
    if (maxD < camPullD || camPullD <= 0) camPullD = maxD; else camPullD = Approach(camPullD, maxD, 3.5f, realDt);
    maxD = camPullD;
    Vec3 pos = pivot + back * maxD;
    pos.y = std::max(pos.y, g_world.Height(pos.x, pos.z) + 0.35f);
    if (inside >= 0) {
        const Interior& in = g_world.interiors[inside];
        pos.y = std::min(pos.y, in.pos.y + in.ceil - 0.3f);
        pos.y = std::max(pos.y, in.pos.y + in.s.floor + 0.4f);
    }
    if (shake > 0) {
        shake = std::max(0.0f, shake - realDt * 2.5f);
        pos += Vec3(g_rng.Range(-1, 1), g_rng.Range(-1, 1), g_rng.Range(-1, 1)) * shake * 0.06f;
    }
    cam.pos = pos; cam.yaw = camYaw; cam.pitch = camPitch;
    cam.roll = pl.drunk > 0 ? sinf(realTime * 0.7f) * pl.drunk * 0.08f : 0;
    float fov = gs.fovDeg * (pl.aiming ? 0.72f : 1.0f) + (pl.mounted ? Saturate((fabsf(horse.speed) - 9) / 5) * 6 : 0) + (pl.sprinting ? 3 : 0);
    if (pl.steadyActive) fov *= 0.9f;
    static float fovSmooth = 62;
    fovSmooth = Approach(fovSmooth, fov, 8, realDt);
    cam.fov = fovSmooth * PI / 180;

    // cinematic riding camera
    if (cinematic && pl.mounted && !pl.aiming && vistaPlace < 0) {
        cineT += realDt;
        if (cineT > 8) { cineT = 0; cineShot = (cineShot + 1) % 3; }
        Vec3 hp = horse.a.pose.pos, hd = YawToDir(horse.a.pose.yaw), hr(hd.z, 0, -hd.x);
        Vec3 eye, at;
        if (cineShot == 0) { eye = hp + hr * 6.5f + hd * (2 - cineT * 0.2f) + Vec3(0, 1.4f, 0); at = hp + Vec3(0, 1.8f, 0) + hd * 2; }
        else if (cineShot == 1) { eye = hp + hd * 9 - hr * 3 + Vec3(0, 1.9f, 0); at = hp + Vec3(0, 1.7f, 0); }
        else { eye = hp - hd * 15 + hr * 2 + Vec3(0, 6, 0); at = hp + hd * 25 + Vec3(0, 1, 0); }
        eye.y = std::max(eye.y, g_world.GroundHeight(eye.x, eye.z) + 0.8f);
        static Vec3 eyeS = eye, atS = at;
        if (cineT < realDt * 1.5f || Distance(eyeS, eye) > 40) { eyeS = eye; atS = at; }
        eyeS = Approach(eyeS, eye, 4, realDt); atS = Approach(atS, at, 6, realDt);
        cam.LookAt(eyeS, atS);
        cam.fov = 50 * PI / 180;
    }
    // conversation camera: establishing two-shot, then over-the-shoulder cuts that keep to one side of the line
    if (dialogT > 0 && state == GS_PLAY) {
        Vec3 A = PlayerHead() + Vec3(0, 0.02f, 0), eye, at;
        static size_t lastLine = (size_t)-1;
        static Vec3 eyeS, atS;
        bool cut = lastLine != dialogIdx;
        lastLine = dialogIdx;
        if (talkTarget >= 0 && talkTarget < (int)npcs.size()) {
            const Npc& n = npcs[talkTarget];
            Vec3 Bh = n.pose.pos + Vec3(0, n.pose.sitting ? 1.02f : 1.6f, 0);
            Vec3 d = Bh - A; d.y = 0;
            float len = std::max(0.6f, Length(d)); d = d / len;
            Vec3 side(d.z, 0, -d.x);
            // a shot is usable if nothing (props, terrain, the horse) sits between the lens and the subject
            Vec3 hb = horse.a.pose.pos + Vec3(0, 1.3f, 0);
            auto clear = [&](const Vec3& e, const Vec3& t) {
                Vec3 inside = e; if (g_world.Collide(inside, 0.35f)) return false;   // lens inside or against a wall
                Vec3 v = t - e; float L = Length(v); if (L < 0.05f) return true; v = v / L;
                if (g_world.RaycastProps(e, v, L - 0.25f, nullptr) < L - 0.3f) return false;
                float tt; if (g_world.Raycast(e, v, L - 0.2f, tt)) return false;
                float k = Clamp(Dot(hb - e, v), 0.0f, L);
                if (Distance(e + v * k, hb) < 1.0f) return false;   // horse in the way
                return true;
            };
            bool wide = dialogIdx == 0 && dialogT < 2.6f;
            bool pTalk = DialogSpeakerIsPlayer();
            Vec3 subj = wide ? (A + Bh) * 0.5f - Vec3(0, 0.12f, 0) : (pTalk ? A - Vec3(0, 0.05f, 0) : Bh - Vec3(0, 0.05f, 0));
            Vec3 from = pTalk ? Bh : A;
            static const float sides[4] = {1, -1, 0.6f, -0.6f};
            bool found = false;
            Vec3 mid = (A + Bh) * 0.5f;
            for (int c = 0; c < 4 && !found; c++) {
                float sg = sides[c];
                Vec3 e = wide ? mid + side * (sg * (2.3f + len * 0.5f)) - d * 0.3f + Vec3(0, 0.15f, 0)
                              : from + (pTalk ? d : -d) * 1.05f + side * (0.5f * sg) + Vec3(0, 0.05f, 0);
                if (clear(e, wide ? A : subj) && (!wide || clear(e, Bh))) { eye = e; found = true; }
            }
            // fallback: a side-on medium shot of the speaker from whichever side is open
            for (int c = 0; c < 2 && !found; c++) {
                Vec3 e = subj + side * (c ? -2.1f : 2.1f) + (pTalk ? d : -d) * 0.6f + Vec3(0, 0.1f, 0);
                if (clear(e, subj)) { eye = e; found = true; }
            }
            if (!found) eye = from + (pTalk ? d : -d) * 0.7f + Vec3(0, 0.25f, 0);   // tight over the shoulder as a last resort
            at = subj;
            if (wide) cut = dialogT < 0.05f;
        } else {   // thinking aloud: behind the shoulder, looking out where he looks
            Vec3 f = YawToDir(pl.mounted ? horse.a.pose.yaw : pl.yaw), side(f.z, 0, -f.x);
            if (dialogIdx % 2 == 0) { eye = A - f * 1.9f + side * 0.75f + Vec3(0, 0.25f, 0); at = A + f * 40 - Vec3(0, 3, 0); }
            else { eye = A + f * 1.4f - side * 0.55f + Vec3(0, 0.02f, 0); at = A; }
        }
        eye.y = std::max(eye.y, g_world.GroundHeight(eye.x, eye.z) + 0.4f);
        eye += (at - eye) * std::min(dialogT * 0.015f, 0.08f);   // slow push-in
        if (cut) { eyeS = eye; atS = at; }
        eyeS = Approach(eyeS, eye, 3, realDt); atS = Approach(atS, at, 4, realDt);
        cam.LookAt(eyeS, atS);
        cam.fov = 38 * PI / 180;
        float cf = 40;
        if (CutsceneCamera(eye, at, cf)) { cam.LookAt(eye, at); cam.fov = cf * PI / 180; }
    }
    // vista cinematic
    if (vistaPlace >= 0) {
        const Place& vp = g_world.places[vistaPlace];
        float k = SmoothStep(0, 1.6f, vistaT) * (1 - SmoothStep(6.0f, 7.0f, vistaT));
        Vec3 vd = YawToDir(vp.viewYaw + (vistaT - 3.5f) * 0.035f);
        Vec3 eye = vp.pos + Vec3(0, 11.0f, 0) + vd * 6 + Vec3(vd.z, 0, -vd.x) * 1.0f;   // above the treeline
        for (float s = 0; s <= 80; s += 10) { Vec3 q = eye + vd * s; eye.y = std::max(eye.y, g_world.Height(q.x, q.z) + 9.0f); }
        Vec3 at = eye + vd * 100 + Vec3(0, -9, 0);
        Camera vc; vc.LookAt(eye, at);
        cam.pos = Lerp(cam.pos, eye, k);
        cam.yaw = cam.yaw + WrapAngle(vc.yaw - cam.yaw) * k;
        cam.pitch = Lerp(cam.pitch, vc.pitch, k);
        cam.fov = Lerp(cam.fov, 52 * PI / 180, k);
    }
    cam.Update(aspect);
}

// ------------------------------------------------------------------ combat
void Game::UpdateCombat(float dt, float realDt) {
    Input& in = Inp();
    bool control = vistaPlace < 0 && !pl.swimming && pl.mountT <= 0 && dialogT <= 0;
    pl.fireCd -= dt;
    pl.recoil = std::max(0.0f, pl.recoil - dt * 5);
    hitMarker = std::max(0.0f, hitMarker - realDt);
    killMarker = std::max(0.0f, killMarker - realDt);
    for (auto& tl : tempLights) tl.life -= dt;
    tempLights.erase(std::remove_if(tempLights.begin(), tempLights.end(), [](const TempLight& l) { return l.life <= 0; }), tempLights.end());

    // aim: right mouse, controller trigger, or Q. Hold Q to aim; a quick tap locks aim on until Q is tapped again,
    // so a trackpad only ever needs a click to shoot.
    if (in.Down('Q')) aimKeyT += realDt;
    else {
        if (aimKeyT > 0 && aimKeyT < 0.22f && control) { aimLock = !aimLock; if (!aimLock) g_audio.Play(SFX_UI_MOVE, 0.3f); }
        aimKeyT = 0;
    }
    if (!control || state != GS_PLAY || in.Pressed(VK_SHIFT)) aimLock = false;
    bool aimInput = in.MouseDown(1) || in.padLT > 0.4f || in.Down('Q') || aimLock;
    bool wantAim = control && aimInput;
    if (wantAim && !pl.aiming) { g_audio.Play(SFX_COCK, 0.25f, pl.weapon == 2 ? 0.8f : 1.1f); aimSnapT = 0.3f; }
    aimSnapT = pl.aiming || wantAim ? std::max(0.0f, aimSnapT - realDt) : 0.0f;
    pl.aiming = wantAim;
    pl.aimBlend = Approach(pl.aimBlend, pl.aiming ? 1.0f : 0.0f, 12, realDt);
    if (pl.aiming && pl.crouch == false && pl.mounted == false) pl.sprinting = false;

    // reloading
    int& clip = pl.weapon == 2 ? pl.rifleClip : pl.revolverClip;
    int& reserve = pl.weapon == 2 ? pl.rifleAmmo : pl.revolverAmmo;
    int clipMax = pl.weapon == 2 ? 8 : 6;
    if (pl.reloadT > 0) {
        pl.reloadT -= dt;
        if (pl.reloadT <= 0) {
            int take = std::min(clipMax - clip, reserve);
            clip += take; reserve -= take;
            g_audio.Play(SFX_COCK, 0.5f);
        }
    } else if (control && (Act('R', PAD_X) || (clip == 0 && reserve > 0 && in.MousePressed(0))) && clip < clipMax && reserve > 0) {
        pl.reloadT = pl.weapon == 2 ? 2.3f : 1.7f;
        g_audio.Play(SFX_RELOAD, 0.6f, pl.weapon == 2 ? 0.85f : 1.0f);
        pl.steadyActive = false;
    }

    // Steady Hand: slow time while aiming
    if (control && Act('F', PAD_LB)) {
        if (pl.steadyActive) pl.steadyActive = false;
        else if (pl.aiming && pl.steady > 12) { pl.steadyActive = true; g_audio.Play(SFX_HIT, 0.5f, 0.5f); }
        else if (!pl.aiming) Notify("Steady Hand", "Aim first (hold Q, tap Q to lock, or right mouse), then press F to slow time.", 4);
    }
    if (pl.steadyActive) {
        pl.steady -= realDt * (pl.steadyUpgrade ? 6.5f : 10.0f);
        if (pl.steady <= 0 || !pl.aiming) { pl.steady = std::max(0.0f, pl.steady); pl.steadyActive = false; }
    }

    // aim point from the camera
    {
        Vec3 o = cam.pos + cam.fwd * std::max(0.0f, camDist - 0.2f), d = cam.fwd;
        float best = 600, t;
        aimOnTarget = false;
        if (g_world.Raycast(o, d, best, t)) best = t;
        float tp = g_world.RaycastProps(o, d, best, nullptr);
        if (tp < best) best = tp;
        for (auto& n : npcs) {
            if (n.state == NS_DEAD) continue;
            for (auto& hs : n.hits) if (RaySphere(o, d, hs.c, hs.r, t) && t < best) { best = t; aimOnTarget = n.role != ROLE_TOWN && n.role != ROLE_SHERIFF; }
        }
        for (auto& a : animals) {
            if (a.state == AS_DEAD) continue;
            for (auto& hs : a.hits) if (RaySphere(o, d, hs.c, hs.r, t) && t < best) { best = t; aimOnTarget = true; }
        }
        aimPoint = o + d * best;
    }

    bool trigger = control && (in.MousePressed(0) || (in.padRT > 0.5f && !(in.padPrev & PAD_RT)));
    if (trigger && pl.reloadT <= 0 && pl.fireCd <= 0) {
        if (clip > 0) FirePlayerWeapon();
        else { g_audio.Play(SFX_EMPTY, 0.6f); pl.fireCd = 0.3f; if (reserve == 0) Notify("Out of ammunition", "Buy cartridges at the general store, or loot fallen outlaws.", 3); }
    }
}

void Game::FirePlayerWeapon() {
    bool rifle = pl.weapon == 2;
    int& clip = rifle ? pl.rifleClip : pl.revolverClip;
    clip--;
    pl.fireCd = rifle ? 0.8f : 0.34f;
    pl.recoil = 1;
    Vec3 muzzle = PlayerAimOrigin();
    Vec3 dir = Normalize(aimPoint - muzzle);
    if (Dot(dir, cam.fwd) < 0.3f) dir = cam.fwd;
    float spread = rifle ? 0.0025f : (pl.longBarrel ? 0.0045f : 0.0065f);
    if (!pl.aiming) spread += 0.028f;
    spread += (pl.mounted ? fabsf(horse.speed) * 0.0018f : pl.speed * 0.004f);
    if (pl.drunk > 0) spread += pl.drunk * 0.02f;
    if (pl.steadyActive) spread = 0;
    if (spread > 0) {
        Vec3 r = Normalize(Cross(Vec3(0, 1, 0), dir)), u = Cross(dir, r);
        float a = g_rng.Range(0, TAU), m = sqrtf(g_rng.F()) * spread;
        dir = Normalize(dir + r * cosf(a) * m + u * sinf(a) * m);
    }
    float maxT = rifle ? 520.0f : 280.0f;
    // a shot that only just misses a threat (within ~2.5 degrees while aiming) finds the body
    if (pl.aiming) {
        float bestA = rifle ? 0.035f : 0.045f;
        Vec3 pull;
        bool found = false;
        auto consider = [&](const Vec3& c) {
            Vec3 d = c - muzzle; float L = Length(d);
            if (L < 1.5f || L > maxT) return;
            float a = acosf(Clamp(Dot(d / L, dir), -1.0f, 1.0f));
            if (a < bestA && g_world.LineOfSight(muzzle, c)) { bestA = a; pull = d / L; found = true; }
        };
        for (auto& n : npcs) if (n.state != NS_DEAD && AimTarget(n)) for (auto& hs : n.hits) if (hs.part == 0) consider(hs.c);
        for (auto& a : animals) if (a.state != AS_DEAD && !a.hits.empty() && !a.scripted && a.herd != TAG_DUCHESS) consider(a.hits[0].c);
        if (found) dir = pull;
    }
    float best = maxT, t;
    int hitKind = 0;   // 0 nothing, 1 terrain, 2 prop, 3 npc, 4 animal
    int hitIndex = -1, hitPart = 0, prop = -1;
    if (g_world.Raycast(muzzle, dir, maxT, t)) { best = t; hitKind = 1; }
    float tp = g_world.RaycastProps(muzzle, dir, best, &prop);
    if (tp < best && prop >= 0) { best = tp; hitKind = 2; }
    for (size_t i = 0; i < npcs.size(); i++) {
        if (npcs[i].state == NS_DEAD) continue;
        for (auto& hs : npcs[i].hits)
            if (RaySphere(muzzle, dir, hs.c, hs.r, t) && t < best) { best = t; hitKind = 3; hitIndex = (int)i; hitPart = hs.part; }
    }
    for (size_t i = 0; i < animals.size(); i++) {
        if (animals[i].state == AS_DEAD) continue;
        for (auto& hs : animals[i].hits)
            if (RaySphere(muzzle, dir, hs.c, hs.r, t) && t < best) { best = t; hitKind = 4; hitIndex = (int)i; hitPart = hs.part; }
    }
    Vec3 hit = muzzle + dir * best;
    Shot(muzzle, hit, true, rifle);
    float mult = (rifle ? 1.0f : (pl.longBarrel ? 1.35f : 1.0f)) * (pl.steadyActive ? 1.5f : 1.0f);
    if (hitKind == 3) {
        Npc& n = npcs[hitIndex];
        float dmg = hitPart == 1 ? 999.0f : (hitPart == 0 ? (rifle ? 90.0f : 60.0f) : (rifle ? 55.0f : 40.0f));
        dmg *= mult;
        n.hp -= dmg; n.flash = 1;
        { Vec3 rgt(cosf(n.pose.yaw), 0, -sinf(n.pose.yaw)); n.pose.hurt = 1; n.pose.hurtSide = Dot(dir, rgt) > 0 ? -1.0f : 1.0f; }
        EmitImpact(hit, -dir, 2);
        hitMarker = 0.25f;
        g_audio.Play3D(SFX_HIT, hit, 0.6f);
        if (n.hp <= 0) {
            KillNpc(n, dir);
            if (n.role == ROLE_OUTLAW || n.role == ROLE_LEADER || n.role == ROLE_LAWMAN) { killMarker = 0.5f; pl.kills++; pl.steady = std::min(100.0f, pl.steady + 12); if (hitPart == 1) Notify("Headshot", "", 1.5f); }
        }
        if (n.role == ROLE_TOWN || n.role == ROLE_SHERIFF || n.role == ROLE_LAWMAN) {
            // no fines: a crime is only a crime if someone saw it (Law.cpp)
            Crime(n, n.state == NS_DEAD);
            if (n.role == ROLE_LAWMAN && n.state != NS_DEAD && !n.mounted) n.state = NS_COMBAT;
        } else if (n.state != NS_DEAD) {
            if (n.camp >= 0) AlertCamp(n.camp, pl.pos);
            n.state = NS_COMBAT;
        }
    } else if (hitKind == 4) {
        Animal& a = animals[hitIndex];
        float dmg = hitPart == 1 ? 999.0f : (rifle ? 95.0f : 48.0f);
        a.hp -= dmg * mult; a.flash = 1;
        EmitImpact(hit, -dir, 2);
        hitMarker = 0.25f;
        if (a.hp <= 0) { KillAnimal(a); killMarker = 0.4f; }
        else if (a.sp == SP_WOLF || (a.sp == SP_BISON && g_rng.Chance(0.3f))) { a.state = AS_CHARGE; a.timer = 12; }
        else { a.state = AS_FLEE; a.timer = 10; }
    } else if (hitKind == 1) {
        bool water = hit.y < kWaterLevel + 0.05f;
        EmitImpact(hit, g_world.Normal(hit.x, hit.z), water ? 3 : (g_world.Normal(hit.x, hit.z).y < 0.7f ? 4 : 0));
        if (!water && g_rng.Chance(0.25f)) g_audio.Play3D(SFX_RICOCHET, hit, 0.5f, g_rng.Range(0.8f, 1.3f));
    } else if (hitKind == 2) {
        float mat = g_world.props[prop].material;
        EmitImpact(hit, -dir, mat == MAT_ROCK ? 4 : 1);
        if (mat == MAT_ROCK || mat == MAT_METAL) g_audio.Play3D(SFX_RICOCHET, hit, 0.5f, g_rng.Range(0.8f, 1.3f));
    }
    GunshotHeard(muzzle, rifle ? 260.0f : 190.0f);
    if (clip == 0) {
        int& reserve = rifle ? pl.rifleAmmo : pl.revolverAmmo;
        if (reserve > 0) { pl.reloadT = rifle ? 2.3f : 1.7f; g_audio.Play(SFX_RELOAD, 0.6f); pl.steadyActive = false; }
    }
}

void Game::Shot(const Vec3& from, const Vec3& to, bool fromPlayer, bool rifle) {
    Vec3 d = Normalize(to - from);
    EmitMuzzle(from, d);
    float len = Distance(from, to);
    // tracer streak
    Particle tr; tr.pos = from + d * std::min(len * 0.5f, 30.0f); tr.vel = d * 400; tr.maxLife = std::min(0.12f, len / 400); tr.size = 0.02f;
    tr.color = Vec4(4.0f, 3.2f, 2.0f, 0.8f); tr.type = 2; tr.stretch = d; tr.stretchLen = std::min(len, 14.0f); tr.additive = true;
    Emit(tr);
    TempLight tl; tl.pos = from; tl.radius = 9; tl.life = 0.07f; tl.color = Vec3(9, 6, 3);
    tempLights.push_back(tl);
    if (fromPlayer) {
        g_audio.Play(rifle ? SFX_RIFLE : SFX_REVOLVER, 0.9f, g_rng.Range(0.95f, 1.05f));
        shake = std::max(shake, rifle ? 0.5f : 0.3f);
        g_platform.Rumble(0.4f, 0.8f, 0.12f);
    } else {
        float dist = Distance(from, cam.pos);
        g_audio.Play3D(dist > 120 ? SFX_SHOT_FAR : (rifle ? SFX_RIFLE : SFX_REVOLVER), from, dist > 120 ? 1.0f : 0.8f, g_rng.Range(0.9f, 1.1f), 40);
    }
}

void Game::DamagePlayer(float amount, const Vec3& from) {
    if (state != GS_PLAY) return;
    if (pl.mounted) amount *= 0.85f;
    pl.health -= amount;
    pl.hurtT = 1; pl.regenDelay = 4;
    shake = std::max(shake, 0.5f);
    g_audio.Play(SFX_HURT, 0.7f, g_rng.Range(0.9f, 1.1f));
    g_platform.Rumble(0.8f, 0.4f, 0.25f);
    if (pl.health <= 0) KillPlayer();
}

void Game::KillPlayer() {
    pl.health = 0;
    state = GS_DEAD; deathT = 0; screen = SCR_NONE;
    if (pl.mounted) { pl.mounted = false; pl.pos = horse.a.pose.pos + Vec3(cosf(horse.a.pose.yaw) * -1.2f, 0, sinf(horse.a.pose.yaw) * 1.2f); pl.pos.y = g_world.Height(pl.pos.x, pl.pos.z); }
    pl.steadyActive = false; pl.aiming = false; cinematic = false;
    g_audio.Play(SFX_DEATH, 0.9f);
    g_audio.SetMusic(MUSIC_NONE);
}

void Game::Respawn() {
    LawOnDeath();
    int lost = pl.money / 10;
    pl.money -= lost;
    pl.health = 100; pl.stamina = 100; pl.healthCore = 60; pl.hurtT = 0;
    pl.revolverAmmo = std::max(pl.revolverAmmo, 12);
    // come to near where you fell: a calm spot a short way off, pulled back from any outlaw camp close by
    Vec3 died = pl.pos, base = died;
    float campD = 1e9f; Vec3 campAt;
    for (auto& c : camps) {
        if (c.cleared || c.place < 0) continue;
        float d = DistanceXZ(died, g_world.places[c.place].pos);
        if (d < campD) { campD = d; campAt = g_world.places[c.place].pos; }
    }
    if (campD < 150) {
        Vec3 away = died - campAt; away.y = 0;
        away = Length(away) > 1 ? Normalize(away) : Vec3(1, 0, 0);
        base = campAt + away * 150;
    }
    pl.pos = RandomLandPoint(base, campD < 150 ? 0.0f : 20.0f, campD < 150 ? 25.0f : 50.0f);
    pl.pos.y = g_world.FloorHeight(pl.pos.x, pl.pos.z);
    { Vec3 look = (campD < 150 ? campAt : died) - pl.pos; pl.yaw = Length(Vec3(look.x, 0, look.z)) > 1 ? atan2f(look.x, look.z) : pl.yaw; }
    pl.vel = Vec3(); pl.mounted = false; pl.crouch = false;
    horse.a.pose.pos = RandomLandPoint(pl.pos, 4, 8); horse.a.pose.yaw = pl.yaw; horse.speed = 0; horse.called = false;
    env.timeOfDay += 3; if (env.timeOfDay >= 24) { env.timeOfDay -= 24; env.day++; }
    env.Recompute();
    // outlaws regroup
    npcs.erase(std::remove_if(npcs.begin(), npcs.end(), [](const Npc& n) { return n.role == ROLE_OUTLAW || n.role == ROLE_LEADER; }), npcs.end());
    for (auto& c : camps) c.spawned = false;
    animals.erase(std::remove_if(animals.begin(), animals.end(), [](const Animal& a) { return a.sp == SP_WOLF; }), animals.end());
    state = GS_PLAY; timeScale = 1; fadeIn = 1;
    camYaw = pl.yaw;
    g_audio.SetMusic(MUSIC_CALM);
    Notify("You came to", lost > 0 ? Format("Bruised, bandaged, and $%d lighter.", lost) : "Bruised and bandaged, but breathing.", 6);
    StoryOnRespawn();
}

// ------------------------------------------------------------------ interactions
void Game::UpdateInteractions() {
    prompt.clear(); prompt2.clear(); promptAction = 0; promptTarget = -1;
    pl.mountT = std::max(0.0f, pl.mountT - 1 / 60.0f);
    if (vistaPlace >= 0 || state != GS_PLAY || dialogT > 0) return;
    Vec3 p = pl.mounted ? horse.a.pose.pos : pl.pos;
    float best = 1e9f;
    auto offer = [&](float d, float maxD, int action, int target, const std::string& text) {
        if (d < maxD && d < best) { best = d; promptAction = action; promptTarget = target; prompt = text; }
    };
    if (pl.mounted) {
        prompt = "[E] Dismount";
        promptAction = 1;
        if (hasWaypoint) prompt2 = cinematic ? "[V] Normal camera" : "[V] Cinematic ride to waypoint";
    } else {
        for (size_t i = 0; i < spots.size(); i++) offer(DistanceXZ(p, spots[i].pos), 3.2f, 2, (int)i, std::string("[E] ") + spots[i].name);
        if (lawBounty > 0 && lawState == LAW_CLEAN) {
            std::string t = Format("[E] Pay your $%d bounty", lawBounty);
            offer(DistanceXZ(p, TownPoint(-64, -8.2f)) - 0.4f, 3.2f, 11, -1, t);
            for (size_t i = 0; i < g_world.interiors.size(); i++)
                if (g_world.interiors[i].type == INT_SHERIFF) {
                    const Interior& in = g_world.interiors[i];
                    InteriorLayout L = GetInteriorLayout(in.type, in.w, in.d, in.h);
                    offer(DistanceXZ(p, g_world.InteriorPoint((int)i, L.counter.x, L.counter.y)), 2.6f, 11, -1, t);
                }
        }
        for (size_t i = 0; i < npcs.size(); i++) {
            const Npc& n = npcs[i];
            if (n.state == NS_DEAD && !n.looted)
                offer(DistanceXZ(p, n.pose.pos) - 0.3f, 2.2f, 3, (int)i, "[E] Search the body");
        }
        static const char* names[] = {"horse", "deer", "bison", "wolf", "elk"};
        for (size_t i = 0; i < animals.size(); i++) {
            const Animal& a = animals[i];
            if (a.state == AS_DEAD && !a.skinned && a.sp != SP_HORSE)
                offer(DistanceXZ(p, a.pose.pos) - 0.5f, 2.6f, 4, (int)i, std::string("[E] Skin the ") + names[a.sp]);
        }
        offer(DistanceXZ(p, horse.a.pose.pos) - 0.4f, 3.2f, 5, -1, "[E] Mount " + horse.name);
        for (size_t i = 0; i < npcs.size(); i++)   // story conversations take priority over nearby shop doors
            if (npcs[i].story && npcs[i].state != NS_DEAD && StoryCanTalk(npcs[i])) offer(DistanceXZ(p, npcs[i].pose.pos) - 1.5f, 2.2f, 7, (int)i, "[E] Talk to " + npcs[i].name);
        for (size_t i = 0; i < camps.size(); i++)
            if (camps[i].cleared) offer(DistanceXZ(p, g_world.places[camps[i].place].pos), 3.5f, 6, (int)i, "[E] Rest by the fire (save)");
    }
    if (!(Act('E', PAD_Y)) || promptAction == 0) return;
    switch (promptAction) {
    case 1: {   // dismount on the left side
        Vec3 hp = horse.a.pose.pos, side(-cosf(horse.a.pose.yaw), 0, sinf(horse.a.pose.yaw));
        Vec3 np = hp + side * 1.3f;
        np.y = g_world.Height(np.x, np.z);
        g_world.Collide(np, 0.35f);
        pl.pos = np; pl.mounted = false; pl.vel = Vec3(); pl.yaw = horse.a.pose.yaw;
        horse.speed = 0; horse.gallopBoost = 0; cinematic = false; pl.mountT = 0.3f;
        g_audio.Play3D(SFX_STEP, np, 0.5f);
        break;
    }
    case 2: OpenShop(spots[promptTarget].kind); break;
    case 11: PayBounty(); break;
    case 3: {
        Npc& n = npcs[promptTarget];
        n.looted = true;
        int cash = g_rng.Int(2, 9) + (n.role == ROLE_LEADER ? 25 : 0);
        int ammo = g_rng.Int(3, 7);
        pl.money += cash; pl.revolverAmmo += ammo;
        std::string extra;
        if (pl.hasRifle && g_rng.Chance(0.4f)) { int ra = g_rng.Int(2, 5); pl.rifleAmmo += ra; extra = Format(", %d rifle cartridges", ra); }
        if (g_rng.Chance(0.15f)) { pl.tonics++; extra += ", a health tonic"; }
        g_audio.Play(SFX_CASH, 0.6f);
        Notify("Searched the body", Format("Found $%d, %d revolver cartridges%s.", cash, ammo, extra.c_str()), 3.5f);
        break;
    }
    case 4: {
        Animal& a = animals[promptTarget];
        a.skinned = true;
        pl.pelts[a.sp]++; pl.animalsHunted++;
        g_audio.Play3D(SFX_SKIN, a.pose.pos, 0.7f);
        static const char* names[] = {"Horse hide", "Deer pelt", "Bison hide", "Wolf pelt", "Elk pelt"};
        Notify(names[a.sp], "Sell pelts at any general store.", 3.5f);
        break;
    }
    case 5:
        pl.mounted = true; pl.crouch = false; pl.mountT = 0.4f; horse.called = false;
        g_audio.Play3D(SFX_SNORT, horse.a.pose.pos, 0.6f);
        break;
    case 6:
        Sleep(env.timeOfDay < 12 ? env.timeOfDay + 3 : env.timeOfDay + 3);
        break;
    case 7: StoryTalk(promptTarget); break;
    }
}

void Game::UpdateDiscovery(float realDt) {
    Vec3 p = pl.mounted ? horse.a.pose.pos : pl.pos;
    if (vistaPlace >= 0) {
        vistaT += realDt;
        if (vistaT > 7.2f) vistaPlace = -1;
        return;
    }
    for (size_t i = 0; i < g_world.places.size(); i++) {
        Place& pc = g_world.places[i];
        if (pc.discovered) continue;
        float d = DistanceXZ(p, pc.pos);
        float r = pc.type == 2 ? 22.0f : (pc.type == 1 ? 120.0f : pc.radius + 30);
        if (d > r) continue;
        pc.discovered = true;
        switch (pc.type) {
        case 2:
            vistaPlace = (int)i; vistaT = 0;
            pl.money += 10; pl.steadyCore = 100;
            g_audio.Play(SFX_VISTA, 0.9f);
            pl.aiming = false; pl.steadyActive = false;
            break;
        case 1: {
            int c = CampOfPlace((int)i);
            if (c >= 0) camps[c].discovered = true;
            Notify("Discovered: " + pc.name, "An outlaw camp. Approach carefully.", 5);
            g_audio.Play(SFX_CHIME, 0.5f, 0.8f);
            break;
        }
        case 3: Notify("Discovered: " + pc.name, "A homestead on the frontier.", 4); g_audio.Play(SFX_CHIME, 0.4f); break;
        default: Notify(pc.name, "", 4); break;
        }
    }
}

// ------------------------------------------------------------------ shops
void Game::OpenShop(ShopKind k) {
    shopKind = k; menuSel = 0; shopMessage.clear(); shopMsgT = 0;
    screen = SCR_SHOP;
    pl.aiming = false; pl.steadyActive = false;
    g_audio.Play(SFX_DOOR, 0.6f);
    BuildShopItems();
}

void Game::BuildShopItems() {
    shopItems.clear();
    auto add = [&](const std::string& l, const std::string& d, int price, bool en, int id) { shopItems.push_back({l, d, price, en, id}); };
    switch (shopKind) {
    case SHOP_STORE: {
        shopTitle = g_world.towns[g_world.NearestTown(pl.pos)].store; shopSub = "Provisions, cartridges and fine firearms";
        add("Revolver cartridges (12)", Format("You carry %d.", pl.revolverAmmo), 2, true, 1);
        add("Rifle cartridges (10)", pl.hasRifle ? Format("You carry %d.", pl.rifleAmmo) : "Requires a rifle.", 3, pl.hasRifle, 2);
        add("Health tonic", Format("Restores health and fills your health core. You carry %d.", pl.tonics), 4, true, 3);
        add("Horse reviver", Format("Restores your horse's stamina. You carry %d.", pl.horseTonics), 3, true, 4);
        add("Lever-action rifle", pl.hasRifle ? "Already owned." : "Long range, hard hitting. Comes with 20 cartridges. Press 2 to equip.", 60, !pl.hasRifle, 5);
        add("Long-barrel revolver", pl.longBarrel ? "Already owned." : "+35% damage and tighter accuracy.", 35, !pl.longBarrel, 6);
        add("Gunslinger's tonic", pl.steadyUpgrade ? "Already taken." : "Steady Hand drains far slower. Permanent.", 45, !pl.steadyUpgrade, 7);
        int value = pl.pelts[SP_DEER] * 6 + pl.pelts[SP_BISON] * 14 + pl.pelts[SP_WOLF] * 8 + pl.pelts[SP_ELK] * 10;
        int count = pl.pelts[SP_DEER] + pl.pelts[SP_BISON] + pl.pelts[SP_WOLF] + pl.pelts[SP_ELK];
        add(Format("Sell pelts (%d)", count), count ? Format("Deer $6, wolf $8, elk $10, bison $14. Total: $%d", value) : "You have no pelts to sell.", -value, count > 0, 8);
        break;
    }
    case SHOP_SALOON:
        shopTitle = g_world.towns[g_world.NearestTown(pl.pos)].saloon; shopSub = "Whiskey, a hot meal and a little piano";
        add("Glass of whiskey", "Restores Steady Hand. Might make the room spin.", 1, true, 10);
        add("Hot meal", "Stew and cornbread. Fills your health and stamina cores.", 2, true, 11);
        break;
    case SHOP_HOTEL:
        shopTitle = g_world.towns[g_world.NearestTown(pl.pos)].hotel; shopSub = "Clean sheets. Mostly.";
        add("Rent a room - sleep until morning", "Restores everything and saves your game.", 2, true, 20);
        add("Rent a room - sleep until evening", "Wake for the golden hour. Saves your game.", 2, true, 21);
        add("Hot bath", "Feel like a new man.", 1, true, 22);
        break;
    case SHOP_BOARD:
        shopTitle = "Sheriff's Bounty Board"; shopSub = "Wanted: dead or alive";
        for (size_t i = 0; i < bounties.size(); i++) {
            const Bounty& b = bounties[i];
            const std::string& camp = g_world.places[camps[b.camp].place].name;
            if (b.status == 0) add("Wanted: " + b.name, b.crime + ". Last seen at " + camp + ".", -b.reward, true, 30 + (int)i);
            else if (b.status == 1) add("(Hunting) " + b.name, "Hiding out at " + camp + ". Marked on your map.", -b.reward, false, 0);
            else if (b.status == 2) add("Collect reward: " + b.name, "Justice is served.", -b.reward, true, 50 + (int)i);
            else add("Paid: " + b.name, "This one's done.", 0, false, 0);
        }
        break;
    case SHOP_STABLE:
        shopTitle = g_world.towns[g_world.NearestTown(pl.pos)].name + " Livery"; shopSub = "Care for " + horse.name;
        add("Brush and feed " + horse.name, "Restores your horse's stamina fully.", 1, true, 40);
        add("Horse reviver", Format("You carry %d.", pl.horseTonics), 3, true, 41);
        {
            int here = g_world.NearestTown(pl.pos);
            for (size_t t = 0; t < g_world.towns.size(); t++) {
                if ((int)t == here) continue;
                float d = DistanceXZ(pl.pos, g_world.towns[t].center);
                add("Stagecoach to " + g_world.towns[t].name, Format("About %.0f miles. %s rides along behind.", d / 1609.0f, horse.name.c_str()), 3 + (int)(d / 450), true, 100 + (int)t);
            }
        }
        break;
    }
    add("Leave", "", 0, true, 99);
    menuSel = std::min(menuSel, (int)shopItems.size() - 1);
}

void Game::ShopBuy(int id) {
    auto pay = [&](int price) {
        if (pl.money < price) { shopMessage = "You can't afford that."; shopMsgT = 2.5f; g_audio.Play(SFX_EMPTY, 0.6f); return false; }
        pl.money -= price; g_audio.Play(SFX_CASH, 0.6f); return true;
    };
    shopMsgT = 2.5f;
    switch (id) {
    case 1: if (pay(2)) { pl.revolverAmmo += 12; shopMessage = "12 revolver cartridges."; } break;
    case 2: if (pay(3)) { pl.rifleAmmo += 10; shopMessage = "10 rifle cartridges."; } break;
    case 3: if (pay(4)) { pl.tonics++; shopMessage = "A health tonic. Press T to drink."; } break;
    case 4: case 41: if (pay(3)) { pl.horseTonics++; shopMessage = "A horse reviver."; } break;
    case 5: if (pay(60)) { pl.hasRifle = true; pl.rifleAmmo += 20; pl.weapon = 2; shopMessage = "A fine lever-action rifle. Press 1 or 2 to switch weapons."; } break;
    case 6: if (pay(35)) { pl.longBarrel = true; shopMessage = "Your revolver has been fitted with a long barrel."; } break;
    case 7: if (pay(45)) { pl.steadyUpgrade = true; pl.steady = 100; shopMessage = "You feel sharper already."; } break;
    case 8: {
        int value = pl.pelts[SP_DEER] * 6 + pl.pelts[SP_BISON] * 14 + pl.pelts[SP_WOLF] * 8 + pl.pelts[SP_ELK] * 10;
        pl.money += value;
        for (int i = 0; i < 5; i++) pl.pelts[i] = 0;
        g_audio.Play(SFX_CASH, 0.8f);
        shopMessage = Format("Sold for $%d.", value);
        break;
    }
    case 10: if (pay(1)) { pl.steady = 100; pl.steadyCore = 100; pl.drunk = std::min(1.0f, pl.drunk + 0.35f); shopMessage = pl.drunk > 0.6f ? "Maybe that's enough for tonight, partner." : "Smooth as sandpaper."; } break;
    case 11: if (pay(2)) { pl.healthCore = 100; pl.staminaCore = 100; pl.health = std::min(100.0f, pl.health + 30); shopMessage = "That hit the spot."; } break;
    case 20: if (pay(2)) { screen = SCR_NONE; Sleep(7.0f); } break;
    case 21: if (pay(2)) { screen = SCR_NONE; Sleep(17.0f); } break;
    case 22: if (pay(1)) { pl.health = 100; pl.healthCore = std::min(100.0f, pl.healthCore + 30); shopMessage = "Squeaky clean."; } break;
    case 40: if (pay(1)) { horse.stamina = 100; shopMessage = horse.name + " nickers happily."; g_audio.Play(SFX_SNORT, 0.6f); } break;
    case 99: screen = SCR_NONE; g_audio.Play(SFX_DOOR, 0.5f); break;
    default:
        if (id >= 100 && id < 100 + (int)g_world.towns.size()) {
            int t = id - 100;
            int price = 3 + (int)(DistanceXZ(pl.pos, g_world.towns[t].center) / 450);
            if (pay(price)) { TakeStagecoach(t); return; }
        } else if (id >= 30 && id < 50) {
            int b = id - 30;
            if (activeBounty >= 0 && bounties[activeBounty].status == 1) bounties[activeBounty].status = 0;
            bounties[b].status = 1; activeBounty = b;
            Camp& c = camps[bounties[b].camp];
            c.cleared = false; c.discovered = true;
            if (c.spawned) { for (auto& n : npcs) if (n.camp == bounties[b].camp) n.hp = -1; c.spawned = false; npcs.erase(std::remove_if(npcs.begin(), npcs.end(), [&](const Npc& n) { return n.camp == bounties[b].camp; }), npcs.end()); }
            SetWaypoint(g_world.places[c.place].pos);
            shopMessage = "Bounty accepted. The camp is marked on your map.";
            Notify("Bounty: " + bounties[b].name, "Hiding out at " + g_world.places[c.place].name + ". $" + std::to_string(bounties[b].reward) + " reward.", 6);
            g_audio.Play(SFX_CHIME, 0.6f);
        } else if (id >= 50 && id < 70) {
            int b = id - 50;
            bounties[b].status = 3; pl.money += bounties[b].reward; pl.bountiesDone++;
            if (activeBounty == b) activeBounty = -1;
            g_audio.Play(SFX_CASH, 0.9f);
            shopMessage = Format("The sheriff counts out $%d.", bounties[b].reward);
        }
        break;
    }
    if (screen == SCR_SHOP) BuildShopItems();
}

void Game::Sleep(float untilHour) {
    float now = env.timeOfDay;
    while (untilHour >= 24) untilHour -= 24;
    if (untilHour <= now) env.day++;
    env.timeOfDay = untilHour;
    env.Recompute();
    pl.health = 100; pl.stamina = 100; pl.steady = 100; pl.healthCore = pl.staminaCore = pl.steadyCore = 100; pl.drunk = 0;
    horse.stamina = 100;
    fadeIn = 1.2f;
    for (auto& c : camps)
        if (c.cleared && GameHours(env) >= c.respawnAt) c.cleared = false;
    SaveGame();
    Notify("Rested", Format("Day %d, %s. Game saved.", env.day, env.ClockString()), 4);
}

// ------------------------------------------------------------------ photo mode
void Game::UpdatePhoto(float realDt) {
    Input& in = Inp();
    if (in.Pressed(VK_ESCAPE) || in.Pressed('P') || in.PadPressed(PAD_B)) { state = GS_PLAY; g_audio.Play(SFX_UI_MOVE); return; }
    photoYaw = WrapAngle(photoYaw + in.mouseDX * 0.002f * opts.mouseSens + in.padR.x * realDt * 1.5f);
    photoPitch = Clamp(photoPitch + in.mouseDY * 0.002f * opts.mouseSens * (opts.invertY ? -1 : 1) - in.padR.y * realDt * 1.2f, -1.45f, 1.45f);
    Vec3 f = YawPitchToDir(photoYaw, photoPitch), r(cosf(photoYaw), 0, -sinf(photoYaw));
    Vec3 mv;
    if (in.Down('W')) mv += f;
    if (in.Down('S')) mv -= f;
    if (in.Down('D')) mv += r;
    if (in.Down('A')) mv -= r;
    if (in.Down('E') || in.Down(VK_SPACE)) mv.y += 1;
    if (in.Down('Q') || in.Down('C')) mv.y -= 1;
    mv += f * in.padL.y + r * in.padL.x;
    float sp = photoSpeed * (in.Down(VK_SHIFT) ? 4.0f : 1.0f);
    photoPos += mv * sp * realDt;
    Vec3 anchor = pl.mounted ? horse.a.pose.pos : pl.pos;
    Vec3 off = photoPos - anchor;
    if (Length(off) > 120) photoPos = anchor + Normalize(off) * 120;
    photoPos.y = std::max(photoPos.y, g_world.GroundHeight(photoPos.x, photoPos.z) + 0.3f);
    if (in.wheel != 0) photoFov = Clamp(photoFov - in.wheel * 3, 15, 100);
    if (in.Down(VK_OEM_MINUS)) photoFov = std::min(100.0f, photoFov + realDt * 20);
    if (in.Down(VK_OEM_PLUS)) photoFov = std::max(15.0f, photoFov - realDt * 20);
    if (in.Down(VK_OEM_4)) { env.timeOfDay -= realDt * 1.5f; if (env.timeOfDay < 0) env.timeOfDay += 24; }
    if (in.Down(VK_OEM_6)) { env.timeOfDay += realDt * 1.5f; if (env.timeOfDay >= 24) env.timeOfDay -= 24; }
    if (in.Pressed('F')) { photoFilter = (photoFilter + 1) % 5; g_audio.Play(SFX_UI_MOVE, 0.5f); }
    if (in.Pressed('L')) photoLetterbox = !photoLetterbox;
    if (in.Pressed('H')) photoHud = !photoHud;
    if (in.Pressed(VK_RETURN) || in.Pressed(VK_F12) || in.MousePressed(0) || in.PadPressed(PAD_A)) {
        g_renderer.RequestScreenshot(); hideUiThisFrame = true; flashT = 0.35f;
        g_audio.Play(SFX_UI_CLICK, 0.8f, 0.7f);
        Notify("Photo saved", "Saved to the Screenshots folder next to the game.", 3);
    }
    env.Update(0, 0, false);
    UpdateParticles(realDt * 0.0f);
    cam.pos = photoPos; cam.yaw = photoYaw; cam.pitch = photoPitch; cam.roll = 0;
    cam.fov = photoFov * PI / 180;
    cam.Update((float)g_gfx.width / std::max(1u, g_gfx.height));
}

// ------------------------------------------------------------------ title
void Game::UpdateTitle(float realDt) {
    titleT += realDt;
    struct Key { Vec3 pos; float yaw, pitch; Vec3 drift; float hour; };
    static const Key keys[] = {
        {Vec3(380, -34, 200), 1.4f, 0.1f, Vec3(0, 0.6f, 4.0f), 17.75f},
        {Vec3(-200, -28, -1100), 3.14f, 0.05f, Vec3(3.0f, 0.3f, 0), 17.9f},
        {Vec3(-1400, -4, 100), 0.5f, 0.0f, Vec3(1.2f, 0.1f, -1.5f), 17.4f},
        {Vec3(0, 600, -600), 0.0f, 0.33f, Vec3(0, 0, 5.0f), 17.6f},
    };
    const float shotLen = 16;
    int n = (int)(sizeof keys / sizeof keys[0]);
    int i = (int)(titleT / shotLen) % n;
    float t = fmodf(titleT, shotLen);
    const Key& k = keys[i];
    Vec3 p = k.pos;
    if (p.y <= 0) p.y = g_world.GroundHeight(p.x, p.z) - p.y;
    p += k.drift * t;
    cam.pos = p; cam.yaw = k.yaw + t * 0.006f; cam.pitch = k.pitch; cam.roll = 0;
    cam.fov = 55 * PI / 180;
    env.timeOfDay = k.hour + t * 0.004f;
    env.Update(realDt, 0, false);
    float edge = std::min(t, shotLen - t);
    g_renderer.post.fade = std::max(fadeIn, 1 - Saturate(edge / 1.2f));
    cam.Update((float)g_gfx.width / std::max(1u, g_gfx.height));
    UpdateBirds(realDt);
    UpdateParticles(realDt);
    UpdateAmbience(realDt);
}
