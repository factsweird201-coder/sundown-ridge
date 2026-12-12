// SUNDOWN RIDGE - entry point and frame loop.
#include "Game.h"
#include "Ui.h"
#include "Interiors.h"
#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#else
#include <shellapi.h>
#endif

static void HandleResize() {
    if (g_platform.resized && !g_platform.minimized && g_platform.width > 0 && g_platform.height > 0) {
        g_platform.resized = false;
        g_gfx.Resize(g_platform.width, g_platform.height);
        g_renderer.OnResize();
    }
}

// Renders one loading-screen frame (UI only) while the world is being built.
static void LoadingFrame(float progress, const char* text) {
    g_platform.Pump();
    HandleResize();
    g_game.loadProgress = progress;
    g_game.loadText = text;
    g_gfx.BeginFrame();
    g_renderer.uiVerts.clear();
    g_game.DrawHud();
    g_renderer.RenderUiOnly(Vec3(0.02f, 0.015f, 0.01f));
    g_gfx.EndFrame(true);
}


// Scripted tour for automated testing: drives the game with injected input and
// writes screenshots at each beat.  Run with --tour.
static void Tour(float t, float prevT) {
    Game& G = g_game;
    Input& in = g_platform.in;
    auto at = [&](float x) { return prevT < x && t >= x; };
    auto shot = [&](const char* what) { LOG("TOUR shot: %s", what); g_renderer.RequestScreenshot(); };
    auto place = [&](const Vec3& p, float yaw, bool mounted) {
        G.pl.pos = p; G.pl.pos.y = g_world.Height(p.x, p.z); G.pl.yaw = yaw; G.pl.vel = Vec3();
        G.horse.a.pose.pos = G.pl.pos + Vec3(cosf(yaw) * 2.5f, 0, -sinf(yaw) * 2.5f);
        G.horse.a.pose.pos.y = g_world.Height(G.horse.a.pose.pos.x, G.horse.a.pose.pos.z);
        G.horse.a.pose.yaw = yaw; G.pl.mounted = mounted; G.horse.speed = 0;
        G.camYaw = yaw; G.camSmoothTarget = G.PlayerHead(); G.camSmoothYPrev = G.camSmoothTarget.y; G.camPullD = 0;
    };
    // fixed fair weather so tours are comparable run to run
    if (t < 188) { G.env.cloudCover = G.env.cloudTarget = 0.3f; G.env.rain = G.env.rainTarget = 0; }
    if (at(3)) { G.NewGame(); G.StorySkipPrologue(); }
    if (at(8)) shot("town on foot");
    if (at(9)) { in.key['E'] = true; }
    if (t > 10 && t < 17) { in.key['W'] = true; if (fmodf(t, 1.0f) < 0.05f) in.key[VK_SHIFT] = true; }
    if (at(16)) shot("riding");
    if (at(17.5f)) {
        const Place& c = g_world.places[G.camps[0].place];
        Vec3 from = c.pos + Vec3(0, 0, 70);
        G.env.timeOfDay = 17.9f;
        place(from, atan2f(c.pos.x - from.x, c.pos.z - from.z), false);
        G.camPitch = 0.05f;
    }
    if (at(22)) shot("outlaw camp");
    if (at(22.5f) || at(26.2f)) in.key['Q'] = true;   // tap Q: lock aim on, then off again
    if (at(23.5f)) in.mouse[0] = true;
    if (at(25.5f)) shot("gunfight");
    if (at(26.5f)) {
        Vec3 p = g_game.RandomLandPoint(Vec3(-900, 0, 300), 0, 200);
        G.env.timeOfDay = 9.5f;
        place(p, 0.3f, false);
        G.pl.crouch = true; G.SpawnHerd(SP_DEER, p + YawToDir(0.45f) * 16, 3);
        G.SpawnHerd(SP_BISON, p + YawToDir(0.1f) * 34, 4); G.SpawnHerd(SP_WOLF, p + YawToDir(0.75f) * 26, 2); for (auto& a : G.animals) if (a.sp == SP_WOLF) a.state = AS_GRAZE;
    }
    if (at(28.2f)) shot("wildlife");
    if (at(31)) in.key['M'] = true;
    if (at(33)) shot("map");
    if (at(34)) in.key[VK_ESCAPE] = true;
    if (at(35)) { place(G.TownPoint(-66, 13), g_world.townYaw - PI * 0.5f, false); G.OpenShop(SHOP_STORE); }
    if (at(37)) shot("store");
    if (at(38)) { G.screen = SCR_NONE; G.env.timeOfDay = 17.4f;
        for (size_t i = 0; i < g_world.places.size(); i++) if (g_world.places[i].name == "Mirror Lake Overlook") { const Place& v = g_world.places[i];
            place(v.pos - YawToDir(v.viewYaw) * 12, v.viewYaw, false); break; } }
    if (at(42.5f)) shot("vista");
    if (at(46)) { G.vistaPlace = -1; G.env.timeOfDay = 21.3f; place(G.TownPoint(-120, 0), g_world.townYaw + PI * 0.5f, false); G.camPitch = 0.02f; }
    if (at(50)) shot("town at night");
    if (at(51)) in.key[VK_ESCAPE] = true;
    if (at(52.5f)) shot("pause");
    if (at(53.2f) && G.screen == SCR_PAUSE) in.key[VK_ESCAPE] = true;
    if (at(54)) {   // aspen woods in the western foothills, afternoon light
        Rng saved = g_rng; g_rng = Rng(4242);   // same spot every run
        Vec3 p = g_game.RandomLandPoint(Vec3(-1650, 0, 150), 0, 120);
        g_rng = saved;
        G.env.timeOfDay = 16.2f;
        place(p, 2.2f, false);
        G.camPitch = -0.08f;
    }
    if (at(58)) shot("forest");
    // story: the opening conversation with the sheriff, then the next chapter card
    if (at(59)) {
        G.cardT = -1; G.env.timeOfDay = 16.4f;
        int s = G.FindStoryNpc(1);
        if (s >= 0) {
            Npc& n = G.npcs[s];
            n.pose.pos = n.home;
            Vec3 f = YawToDir(n.pose.yaw), at = n.home + f * 1.8f;
            place(at, n.pose.yaw + PI, false);
            G.StoryTalk(s);
        }
    }
    if (at(60.8f)) shot("dialogue two-shot");
    if (at(62.5f)) shot("dialogue sheriff");
    if (at(63)) { G.dialogIdx = 1; G.dialogT = 0.001f; }
    if (at(64.5f)) shot("dialogue player");
    if (at(65)) { G.dialogIdx = G.dialog.size() - 1; G.dialogT = 99; }
    if (at(67.5f)) shot("chapter card");
    // walk-in interiors (and one look at a doorway from the street)
    auto inside = [&](int type, float lx, float lz, float lyaw, float tod, float pitch) {
        for (size_t i = 0; i < g_world.interiors.size(); i++) {
            const Interior& b = g_world.interiors[i];
            if (b.type != type) continue;
            G.cardT = -1; G.screen = SCR_NONE; G.env.timeOfDay = tod;
            place(g_world.InteriorPoint((int)i, lx, lz), b.yaw + lyaw, false);
            G.horse.a.pose.pos = g_world.InteriorPoint((int)i, 2.5f, -b.d * 0.5f - 7.0f);
            G.camPitch = pitch;
            break;
        }
    };
    if (at(70)) inside(INT_SALOON, -1.0f, -5.4f, 0.35f, 14.0f, -0.08f);
    if (at(72.5f)) shot("saloon");
    if (at(73)) inside(INT_STORE, -1.6f, -3.6f, 0.45f, 11.0f, -0.08f);
    if (at(75.5f)) shot("general store");
    if (at(76)) inside(INT_SHERIFF, 1.6f, -3.4f, -0.2f, 15.0f, -0.08f);
    if (at(78.5f)) shot("sheriff's office");
    if (at(79)) inside(INT_BANK, -1.5f, -3.6f, 0.25f, 12.0f, -0.08f);
    if (at(81.5f)) shot("bank");
    if (at(82)) inside(INT_HOTEL, -0.5f, -4.4f, 0.3f, 17.5f, -0.08f);
    if (at(84.5f)) shot("hotel lobby");
    if (at(85)) inside(INT_SALOON, -3.0f, -5.0f, 0.9f, 21.5f, -0.06f);
    if (at(87.5f)) shot("saloon at night");
    if (at(88)) inside(INT_SALOON, 0.6f, -13.5f, 0.0f, 16.5f, 0.02f);
    if (at(90.5f)) shot("saloon doors from the street");
    // the law: a murder in the street, a witness, the report, lawmen riding in, paying it off
    if (at(92)) {
        G.env.timeOfDay = 15.0f;
        Npc* v = nullptr; Npc* w = nullptr;
        for (auto& n : G.npcs) if (n.role == ROLE_TOWN && !n.staff && !n.story && n.state != NS_DEAD) { if (!v) v = &n; else if (!w) { w = &n; break; } }
        if (v && w) {
            Vec3 street = G.TownPoint(-30, 0); street.y = g_world.Height(street.x, street.z);
            Vec3 along = Normalize(G.TownPoint(1, 0) - G.TownPoint(0, 0));
            v->pose.pos = street + along * 6.0f; v->state = NS_IDLE; v->vel = Vec3();
            w->pose.pos = street + along * 14.0f + Vec3(along.z, 0, -along.x) * 3.0f; w->state = NS_IDLE; w->vel = Vec3();
            place(street - along * 2.0f, atan2f(along.x, along.z) + 0.15f, false);
            Vec3 dir = Normalize(v->pose.pos - G.pl.pos);
            G.KillNpc(*v, dir); G.Crime(*v, true);
        }
    }
    if (at(93.8f)) shot("witnessed");
    if (at(94.5f)) G.lawWitnessT = 0.01f;
    if (at(95)) G.lawSpawnT = 0.01f;
    if (at(96.5f)) shot("wanted");
    if (at(97)) {
        int k = 0;
        for (auto& n : G.npcs) {
            if (n.role != ROLE_LAWMAN || !n.mounted) continue;
            Vec3 f = YawToDir(G.pl.yaw), sd(f.z, 0, -f.x);
            Vec3 p = G.pl.pos + f * (34.0f + k * 5.0f) + sd * ((k - 1) * 4.0f);
            p.y = g_world.Height(p.x, p.z);
            n.horsePose.pos = p; n.pose.pos = p; n.horsePose.yaw = G.pl.yaw + PI + (k - 1) * 0.15f; n.horsePose.speed = 6;
            k++;
        }
    }
    if (at(98.2f)) shot("lawmen riding in");
    if (at(99)) { G.EndWanted(true); G.npcs.erase(std::remove_if(G.npcs.begin(), G.npcs.end(), [](const Npc& n) { return n.role == ROLE_LAWMAN; }), G.npcs.end()); }
    if (at(100)) inside(INT_SHERIFF, -1.4f, -2.45f, 0.0f, 15.0f, -0.12f);
    if (at(102)) shot("pay the bounty");
    // every house and building can be walked into
    if (at(104)) inside(INT_CABIN, 0.7f, -1.8f, -0.45f, 14.0f, -0.1f);
    if (at(106.5f)) shot("log cabin");
    if (at(107)) inside(INT_HOUSE, 1.0f, -2.3f, -0.35f, 13.0f, -0.1f);
    if (at(109.5f)) shot("frame house");
    if (at(110)) inside(INT_BARN, 0.3f, -3.2f, 0.1f, 10.5f, -0.04f);
    if (at(112.5f)) shot("barn");
    if (at(113)) inside(INT_CHURCH, 0.0f, -4.0f, 0.0f, 16.0f, 0.0f);
    if (at(115.5f)) shot("church");
    if (at(116)) inside(INT_CHURCH, 2.5f, -21.0f, -0.12f, 17.0f, 0.05f);
    if (at(118.5f)) shot("church doors");
    if (at(119)) inside(INT_CABIN, -0.6f, -1.6f, 0.5f, 21.5f, -0.1f);
    if (at(121.5f)) shot("cabin at night");
    // the other towns
    auto street = [&](int t, float tod) {
        const Town& T = g_world.towns[t];
        G.env.timeOfDay = tod; G.cardT = -1; G.screen = SCR_NONE;
        Vec3 A(cosf(T.yaw), 0, -sinf(T.yaw));
        place(g_world.TownAt(t, -T.halfLen + 14, -2.0f), atan2f(A.x, A.z), false);
        G.camPitch = 0.02f;
    };
    if (at(123) && g_world.towns.size() > 1) street(1, 10.0f);
    if (at(125.5f)) shot("Elk Pass");
    if (at(126) && g_world.towns.size() > 2) street(2, 14.0f);
    if (at(128.5f)) shot("Copper Gulch");
    if (at(129) && g_world.towns.size() > 3) street(3, 17.0f);
    if (at(131.5f)) shot("Riverbend");
    // talking: greet, chat, antagonize
    static int talkI = -1, robI = -1;
    auto faceNpc = [&](int i, float dist, float side) {
        Npc& n = G.npcs[i];
        n.state = NS_IDLE; n.timer = 60; n.vel = Vec3(); n.target = n.pose.pos; n.home = n.pose.pos; n.waveT = 60; n.chatT = 0; n.sayT = 0;
        Vec3 f = YawToDir(n.pose.yaw), sd(f.z, 0, -f.x);
        Vec3 pp = n.pose.pos + f * dist + sd * side;
        place(pp, atan2f(n.pose.pos.x - pp.x, n.pose.pos.z - pp.z), false);
        G.camPitch = 0.05f;
    };
    if (at(132)) {
        G.env.timeOfDay = 11.0f;
        talkI = robI = -1;
        for (size_t i = 0; i < G.npcs.size(); i++) {
            Npc& n = G.npcs[i];
            if (n.role != ROLE_TOWN || n.staff || n.story || n.town != 0 || n.state == NS_DEAD) continue;
            if (talkI < 0) talkI = (int)i; else if (robI < 0) { robI = (int)i; break; }
        }
        if (talkI >= 0) {
            Npc& n = G.npcs[talkI];
            n.pose.pos = G.TownPoint(-20, 10.6f); n.pose.yaw = g_world.townYaw + PI;   // facing across the street
            n.mood = 3; n.armed = true;
            faceNpc(talkI, 2.3f, 0.6f);
        }
    }
    if (at(132.6f) || at(135.2f)) in.key['G'] = true;
    if (at(134.4f)) shot("greet");
    if (at(136.9f)) shot("chat");
    if (at(137.4f) || at(139.2f)) in.key['X'] = true;
    if (at(140.6f)) shot("antagonize");
    // hold-up
    if (at(141)) {
        if (talkI >= 0) { Npc& n = G.npcs[talkI]; if (n.role == ROLE_OUTLAW) n.state = NS_DEAD, n.hp = 0; else { n.annoy = 0; n.state = NS_IDLE; } }
        if (robI >= 0) {
            Npc& n = G.npcs[robI];
            n.pose.pos = G.TownPoint(30, -10.6f); n.pose.yaw = g_world.townYaw;
            faceNpc(robI, 5.0f, 0.0f);
        }
        G.combatT = 100;
    }
    if (at(141.4f)) in.key['Q'] = true;
    if (at(143.2f)) shot("hands up");
    if (at(143.5f)) in.key['Z'] = true;
    if (at(145)) shot("robbery");
    if (at(145.5f)) {
        in.key['Q'] = true;
        G.lawState = Game::LAW_CLEAN; G.lawPending = 0; G.lawBounty = 0;
        for (auto& n : G.npcs) { n.witness = false; if (n.state == NS_FLEE) n.state = NS_WANDER; }
    }
    // a robbery in progress on the road, a snakebit traveller, bounty hunters
    static Vec3 road;
    if (at(146)) {
        G.env.timeOfDay = 15.0f; G.combatT = 100;
        Vec3 dir = Normalize(Vec3(g_world.towns.size() > 2 ? g_world.towns[2].center.x - g_world.townCenter.x : 1, 0,
                                  g_world.towns.size() > 2 ? g_world.towns[2].center.z - g_world.townCenter.z : 0));
        road = g_world.townCenter + dir * 520; road.y = g_world.Height(road.x, road.z);
        place(road, atan2f(dir.x, dir.z), false);
        Vec3 at2 = road + dir * 34; at2.y = g_world.Height(at2.x, at2.z);
        G.SpawnRobberyEncounter(at2);
        G.camPitch = 0.0f;
    }
    if (at(147.5f)) shot("robbery in progress");
    if (at(148)) {
        G.npcs.erase(std::remove_if(G.npcs.begin(), G.npcs.end(), [](const Npc& n) { return n.enc != 0; }), G.npcs.end());
        Vec3 f = YawToDir(G.pl.yaw), sd(f.z, 0, -f.x);
        Vec3 at2 = G.pl.pos + f * 2.4f + sd * 0.3f; at2.y = g_world.Height(at2.x, at2.z);
        G.SpawnSnakebiteEncounter(at2);
        G.npcs.back().homeYaw = G.pl.yaw + PI;
        G.camPitch = -0.1f;
    }
    if (at(149.8f)) shot("snakebite");
    if (at(150)) {
        G.npcs.erase(std::remove_if(G.npcs.begin(), G.npcs.end(), [](const Npc& n) { return n.enc != 0; }), G.npcs.end());
        G.lawBounty = 55; G.combatT = 100;
        G.SpawnBountyHunters();
        int k = 0;
        for (auto& n : G.npcs) {
            if (!n.hunter) continue;
            Vec3 f = YawToDir(G.pl.yaw), sd(f.z, 0, -f.x);
            Vec3 p = G.pl.pos + f * (55.0f + k * 4) + sd * ((k - 1) * 4.0f); p.y = g_world.Height(p.x, p.z);
            n.horsePose.pos = p; n.pose.pos = p; n.horsePose.yaw = G.pl.yaw + PI; n.horsePose.speed = 8; k++;
        }
        G.camPitch = 0.02f;
    }
    if (at(151.3f)) shot("bounty hunters");
    if (at(152)) {
        G.npcs.erase(std::remove_if(G.npcs.begin(), G.npcs.end(), [](const Npc& n) { return n.hunter; }), G.npcs.end());
        G.lawBounty = 0;
        // two neighbours chatting in the street
        int a = -1, b = -1;
        for (size_t i = 0; i < G.npcs.size(); i++) {
            Npc& n = G.npcs[i];
            if (n.role != ROLE_TOWN || n.staff || n.story || n.town != 0 || n.state == NS_DEAD || (int)i == talkI || (int)i == robI) continue;
            if (a < 0) a = (int)i; else { b = (int)i; break; }
        }
        if (a >= 0 && b >= 0) {
            Npc& na = G.npcs[a]; Npc& nb = G.npcs[b];
            na.pose.pos = G.TownPoint(-50, 10.8f); nb.pose.pos = G.TownPoint(-48.6f, 10.8f);
            na.state = nb.state = NS_WANDER;
            na.chatT = nb.chatT = 12; na.chatAt = nb.pose.pos; nb.chatAt = na.pose.pos; na.chatTurn = 0.2f; nb.chatTurn = 1.6f;
            na.vel = nb.vel = Vec3(); na.target = na.pose.pos; nb.target = nb.pose.pos;
            Vec3 mid = (na.pose.pos + nb.pose.pos) * 0.5f;
            Vec3 pp = G.TownPoint(-49.3f, 4.5f);
            place(pp, atan2f(mid.x - pp.x, mid.z - pp.z), false);
            G.camPitch = 0.04f;
        }
    }
    if (at(154.2f)) shot("townsfolk chatting");
    // the stagecoach
    if (at(155)) { place(G.TownPoint(-38, -9.6f), g_world.townYaw + PI, false); G.OpenShop(SHOP_STABLE); }
    if (at(156.5f)) shot("livery stagecoach");
    if (at(157) && g_world.towns.size() > 3) G.TakeStagecoach(3);
    if (at(159.5f)) shot("arrived by stagecoach");
    // the bigger world from the air (photo camera, no HUD)
    auto aerial = [&](Vec3 from, Vec3 look, float tod) {
        G.env.timeOfDay = tod; G.screen = SCR_NONE; G.cardT = -1;
        from.y = std::max(from.y, g_world.GroundHeight(from.x, from.z) + 30);
        G.state = GS_PHOTO; G.photoHud = false; G.photoLetterbox = false;
        G.photoPos = from; Vec3 d = look - from;
        G.photoYaw = atan2f(d.x, d.z); G.photoPitch = -atan2f(d.y, sqrtf(d.x * d.x + d.z * d.z));
        place(from + Vec3(0, 0, 0), 0, false);
    };
    auto town = [&](size_t t) { return t < g_world.towns.size() ? g_world.towns[t].center : g_world.townCenter; };
    if (at(161)) { Vec2 a = g_world.PassPoint(0.25f), b = g_world.PassPoint(0.7f); aerial(Vec3(a.x - 250, 0, a.y - 300) + Vec3(0, g_world.Height(a.x, a.y) + 260, 0), Vec3(b.x, g_world.Height(b.x, b.y), b.y), 11); }
    if (at(163)) shot("air: the high road");
    if (at(164)) { Vec3 c = town(4); aerial(c + Vec3(160, 120, -180), c, 12); }
    if (at(166)) shot("air: Whitepine");
    if (at(167)) { Vec3 c = town(5); aerial(c + Vec3(-200, 110, -160), c, 15); }
    if (at(169)) shot("air: Sweetwater");
    if (at(170)) { Vec3 c = town(6); aerial(c + Vec3(150, 110, 200), c, 16); }
    if (at(172)) shot("air: Bitter Springs");
    if (at(173)) { aerial(Vec3(1900, 330, -1500), Vec3(2600, 60, -2300), 17.2f); }
    if (at(175)) shot("air: Thunder Canyon");
    if (at(176)) { aerial(Vec3(-1900, 380, 200), Vec3(-3000, 300, 300), 9); }
    if (at(178)) shot("air: the Bitterroots");
    if (at(179)) { aerial(Vec3(200, 900, 900), Vec3(0, 600, 2600), 13); }
    if (at(181)) shot("air: the High Sawtooth");
    if (at(182)) { G.state = GS_PLAY; G.screen = SCR_MAP; G.mapCenter = Vec2(0, 0); G.mapZoom = 1.0f; }
    if (at(184)) shot("the whole map");
    if (at(185)) { G.screen = SCR_NONE; Vec2 a = g_world.PassPoint(0.62f); Vec2 b = g_world.PassPoint(0.66f); place(Vec3(a.x, 0, a.y), atan2f(b.x - a.x, b.y - a.y), false); G.camPitch = 0.05f; }
    if (at(187)) shot("on the pass road");
    // the Sawtooth prologue: the opening cutscene shot by shot, the morning at Mose's, Juniper and the wolves
    auto cut = [&](size_t k) { if (k < G.dialog.size()) { G.dialogIdx = k; G.dialogT = 0.001f; } };
    if (at(189)) { G.state = GS_PLAY; G.screen = SCR_NONE; G.NewGame(); }
    if (at(191.5f)) shot("opening: caption");
    if (at(192)) cut(1);
    if (at(194)) shot("opening: the coach in the storm");
    if (at(194.25f)) shot("opening: the coach, a moment later (wheels turn)");
    if (at(194.5f)) cut(2);
    if (at(196)) shot("opening: Eli on the box");
    if (at(196.5f)) cut(3);
    if (at(198)) shot("opening: Hollis");
    if (at(198.5f)) cut(4);
    if (at(200)) shot("opening: head-on");
    if (at(200.5f)) cut(5);
    if (at(202.6f)) shot("opening: riders");
    if (at(203)) cut(6);
    if (at(205)) shot("opening: Silas Vane");
    if (at(205.5f)) cut(8);
    if (at(206.9f)) shot("opening: gunfire");
    if (at(207.5f)) cut(9);
    if (at(209.6f)) shot("opening: the coach goes over");
    if (at(210)) cut(10);
    if (at(210.5f)) cut(11);
    if (at(213)) shot("opening: Vane over Eli");
    if (at(213.5f)) cut(13);
    if (at(214)) cut(14);
    if (at(216.6f)) shot("opening: Mose's lantern");
    if (at(217)) cut(15);
    if (at(219.2f)) shot("opening: Mose kneels");
    if (at(219.5f)) G.SkipCutscene();
    if (at(222)) shot("prologue: morning in the cabin");
    if (at(223)) { int m = G.FindStoryNpc(ST_MOSE); if (m >= 0) G.StoryTalk(m); }
    if (at(225)) shot("prologue: talking to Mose");
    if (at(225.5f)) { G.dialogIdx = 6; G.dialogT = 0.001f; }
    if (at(227)) shot("prologue: Mose, a dentist");
    if (at(227.5f)) { G.dialogIdx = G.dialog.size(); G.dialogT = 0.001f; }
    if (at(229)) { Vec3 j = G.JuniperSpot(), r = G.RoadAt(0.64f * g_world.passLength, 0); place(r, atan2f(j.x - r.x, j.z - r.z), false); G.camPitch = 0.08f; }
    if (at(232)) shot("prologue: wolves round Juniper");
    if (at(233)) { place(g_world.wreckPos + Vec3(14, 0, 10), atan2f(-14.0f, -10.0f), false); }
    if (at(235.5f)) shot("prologue: the wreck by day");
    if (at(236)) { G.dialogT = 0; G.stage = 5; G.horseLost = false; Vec3 c = town(1); Vec2 a = g_world.PassPoint(0.05f); Vec3 d = Normalize(Vec3(a.x - c.x, 0, a.y - c.z)); place(c + d * 118, atan2f(-d.x, -d.z), true); }
    if (at(239.5f)) shot("prologue: Elk Pass cutscene");
    if (at(240.5f)) { G.dialogIdx = 1; G.dialogT = 0.001f; }
    if (at(242.5f)) shot("prologue: looking south");
    // the later scenes: Silas Vane at Rattler's Den, Tobias Reed at Dry Creek, and spring at Tanner's Cabin
    auto approach = [&](int camp) {
        const Place& c = g_world.places[G.camps[camp].place];
        Vec3 from = c.pos + Vec3(0, 0, 88);
        Vec3 d = c.pos - from;
        place(from, atan2f(d.x, d.z), true);
    };
    if (at(244)) { G.SkipCutscene(); G.dialogT = 0; G.StorySkipPrologue(); G.StoryChapter(5); G.cardT = -1; G.env.timeOfDay = 16.5f; approach(0); }
    if (at(247)) shot("den: Vane sees him");
    if (at(247.5f)) { G.dialogIdx = 1; G.dialogT = 0.001f; }
    if (at(249.5f)) shot("den: Vane talks");
    if (at(250)) { G.dialogIdx = 2; G.dialogT = 0.001f; }
    if (at(251.5f)) shot("den: Eli answers");
    if (at(252)) { G.SkipCutscene(); }
    if (at(253.5f)) shot("den: the fight starts");
    if (at(254)) { G.dialogT = 0; G.StoryChapter(7); G.cardT = -1; G.env.timeOfDay = 17.6f; approach(4); }
    if (at(257)) shot("dry creek: Reed");
    if (at(257.5f)) { G.dialogIdx = 2; G.dialogT = 0.001f; }
    if (at(259.5f)) shot("dry creek: railroad monologue");
    if (at(260)) { G.SkipCutscene(); }
    if (at(261)) { G.dialogT = 0; G.npcs.erase(std::remove_if(G.npcs.begin(), G.npcs.end(), [](const Npc& n) { return n.camp >= 0; }), G.npcs.end());
                   G.StoryChapter(10); G.cardT = -1; G.StoryEnsureNpcs();
                   int m = G.FindStoryNpc(ST_MOSE);
                   if (m >= 0) { Vec3 mp = G.npcs[m].pose.pos, f = YawToDir(g_world.tannerYaw + PI); place(mp + f * 12 + Vec3(0, 0, 0), atan2f(-f.x, -f.z), true); } }
    if (at(264)) shot("ending: the thaw");
    if (at(264.5f)) { G.dialogIdx = 2; G.dialogT = 0.001f; }
    if (at(266.5f)) shot("ending: Mose");
    if (at(267)) { G.dialogIdx = 5; G.dialogT = 0.001f; }
    if (at(271)) shot("ending: closing shot");
    if (at(272)) { G.SkipCutscene(); }
    if (at(275)) shot("the end card");
    // dying near an outlaw camp: you come to a short way off, out of the camp's sight
    static Vec3 s_died, s_camp;
    if (at(276)) { G.state = GS_PLAY; G.screen = SCR_NONE; G.cardT = -1; G.dialogT = 0; G.StoryChapter(5); G.cardT = -1;
                   G.camps[0].cleared = false; s_camp = g_world.places[G.camps[0].place].pos;
                   Vec2 off(30, 12); s_died = s_camp + Vec3(off.x, 0, off.y); place(s_died, 0, false); s_died = G.pl.pos; G.KillPlayer(); }
    if (at(277)) { G.Respawn();
                   LOG("TOUR respawn: died %.0f m from the camp, came to %.0f m from the camp and %.0f m from where he fell",
                       DistanceXZ(s_died, s_camp), DistanceXZ(G.pl.pos, s_camp), DistanceXZ(G.pl.pos, s_died)); }
    if (at(279)) shot("respawn near where you fell");
    // the two middle chapters: Hattie Bloom in Copper Gulch, Ruth Pratt in Elk Pass
    auto meet = [&](int id) {
        int k = G.FindStoryNpc(id);
        if (k < 0) return;
        Npc& n = G.npcs[k];
        Vec3 f = YawToDir(n.pose.yaw), pp = n.pose.pos + f * 2.0f;
        place(pp, n.pose.yaw + PI, false);
        G.camPitch = 0.0f;
        G.StoryTalk(k);
    };
    if (at(280)) { G.state = GS_PLAY; G.screen = SCR_NONE; G.dialogT = 0; G.StoryChapter(8); G.cardT = -1; G.env.timeOfDay = 13.0f; G.StoryEnsureNpcs(); meet(ST_HATTIE); }
    if (at(282)) shot("express box: Hattie Bloom");
    if (at(282.5f)) { G.dialogIdx = 5; G.dialogT = 0.001f; }
    if (at(284)) shot("express box: Buzzard Rock");
    if (at(285)) { G.dialogT = 0; G.StoryChapter(9); G.cardT = -1; G.env.timeOfDay = 18.2f; G.StoryEnsureNpcs(); meet(ST_RUTH); }
    if (at(287)) shot("ruthie: Ruth Pratt");
    if (at(287.5f)) { G.dialogIdx = 4; G.dialogT = 0.001f; }
    if (at(289)) shot("ruthie: the watch");
    if (at(290)) { G.dialogIdx = G.dialog.size(); G.dialogT = 0.001f; }
    if (at(292)) shot("spring thaw card");
    // wolves keep to their ground: a night pack set on a rider who gallops off breaks off and goes home
    static Vec3 s_pack, s_runDir;
    if (at(293)) {
        G.state = GS_PLAY; G.screen = SCR_NONE; G.cardT = -1; G.dialogT = 0; G.env.timeOfDay = 22.5f; G.pl.health = 100;
        G.animals.erase(std::remove_if(G.animals.begin(), G.animals.end(), [](const Animal& a) { return a.sp == SP_WOLF; }), G.animals.end());
        Vec3 p = g_game.RandomLandPoint(Vec3(-900, 0, 300), 0, 200);
        place(p, 0.3f, true);
        s_runDir = YawToDir(0.3f);
        s_pack = p - s_runDir * 30; s_pack.y = g_world.Height(s_pack.x, s_pack.z);
        G.SpawnHerd(SP_WOLF, s_pack, 3);
        for (auto& a : G.animals) if (a.sp == SP_WOLF) { a.state = AS_STALK; a.timer = 40; }
    }
    if (t > 293.5f && t < 330) { G.pl.health = 100; Vec3 q = G.horse.a.pose.pos + s_runDir * (12.0f * (t - prevT)); q.y = g_world.Height(q.x, q.z); G.horse.a.pose.pos = q; G.pl.pos = q; G.horse.speed = 12; }
    for (float c : {300.0f, 310.0f, 320.0f, 330.0f, 345.0f})
        if (at(c)) {
            float nearest = 1e9f; int hunting = 0, n = 0;
            for (auto& a : G.animals) if (a.sp == SP_WOLF && a.state != AS_DEAD) { n++; nearest = std::min(nearest, DistanceXZ(a.pose.pos, G.horse.a.pose.pos)); if (a.state == AS_STALK || a.state == AS_CHARGE) hunting++; }
            LOG("TOUR wolves t=%.0f: %d alive, %d hunting, nearest %.0f m, rider %.0f m from their den", c, n, hunting, nearest, DistanceXZ(G.horse.a.pose.pos, s_pack));
        }
}

// Model viewer for testing (--models): poses people and animals in the main street
// and photographs them close up with the photo-mode camera.
static int g_modelScene = -1;
static int g_modelFirst = 0, g_modelCount = 35;   // --models-from N: start at scene N
static float g_modelT = 0;
static Outfit g_mo[3];
static Vec3 ModelPt(float along, float side) { Vec3 p = g_game.TownPoint(-20 + along, side); p.y = g_world.Height(p.x, p.z); return p; }
static float ModelYawAlong() { Vec3 d = ModelPt(1, 0) - ModelPt(0, 0); return atan2f(d.x, d.z); }
static void ModelLook(const Vec3& eye, const Vec3& target, float fov) {
    Game& G = g_game;
    G.state = GS_PHOTO;
    Vec3 d = Normalize(target - eye);
    G.photoPos = eye; G.photoYaw = atan2f(d.x, d.z); G.photoPitch = -asinf(d.y); G.photoFov = fov;
    G.photoHud = false; G.photoLetterbox = false;
}
static void Models(float t, float prevT) {
    Game& G = g_game;
    auto at = [&](float x) { return prevT < x && t >= x; };
    g_modelT = t;
    // fixed fair weather so tours are comparable run to run
    G.env.cloudCover = G.env.cloudTarget = 0.3f; G.env.rain = G.env.rainTarget = 0;
    if (at(3)) { G.NewGame(); G.StorySkipPrologue(); }
    if (at(4)) {
        G.npcs.clear(); G.animals.clear();
        G.env.timeOfDay = 15.5f;
        G.pl.pos = ModelPt(0, -30); G.pl.mounted = false;
        G.horse.a.pose.pos = ModelPt(3, -30);
        Rng r(77);
        g_mo[0] = G.pl.outfit;
        g_mo[1] = G.RandomOutfit(r, ROLE_OUTLAW); g_mo[1].hasBandana = true; g_mo[1].hasCoat = false; g_mo[1].hasVest = true; g_mo[1].hatStyle = 2; g_mo[1].beard = false;
        g_mo[2] = G.RandomOutfit(r, ROLE_TOWN); g_mo[2].hatStyle = 1; g_mo[2].hasCoat = true; g_mo[2].beard = false;
        // show the fabrics: outlaw in a cream shirt and striped cassimere trousers, townsman in denim
        g_mo[1].shirt = SrgbToLinear(Hex(0xB8A888)); g_mo[1].pants = SrgbToLinear(Hex(0x5A5248)); g_mo[1].pantsType = 0; g_mo[1].shirtType = 0;
        for (float st = 0.2f; st < 1.0f; st += 0.01f) { float h = st * 5.17f + g_mo[1].bulk * 9.3f; h -= floorf(h); if (h < 0.3f) { g_mo[1].stubble = st; break; } }
        g_mo[2].pantsType = 1; g_mo[2].pants = SrgbToLinear(Hex(0x3A4A66));
    }
    const float start = 5, hold = 3;
    if (t >= start) {
        int sc = g_modelFirst + (int)((t - start) / hold);
        if (sc != g_modelScene) g_modelScene = sc;
        float st = start + (sc - g_modelFirst) * hold;
        if (at(st + hold - 0.3f)) { LOG("MODELS shot %d", sc); g_renderer.RequestScreenshot(); }
    }
    G.env.timeOfDay = 15.5f;
    float ya = ModelYawAlong();
    Vec3 up(0, 1, 0);
    switch (g_modelScene) {
    case 0: ModelLook(ModelPt(0.25f, -1.25f) + up * 1.72f, ModelPt(0, 0) + up * 1.68f, 32); break;
    case 1: ModelLook(ModelPt(0, -4.6f) + up * 1.15f, ModelPt(0, 0) + up * 0.95f, 42); break;
    case 2: ModelLook(ModelPt(2.2f, -3.6f) + up * 1.3f, ModelPt(0, 0) + up * 0.95f, 42); break;
    case 3: ModelLook(ModelPt(0, -5.6f) + up * 1.5f, ModelPt(0, 0) + up * 1.15f, 46); break;
    case 4: ModelLook(ModelPt(1.9f, -1.8f) + up * 1.9f, ModelPt(1.0f, 0) + up * 1.55f, 40); break;
    case 5: ModelLook(ModelPt(0.8f, -9.0f) + up * 1.4f, ModelPt(0.8f, 0) + up * 0.9f, 55); break;
    case 6: ModelLook(ModelPt(0, -6.0f) + up * 1.4f, ModelPt(0, 0) + up * 1.2f, 50); break;
    case 7: ModelLook(ModelPt(-2.5f, -2.6f) + up * 0.9f, ModelPt(-4.0f, 0) + up * 0.7f, 45); break;
    case 8: ModelLook(ModelPt(-0.6f, 1.6f) + up * 1.75f, ModelPt(0, 0) + up * 1.55f, 38); break;   // back view of rider/coat
    case 9: ModelLook(ModelPt(0.1f, -0.75f) + up * 1.68f, ModelPt(0, 0) + up * 1.66f, 30); break;   // bare-head portrait
    case 10: ModelLook(ModelPt(-0.6f, -0.45f) + up * 1.67f, ModelPt(0, 0) + up * 1.64f, 30); break; // profile
    case 11: ModelLook(ModelPt(-40.0f, -4.0f) + up * 1.7f, ModelPt(-20.0f, 12.0f) + up * 3.5f, 55); break; // street: saloon, bank
    case 12: ModelLook(ModelPt(30.0f, -3.0f) + up * 1.7f, ModelPt(36.0f, -14.0f) + up * 3.0f, 55); break; // house + bank across
    case 13: ModelLook(ModelPt(-25.0f, 4.5f) + up * 1.7f, ModelPt(-19.0f, 12.0f) + up * 2.6f, 50); break;  // close: bank wall
    case 14: ModelLook(ModelPt(32.5f, -8.0f) + up * 1.6f, ModelPt(36.5f, -14.0f) + up * 2.0f, 50); break;  // close: cabin
    case 15: ModelLook(ModelPt(0.5f, -9.5f) + up * 1.5f, ModelPt(0.5f, 0) + up * 0.9f, 55); break;          // wild horses
    case 16: ModelLook(ModelPt(2.6f, -2.9f) + up * 1.7f, ModelPt(0.2f, 0) + up * 1.25f, 42); break;          // Juniper close
    case 17: ModelLook(ModelPt(0.5f, -6.5f) + up * 1.6f, ModelPt(0.5f, 0) + up * 0.7f, 50); break;           // a horse falling
    case 18: case 19: case 20: case 21: ModelLook(ModelPt(0.0f, -7.5f) + up * 1.0f, ModelPt(0.0f, 0) + up * 0.85f, 46); break;   // animation strips
    case 22: ModelLook(ModelPt(0.5f, -10.5f) + up * 1.3f, ModelPt(0.5f, 0) + up * 0.7f, 50); break;
    case 23: ModelLook(ModelPt(0.0f, -7.5f) + up * 1.2f, ModelPt(0.0f, 0) + up * 1.0f, 46); break;   // rifle carry / aim
    case 24: ModelLook(ModelPt(2.4f, -2.6f) + up * 1.3f, ModelPt(0.6f, 0) + up * 0.8f, 44); break;   // saddled paint grazing, head-on
    case 25: ModelLook(ModelPt(-0.55f, -0.75f) + up * 0.95f, ModelPt(-0.22f, 0) + up * 0.86f, 30); break;   // hands, relaxed
    case 26: ModelLook(ModelPt(-0.55f, -0.65f) + up * 1.95f, ModelPt(0, 0) + up * 1.62f, 34); break;      // hair from above-front
    case 27: ModelLook(ModelPt(0.35f, -2.3f) + up * 1.25f, ModelPt(0, 0) + up * 0.98f, 40); break;        // clothing: full body, front
    case 28: ModelLook(ModelPt(-1.3f, 1.7f) + up * 1.35f, ModelPt(0, 0) + up * 1.0f, 40); break;          // clothing: three-quarter back
    case 32: ModelLook(ModelPt(0.45f, 0.75f) + up * 0.42f, ModelPt(0, 0) + up * 0.12f, 34); break;        // boots and spurs, from behind
    case 34: ModelLook(ModelPt(0.12f, -0.8f) + up * 1.665f, ModelPt(0.012f, 0) + up * 1.648f, 9); break;       // eyes, close (long lens)
    case 33: ModelLook(ModelPt(0.12f, -0.62f) + up * 1.38f, ModelPt(0, 0) + up * 1.28f, 34); break;       // chest: braces, buttons
    case 29: ModelLook(ModelPt(0, -2.2f) + up * 1.64f, ModelPt(0, 0.1f) + up * 1.6f, 36); break;           // the five faces, bare-headed
    case 30: ModelLook(ModelPt(0.12f, -0.62f) + up * 1.6f, ModelPt(0, 0) + up * 1.58f, 30); break;        // elder, close
    case 31: ModelLook(ModelPt(-0.15f, -0.62f) + up * 1.67f, ModelPt(0, 0) + up * 1.65f, 30); break;       // rancher, close
    default: break;
    }
    (void)ya;
}
static void DrawModelScene() {
    if (g_modelScene < 0 || (g_modelScene > 10 && g_modelScene < 15)) return;
    Renderer& r = g_renderer;
    float t = g_modelT, ya = ModelYawAlong();
    Vec3 toCam = ModelPt(0, -1) - ModelPt(0, 0);
    float yc = atan2f(toCam.x, toCam.z);
    auto human = [&](const Vec3& p, float yaw, int o, float speed, int weapon, bool aim) {
        HumanPose hp; hp.pos = p; hp.yaw = yaw; hp.speed = speed; hp.walkPhase = t * (speed > 0 ? 2.2f + speed : 0); hp.weapon = weapon; hp.aiming = aim;
        g_chars.DrawHuman(r, hp, g_mo[o], 0, nullptr, 5);
    };
    HorseLook bay; bay.coat = Vec3(0.30f, 0.15f, 0.07f); bay.mane = Vec3(0.04f, 0.03f, 0.025f); bay.socksOn = true; bay.blaze = true;
    auto quad = [&](Species sp, const Vec3& p, float yaw, float speed, bool saddled, bool antl, HorseLook look) {
        QuadPose q; q.pos = p; q.yaw = yaw; q.speed = speed; q.phase = t * (speed > 7 ? 1.9f : (speed > 0 ? 1.1f : 0)); q.saddled = saddled;
        return g_chars.DrawQuadruped(r, sp, q, look, 0, nullptr, 6, antl);
    };
    HorseLook deer; deer.coat = Vec3(0.36f, 0.22f, 0.12f);
    HorseLook elk; elk.coat = Vec3(0.42f, 0.30f, 0.18f);
    HorseLook bison; bison.coat = Vec3(0.20f, 0.12f, 0.07f); bison.mane = Vec3(0.09f, 0.06f, 0.04f);
    HorseLook wolf; wolf.coat = Vec3(0.34f, 0.31f, 0.27f);
    switch (g_modelScene) {
    case 25:
        human(ModelPt(0, 0), yc, 0, 0, 1, false);
        break;
    case 32: case 33: {
        Outfit o = g_mo[0]; o.hasCoat = false; o.hasVest = false; o.hasHat = false;
        HumanPose hp; hp.pos = ModelPt(0, 0); hp.yaw = yc; g_chars.DrawHuman(r, hp, o, 0, nullptr, 2);
        break;
    }
    case 27: case 28: {
        // the player's own outfit, coat off so the shirt shows, beside the coated townsman
        Outfit o = g_mo[0]; o.hasCoat = false; o.hasVest = false;
        HumanPose hp; hp.pos = ModelPt(-0.35f, 0); hp.yaw = yc; hp.weapon = 1; g_chars.DrawHuman(r, hp, o, 0, nullptr, 5);
        human(ModelPt(0.55f, 0.15f), yc - 0.35f, 2, 0, 0, false);
        break;
    }
    case 29:
        for (int b = 0; b < 5; b++) {
            Outfit o = g_mo[0]; o.hasHat = false; o.body = b; o.hasCoat = false; o.hasBandana = false;
            HumanPose hp; hp.pos = ModelPt((b - 2) * 0.36f, b == 2 ? 0.0f : 0.25f); hp.yaw = yc; g_chars.DrawHuman(r, hp, o, 0, nullptr, 2);
        }
        break;
    case 30: case 31: {
        Outfit o = g_mo[0]; o.hasHat = false; o.body = g_modelScene == 30 ? 2 : 3; o.hasBandana = false;
        HumanPose hp; hp.pos = ModelPt(0, 0); hp.yaw = yc; g_chars.DrawHuman(r, hp, o, 0, nullptr, 2);
        break;
    }
    case 9: case 10: case 26: case 34: {
        Outfit o = g_mo[0]; o.hasHat = false; o.beard = g_modelScene == 10;
        HumanPose hp; hp.pos = ModelPt(0, 0); hp.yaw = yc; g_chars.DrawHuman(r, hp, o, 0, nullptr, 2);
        break;
    }
    case 0: case 1: case 8:
        human(ModelPt(0, 0), yc, 0, 0, 1, false);
        human(ModelPt(-1.2f, 0), yc, 1, 0, 1, false);
        human(ModelPt(1.2f, 0), yc, 2, 0, 0, false);
        break;
    case 2:
        human(ModelPt(-1.0f, 0), ya, 0, 1.6f, 1, false);
        { HumanPose hp; hp.pos = ModelPt(0.8f, 0); hp.yaw = yc + 0.9f; hp.weapon = 1; hp.aiming = true; g_chars.DrawHuman(r, hp, g_mo[1], 0, nullptr, 5); }
        human(ModelPt(2.2f, 0.6f), ya + PI, 2, 4.5f, 0, false);
        break;
    case 3: case 4: {
        Mat4 f = quad(SP_HORSE, ModelPt(0, 0), ya, 0, true, false, bay);
        HumanPose hp; hp.pos = ModelPt(0, 0); hp.yaw = ya; hp.riding = true; hp.weapon = 1;
        if (g_modelScene == 3) g_chars.DrawHuman(r, hp, g_mo[0], 0, nullptr, 5, &f);
        break;
    }
    case 5: case 7:
        quad(SP_DEER, ModelPt(-4.5f, 0), ya, 0, false, true, deer);
        quad(SP_ELK, ModelPt(-1.2f, 0.5f), ya, 0, false, true, elk);
        quad(SP_BISON, ModelPt(2.6f, 0.4f), ya, 0, false, false, bison);
        quad(SP_WOLF, ModelPt(6.0f, 0), ya, 1.5f, false, false, wolf);
        break;
    case 15: {   // a wild band: grazing, walking, galloping; solid coats dyed, one paint
        static const Vec3 coats[] = {Vec3(0.42f, 0.25f, 0.13f), Vec3(0.12f, 0.09f, 0.07f), Vec3(0.75f, 0.68f, 0.58f)};
        for (int i = 0; i < 4; i++) {
            HorseLook l; l.coat = coats[i % 3]; l.mane = l.coat * 0.45f; l.blaze = i == 3;
            QuadPose q; q.pos = ModelPt(-4.0f + i * 2.9f, i == 1 ? 1.5f : 0.0f); q.yaw = ya + (i == 2 ? PI : 0);
            q.speed = i == 1 ? 1.6f : (i == 2 ? 12.0f : 0.0f); q.phase = t * (q.speed > 7 ? 1.9f : 0.75f); q.headLow = i == 0 ? 1.0f : 0.0f;
            g_chars.DrawQuadruped(r, SP_HORSE, q, l, 0, nullptr, 8, false);
        }
        break;
    }
    case 17: {   // death clip: mid-fall and down
        for (int i = 0; i < 2; i++) {
            HorseLook l; l.coat = Vec3(0.42f, 0.25f, 0.13f); l.mane = l.coat * 0.45f;
            QuadPose q; q.pos = ModelPt(-1.5f + i * 3.6f, 0); q.yaw = ya; q.death = i ? 1.0f : 0.45f;
            g_chars.DrawQuadruped(r, SP_HORSE, q, l, 0, nullptr, 8, false);
        }
        break;
    }
    case 18: case 19: {   // walk / run cycle: four phases side by side
        float speed = g_modelScene == 18 ? 3.7f : 6.6f;
        for (int i = 0; i < 4; i++) {
            HumanPose hp; hp.pos = ModelPt(-3.3f + i * 2.2f, 0); hp.yaw = ya; hp.speed = speed; hp.walkPhase = i * TAU * 0.25f; hp.seed = 0.37f;
            g_chars.DrawHuman(r, hp, g_mo[i % 3], 0, nullptr, 5);
        }
        break;
    }
    case 20: {   // idle styles, talking, reloading
        for (int i = 0; i < 4; i++) {
            HumanPose hp; hp.pos = ModelPt(-3.3f + i * 2.2f, 0); hp.yaw = yc; hp.seed = 0.05f + i * 0.143f;
            if (i == 0) { hp.crouch = 1; hp.weapon = 1; hp.seed = 0.37f; hp.yaw = yc + 0.9f; }
            if (i == 1) { hp.weapon = 1; hp.aiming = true; hp.yaw = yc + 0.9f; }
            if (i == 2) hp.talk = 1;
            if (i == 3) { hp.weapon = 1; hp.reload = 0.5f; }
            g_chars.DrawHuman(r, hp, g_mo[i % 3], 0, nullptr, 5);
        }
        break;
    }
    case 23: {   // rifle: carried from behind, carried side-on, aimed side-on, aimed three-quarter
        static const float yo[4] = {PI, PI * 0.5f, PI * 0.5f, 0.6f};
        for (int i = 0; i < 4; i++) {
            HumanPose hp; hp.pos = ModelPt(-3.3f + i * 2.2f, 0); hp.yaw = yc + yo[i]; hp.seed = 0.2f; hp.weapon = 2; hp.aiming = i >= 2;
            g_chars.DrawHuman(r, hp, g_mo[i % 3], 0, nullptr, 5);
        }
        break;
    }
    case 21: {   // death: buckle, falling, down
        static const float d[4] = {0.22f, 0.45f, 0.7f, 1.0f};
        for (int i = 0; i < 4; i++) {
            HumanPose hp; hp.pos = ModelPt(-3.3f + i * 2.2f, 0); hp.yaw = yc + 0.6f; hp.death = d[i]; hp.deathSide = i % 2 ? 1.0f : -1.0f;
            g_chars.DrawHuman(r, hp, g_mo[i % 3], 0, nullptr, 5);
        }
        break;
    }
    case 22: {   // deer: walk, trot, gallop; a wolf trotting; a deer going down
        QuadPose q; q.yaw = ya;
        q.pos = ModelPt(-5.0f, 0); q.speed = 1.5f; q.phase = t * 0.7f; g_chars.DrawQuadruped(r, SP_DEER, q, deer, 0, nullptr, 8, true);
        q.pos = ModelPt(-2.2f, 0); q.speed = 4.5f; q.phase = t * 1.2f + 0.3f; g_chars.DrawQuadruped(r, SP_DEER, q, deer, 0, nullptr, 8, false);
        q.pos = ModelPt(0.8f, 0); q.speed = 11.0f; q.phase = t * 1.9f + 0.6f; g_chars.DrawQuadruped(r, SP_DEER, q, deer, 0, nullptr, 8, false);
        q.pos = ModelPt(3.6f, 0); q.speed = 4.0f; q.phase = t * 1.2f; g_chars.DrawQuadruped(r, SP_WOLF, q, wolf, 0, nullptr, 8, false);
        q.pos = ModelPt(6.2f, 0.6f); q.speed = 0; q.death = 0.45f; g_chars.DrawQuadruped(r, SP_DEER, q, deer, 0, nullptr, 8, false);
        break;
    }
    case 24: {   // a saddled paint grazing: head down, reins hanging
        HorseLook paint = bay; paint.blaze = true;
        QuadPose q; q.pos = ModelPt(0, 0); q.yaw = ya; q.headLow = 1.0f; q.saddled = true;
        g_chars.DrawQuadruped(r, SP_HORSE, q, paint, 0, nullptr, 4, false);
        break;
    }
    case 16: {   // Juniper walking, saddled, no rider
        QuadPose q; q.pos = ModelPt(0, 0); q.yaw = ya; q.speed = 1.6f; q.phase = t * 0.75f; q.saddled = true;
        g_chars.DrawQuadruped(r, SP_HORSE, q, bay, 0, nullptr, 4, false);
        break;
    }
    case 6: {
        Mat4 f = quad(SP_HORSE, ModelPt(0, 0), ya, 12, true, false, bay);
        HumanPose hp; hp.pos = ModelPt(0, 0); hp.yaw = ya; hp.riding = true; hp.rideBounce = 0;
        g_chars.DrawHuman(r, hp, g_mo[0], 0, nullptr, 5, &f);
        break;
    }
    }
}

static bool s_tour = false, s_models = false, s_towns = false;

// --towns: a photo-camera run round the small towns, each one's landmark from the street and from the air.
// Views are in the town's own frame (along the street, across it), so they follow the layouts in WorldGen.cpp.
static const float kTownsStart = 6, kTownsStep = 2.5f;
static const int kTownsViews = 14;   // the views below, plus the ferry landing
static void TownsTour(float t, float prevT) {
    Game& G = g_game;
    auto at = [&](float x) { return prevT < x && t >= x; };
    if (at(3)) { G.NewGame(); G.StorySkipPrologue(); }
    G.env.cloudCover = G.env.cloudTarget = 0.3f; G.env.rain = G.env.rainTarget = 0;
    struct View { int town; float ca, cs, cu, la, ls, lu, tod; const char* name; };
    static const View views[] = {
        {1, -46, -6, 1.7f, -68, 26, 4, 10, "Elk Pass: the sawmill"},
        {1, -150, -70, 75, -30, 10, 0, 10, "Elk Pass from the air"},
        {2, 28, -6, 1.7f, 62, 36, 8, 14, "Copper Gulch: the mine"},
        {2, -70, -100, 75, 20, 15, 0, 14, "Copper Gulch from the air"},
        {3, -30, -8, 1.7f, -62, 22, 9, 16, "Riverbend: the grain elevator"},
        {3, -140, -80, 75, -10, 10, 0, 16, "Riverbend from the air"},
        {4, 22, -4, 1.7f, 56, 30, 7, 12, "Whitepine: the silver mine"},
        {4, -60, -95, 70, 20, 10, 0, 12, "Whitepine from the air"},
        {5, 34, -26, 2.2f, -16, -54, 1, 15, "Sweetwater: the stockyard"},
        {5, 70, -140, 75, -10, -30, 0, 15, "Sweetwater from the air"},
        {6, -36, 3, 1.7f, 38, 0, 6, 16.5f, "Bitter Springs: the plaza and mission"},
        {6, -4, -7, 1.7f, -14, 24, 3, 16.5f, "Bitter Springs: the cantina and trading post"},
        {6, -100, -80, 70, 0, 0, 0, 16.5f, "Bitter Springs from the air"},
    };
    const int n = (int)(sizeof views / sizeof views[0]);
    static_assert(sizeof views / sizeof views[0] + 1 == kTownsViews, "kTownsViews counts the views and the ferry landing");
    for (int i = 0; i <= n; i++) {
        float s = kTownsStart + i * kTownsStep;
        Vec3 from, look; float tod = 12; const char* name = nullptr;
        if (i < n) {
            const View& v = views[i];
            if (v.town >= (int)g_world.towns.size()) continue;
            from = g_world.TownAt(v.town, v.ca, v.cs); from.y = g_world.GroundHeight(from.x, from.z) + v.cu;
            look = g_world.TownAt(v.town, v.la, v.ls); look.y = g_world.GroundHeight(look.x, look.z) + v.lu;
            tod = v.tod; name = v.name;
        } else {   // the ferry landing, wherever the river put it
            int dock = -1;
            for (size_t k = 0; k < g_world.props.size(); k++) if (g_world.props[k].mesh == g_world.m.dock) { dock = (int)k; break; }
            if (dock < 0) continue;
            const Prop& p = g_world.props[dock];
            Vec3 f(sinf(p.yaw), 0, cosf(p.yaw)), sd(f.z, 0, -f.x);   // out over the water, and across
            look = p.pos + f * 9; look.y = p.pos.y;
            from = p.pos - f * 10 + sd * 16; from.y = g_world.GroundHeight(from.x, from.z) + 3.0f;
            tod = 17.5f; name = "Riverbend: the ferry landing";
        }
        if (at(s)) {
            G.env.timeOfDay = tod; G.screen = SCR_NONE; G.cardT = -1;
            G.state = GS_PHOTO; G.photoHud = false; G.photoLetterbox = false;
            G.photoPos = from; Vec3 d = look - from;
            G.photoYaw = atan2f(d.x, d.z); G.photoPitch = -atan2f(d.y, sqrtf(d.x * d.x + d.z * d.z));
            Vec3 back = from - Normalize(Vec3(d.x, 0, d.z)) * 10;   // the player stands out of shot behind the camera
            back.y = g_world.Height(back.x, back.z);
            G.pl.pos = back; G.pl.vel = Vec3(); G.pl.mounted = false;
            G.horse.a.pose.pos = back - Normalize(Vec3(d.x, 0, d.z)) * 3; G.horse.a.pose.pos.y = g_world.Height(G.horse.a.pose.pos.x, G.horse.a.pose.pos.z);
        }
        if (at(s + 2.0f) && name) { LOG("TOWNS shot: %s", name); g_renderer.RequestScreenshot(); }
    }
}
static double s_last = 0, s_fpsTimer = 0, s_cpuUpd = 0, s_cpuWait = 0, s_cpuRec = 0, s_cpuPresent = 0;
static int s_fpsFrames = 0;
static float s_autoT = 0;

static void Shutdown() {
    if (g_game.state == GS_PLAY && !g_game.noAutosave) g_game.SaveGame();
    g_game.SaveSettings();
    g_gfx.WaitIdle();
    g_audio.Shutdown();
    g_renderer.Shutdown();
    g_gfx.Shutdown();
    LOG("Goodbye");
}

// One frame of the game loop; returns false when the game should exit.
static bool RunFrame() {
    if (g_platform.quit || g_game.quitRequested) return false;
    bool tour = s_tour, models = s_models;
    float& autoT = s_autoT;
    g_platform.Pump();
    HandleResize();
    if (g_platform.minimized) { Sleep(30); g_platform.EndFrame(); return true; }
    double now = g_platform.Now();
    float dt = (float)(now - s_last);
    s_last = now;
#ifdef __EMSCRIPTEN__
    dt = std::min(dt, 0.1f);   // hidden tabs pause requestAnimationFrame
#endif

    if (tour) {
#ifdef __EMSCRIPTEN__
        // ?tour&fast: when the browser can only present a frame or two a second (display asleep,
        // background window), simulate several fixed steps per rendered frame so a tour still
        // finishes in minutes; the last step before each shot runs alone so the image is settled
        static int fast = EM_ASM_INT({ return location.search.indexOf('fast') >= 0 ? 1 : 0; });
        if (fast) {
            static const float shots[] = {2, 8, 16, 22, 25.5f, 28.2f, 33, 37, 42.5f, 50, 52.5f, 58, 60.8f, 62.5f, 64.5f, 67.5f};
            int steps = 5;
            for (float st : shots) if (autoT < st && autoT + 0.6f >= st) steps = 1;
            for (int k = 0; k < steps - 1; k++) {
                float prev = autoT; autoT += 1.0f / 30;
                Tour(autoT, prev);
                g_game.Update(1.0f / 30);
                auto& in = g_platform.in;
                memcpy(in.keyPrev, in.key, sizeof in.key); memcpy(in.mousePrev, in.mouse, sizeof in.mouse);
                in.key['E'] = in.key['W'] = in.key[VK_SHIFT] = in.key['M'] = in.key[VK_ESCAPE] = in.key['Q'] = in.key['G'] = in.key['X'] = in.key['Z'] = in.key['B'] = false; in.mouse[0] = in.mouse[1] = false;
            }
            dt = 1.0f / 30;
        }
#endif
        float prev = autoT;
        autoT += std::min(dt, 0.05f);
        if (prev < 2 && autoT >= 2) g_renderer.RequestScreenshot();   // title screen
        // jump straight to a later stop (SR_TOUR_AT=54 natively, ?tour&at=54 in the browser)
        static float jumpAt = -1;
        if (jumpAt < 0) {
#ifdef __EMSCRIPTEN__
            jumpAt = (float)EM_ASM_DOUBLE({ var m = /[?&]at=([0-9.]+)/.exec(location.search); return m ? parseFloat(m[1]) : 0; });
#else
            const char* e = getenv("SR_TOUR_AT"); jumpAt = e ? (float)atof(e) : 0;
#endif
        }
        if (jumpAt > 5 && prev < 5 && autoT >= 5) { autoT = jumpAt - 1.0f; prev = autoT - 0.01f; }
        Tour(autoT, prev);
        if (autoT > 346) return false;
    }
    if (s_towns) {
        float prev = autoT;
        autoT += std::min(dt, 0.05f);
        TownsTour(autoT, prev);
        if (autoT > kTownsStart + kTownsViews * kTownsStep + 1) return false;
    }
    if (models) {
        float prev = autoT;
        autoT += std::min(dt, 0.05f);
        Models(autoT, prev);
        if (autoT > 5 + (g_modelCount - g_modelFirst) * 3 + 2.0f) return false;   // leave the last shot time to save
    }

    double c0 = g_platform.Now();
    g_game.Update(dt);
    double c1 = g_platform.Now();
    g_gfx.BeginFrame();
    double c2 = g_platform.Now();
    g_renderer.BeginFrame(g_game.cam, g_game.env);
    g_world.DrawProps(g_renderer, g_game.cam, g_renderer.settings.treeDistance);
    g_game.Draw();
    if (models) DrawModelScene();
    g_game.DrawHud();
    g_renderer.drawUi = !g_game.hideUiThisFrame;
    g_renderer.Render();
    double c3 = g_platform.Now();
    g_gfx.EndFrame(g_renderer.settings.vsync);
    double c4 = g_platform.Now();
    s_cpuUpd += c1 - c0; s_cpuWait += c2 - c1; s_cpuRec += c3 - c2; s_cpuPresent += c4 - c3;
    g_renderer.AfterPresent();
    g_platform.EndFrame();
    if (tour) { auto& in = g_platform.in; in.key['E'] = in.key['W'] = in.key[VK_SHIFT] = in.key['M'] = in.key[VK_ESCAPE] = in.key['Q'] = in.key['G'] = in.key['X'] = in.key['Z'] = in.key['B'] = false; in.mouse[0] = in.mouse[1] = false; }

    // keeping the frame rate: laptops and desktops range from integrated GPUs to gaming cards. Judged over 2 s
    // windows with hysteresis so it settles. Strand hair goes first (natively too: it is the costliest thing on
    // screen up close and thinning it barely shows); in the browser the internal resolution follows. On the way
    // back up the resolution recovers before the hair.
    if (!tour && !models) {
        static float winT = 0; static int winN = 0; static bool winBad = false;
        winT += dt; winN++;
        if (dt >= 0.099f) winBad = true;   // hidden tab / hitch: don't judge this window
        if (winT > 2.0f) {
            float fps = winN / winT;
            float& ha = g_renderer.hairAuto;
            float nha = ha;
#ifdef __EMSCRIPTEN__
            float& ds = g_renderer.dynScale;
            float nds = ds;
#else
            float ds = 1.0f, nds = 1.0f;
#endif
            if (!winBad && g_game.state == GS_PLAY) {
                if (fps < 42) {
                    if (ha > 0.4f) nha = std::max(0.35f, ha - (fps < 30 ? 0.3f : 0.15f));
                    else if (ds > 0.62f) nds = std::max(0.6f, ds - (fps < 30 ? 0.12f : 0.06f));
                    else if (ha > 0.16f) nha = std::max(0.15f, ha - 0.1f);
                } else if (fps > 57) {
                    if (ds < 1.0f) nds = std::min(1.0f, ds + 0.05f);
                    else if (ha < 1.0f) nha = std::min(1.0f, ha + 0.1f);
                }
            }
            if (nha != ha) { ha = nha; LOG("hair detail %.2f (%.0f fps)", ha, fps); }
#ifdef __EMSCRIPTEN__
            if (nds != ds) { ds = nds; g_renderer.OnResize(); LOG("dynamic resolution %.2f (%.0f fps)", ds, fps); }
#else
            (void)ds; (void)nds;
#endif
            winT = 0; winN = 0; winBad = false;
        }
    }
    s_fpsTimer += dt; s_fpsFrames++;
    if (s_fpsTimer > 10) {
        LOG("fps %.1f  instances %d  draws %d  npcs %zu  animals %zu  particles %zu", s_fpsFrames / s_fpsTimer, g_renderer.stats_instances,
            g_renderer.stats_draws, g_game.npcs.size(), g_game.animals.size(), g_game.particles.size());
        double k = 1000.0 / s_fpsFrames;
        LOG("  cpu ms: update %.1f  waitGpu %.1f  record %.1f  present %.1f | gpu %.1f ms at %ux%u", s_cpuUpd * k, s_cpuWait * k, s_cpuRec * k, s_cpuPresent * k,
            g_gfx.gpuMs, g_renderer.SceneW(), g_renderer.SceneH());
        char buf[512]; int n = 0;
        for (u32 i = 0; i < g_gfx.passCount && n < 480; i++) n += snprintf(buf + n, sizeof buf - n, " %s %.1f", g_gfx.passName[i], g_gfx.passMs[i]);
        LOG("  gpu passes:%s", buf);
        s_cpuUpd = s_cpuWait = s_cpuRec = s_cpuPresent = 0;
        s_fpsTimer = 0; s_fpsFrames = 0;
    }
    return true;
}

#ifdef __EMSCRIPTEN__
static void WebFrame() {
    if (!RunFrame()) { Shutdown(); emscripten_cancel_main_loop(); }
}

int main() {
    LogInit("SundownRidge.log");
    LOG("Sundown Ridge starting (web)");
    bool maximize = false;
    // ?tour runs the scripted screenshot tour (shots are POSTed to tools/web/devserver.py)
    s_tour = EM_ASM_INT({ return location.search.indexOf('tour') >= 0 ? 1 : 0; }) != 0;
    // ?models runs the model viewer (&from=N starts at scene N)
    s_models = EM_ASM_INT({ return location.search.indexOf('models') >= 0 ? 1 : 0; }) != 0;
    if (s_models) g_modelFirst = EM_ASM_INT({ const m = location.search.match(/from=([0-9]+)/); return m ? parseInt(m[1]) : 0; });
    if (s_models) g_modelCount = EM_ASM_INT({ const m = location.search.match(/to=([0-9]+)/); return m ? parseInt(m[1]) + 1 : 35; });
    g_game.noAutosave = s_tour || s_models;
    if (s_tour) EM_ASM({ fetch('tourstart', { method: 'POST' }).catch(() => {}); });
#else
int WINAPI WinMain(HINSTANCE, HINSTANCE, LPSTR, int) {
    LogInit("SundownRidge.log");
    LOG("Sundown Ridge starting");
    // optional: --shots file.txt runs an automated screenshot tour (used for testing)
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    bool tour = false, models = false, maximize = false;
    for (int i = 1; i < argc; i++) {
        if (wcscmp(argv[i], L"--tour") == 0) tour = true;
        if (wcscmp(argv[i], L"--models") == 0) models = true;
        if (wcscmp(argv[i], L"--skin-debug") == 0 && i + 1 < argc) g_renderer.skinDebug = _wtoi(argv[++i]);
        if (wcscmp(argv[i], L"--models-from") == 0 && i + 1 < argc) { models = true; g_modelFirst = _wtoi(argv[++i]); }
        if (wcscmp(argv[i], L"--max") == 0) maximize = true;
        if (wcscmp(argv[i], L"--towns") == 0) s_towns = true;
    }
    s_tour = tour; s_models = models;
    g_game.noAutosave = tour || models || s_towns;
#endif

    if (!g_platform.Init("Sundown Ridge", 1600, 900)) Fatal("Could not create the window.");
#ifndef __EMSCRIPTEN__
    if (maximize) { ShowWindow(g_platform.hwnd, SW_MAXIMIZE); g_platform.Pump(); }
#endif
    (void)maximize;
    g_gfx.Init(g_platform.hwnd, g_platform.width, g_platform.height);
    g_renderer.Init();
    g_ui.Init();
    g_audio.Init();
    g_game.state = GS_LOADING;
    LoadingFrame(0.0f, "Preparing the frontier");

    double t0 = g_platform.Now();
    g_world.BuildMeshes(g_renderer);
    g_chars.BuildMeshes(g_renderer);
    LoadingFrame(0.03f, "Shaping the land");
    g_world.Generate(1234, [](float p, const char* s) { LOG("gen %.0f%% %s", p * 100, s); LoadingFrame(p * 0.95f, s); });
    g_renderer.FinalizeMeshes();
    g_renderer.SetWorld(&g_world);
    LOG("World ready in %.2f s", g_platform.Now() - t0);
    LoadingFrame(1.0f, "Saddling up");
    g_game.Init();

    s_last = g_platform.Now();
#ifdef __EMSCRIPTEN__
    EM_ASM({ if (Module.onReady) Module.onReady(); });
    emscripten_set_main_loop(WebFrame, 0, false);
    return 0;
#else
    while (RunFrame()) {}
    Shutdown();
    return 0;
#endif
}
