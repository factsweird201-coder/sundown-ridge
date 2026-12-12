// HUD and menus: minimap, cores, compass, prompts, notifications, the full map,
// shops, pause/settings/controls, title, loading, death and photo mode overlays.
#include "Game.h"
#include "Ui.h"

static Input& Inp() { return g_platform.in; }
static const float kMapSpan = kPlayHalf * 2 + 200.0f;   // same span the parchment map is drawn over (World::BuildMap)
static u32 Parch(float a = 1) { return RGBA(0.94f, 0.86f, 0.72f, a); }
static u32 Gold(float a = 1) { return RGBA(0.92f, 0.72f, 0.28f, a); }
static u32 Blood(float a = 1) { return RGBA(0.78f, 0.16f, 0.12f, a); }
static u32 Ink(float a = 1) { return RGBA(0.16f, 0.1f, 0.06f, a); }

static Vec2 MapUV(const Vec3& p) { return Vec2((p.x + kMapSpan * 0.5f) / kMapSpan, (kMapSpan * 0.5f - p.z) / kMapSpan); }

// ------------------------------------------------------------------ generic menu
int Game::MenuList(const std::vector<std::string>& items, int& sel, float x, float y, float size, float spacing, Align a, const std::vector<bool>* enabled) {
    Input& in = Inp();
    Ui& u = g_ui;
    int n = (int)items.size();
    if (n == 0) return -1;
    auto ok = [&](int i) { return !enabled || (*enabled)[i]; };
    int dir = 0;
    if (in.Pressed('W') || in.Pressed(VK_UP) || in.PadPressed(PAD_UP)) dir = -1;
    if (in.Pressed('S') || in.Pressed(VK_DOWN) || in.PadPressed(PAD_DOWN)) dir = 1;
    if (dir) {
        for (int k = 0; k < n; k++) { sel = (sel + dir + n) % n; if (ok(sel)) break; }
        g_audio.Play(SFX_UI_MOVE, 0.4f);
    }
    sel = Clamp((float)sel, 0, (float)(n - 1));
    int clicked = -1;
    for (int i = 0; i < n; i++) {
        float tw = u.TextWidth(items[i], size);
        float ix = a == ALIGN_CENTER ? x - tw / 2 : (a == ALIGN_RIGHT ? x - tw : x);
        float iy = y + i * spacing;
        bool hover = in.mouseX >= ix - u.S(20) && in.mouseX <= ix + tw + u.S(20) && in.mouseY >= iy && in.mouseY <= iy + size * 1.15f;
        if (hover && in.mouseMovedThisFrame && ok(i) && sel != i) { sel = i; g_audio.Play(SFX_UI_MOVE, 0.3f); }
        if (hover && in.MousePressed(0) && ok(i)) clicked = i;
        bool s = sel == i;
        u32 col = !ok(i) ? Parch(0.35f) : (s ? Gold() : Parch(0.85f));
        if (s) u.Diamond(ix - u.S(18), iy + size * 0.55f, u.S(5), Gold());
        u.Text(items[i], ix, iy, size, col, ALIGN_LEFT);
    }
    if ((in.Pressed(VK_RETURN) || in.Pressed(VK_SPACE) || in.Pressed('E') || in.PadPressed(PAD_A)) && ok(sel)) clicked = sel;
    if (clicked >= 0) g_audio.Play(SFX_UI_CLICK, 0.6f);
    return clicked;
}

// ------------------------------------------------------------------ top level
void Game::DrawHud() {
    Ui& u = g_ui;
    u.BeginFrame((float)g_gfx.width, (float)g_gfx.height);
    g_renderer.uiMask = Vec4(0, 0, 0, 0);
    switch (state) {
    case GS_LOADING: DrawLoading(); break;
    case GS_TITLE:
        if (screen == SCR_SETTINGS) DrawSettings();
        else if (screen == SCR_CONTROLS) DrawControls();
        else DrawTitle();
        break;
    case GS_PLAY:
        if (screen == SCR_NONE) { if (vistaPlace >= 0) DrawVistaCard(); else DrawPlayHud(); }
        else if (screen == SCR_PAUSE) DrawPause();
        else if (screen == SCR_SETTINGS) DrawSettings();
        else if (screen == SCR_CONTROLS) DrawControls();
        else if (screen == SCR_MAP) DrawMap();
        else if (screen == SCR_SHOP) DrawShop();
        if (screen != SCR_MAP && dialogT <= 0) DrawNotes();
        break;
    case GS_PHOTO: if (photoHud) DrawPhotoHud(); DrawNotes(); break;
    case GS_DEAD: DrawDeath(); break;
    }
    if (flashT > 0) u.Rect(0, 0, u.w, u.h, RGBA(1, 1, 1, flashT * 1.6f));
}

// ------------------------------------------------------------------ loading / title / death
void Game::DrawLoading() {
    Ui& u = g_ui;
    u.Rect(0, 0, u.w, u.h, RGBA(0.05f, 0.035f, 0.025f, 1));
    u.Gradient(0, u.h * 0.55f, u.w, u.h * 0.45f, RGBA(0.35f, 0.16f, 0.06f, 0.0f));
    float cy = u.h * 0.38f;
    u.Text("SUNDOWN RIDGE", u.w / 2, cy - u.S(90), u.S(120), Gold(), ALIGN_CENTER, FONT_TITLE);
    u.Text("A Frontier Story", u.w / 2, cy + u.S(50), u.S(32), Parch(0.8f), ALIGN_CENTER);
    float bw = u.S(560), bx = u.w / 2 - bw / 2, by = u.h * 0.7f;
    u.Rect(bx, by, bw, u.S(4), Parch(0.18f));
    u.Rect(bx, by, bw * Saturate(loadProgress), u.S(4), Gold());
    u.Text(loadText + "...", u.w / 2, by + u.S(18), u.S(26), Parch(0.75f), ALIGN_CENTER);
    static const char* tips[] = {"Tip: hold Shift on horseback and tap it again to push into a gallop.",
                                 "Tip: Steady Hand (F while aiming) slows time. Whiskey refills it.",
                                 "Tip: crouch (C) to sneak up on outlaw camps and skittish deer.",
                                 "Tip: vistas are marked by stone cairns and flags on high ground."};
    u.Text(tips[(int)(realTime / 4) % 4], u.w / 2, u.h - u.S(80), u.S(24), Parch(0.5f), ALIGN_CENTER);
}

void Game::DrawTitle() {
    Ui& u = g_ui;
    Input& in = Inp();
    float a = Saturate(titleT / 2.0f);
    u.Gradient(0, 0, u.w * 0.55f, u.h, RGBA(0, 0, 0, 0.0f));
    for (int k = 0; k < 24; k++) { float x0 = floorf(u.w * 0.02f * k), x1 = floorf(u.w * 0.02f * (k + 1)); u.Rect(x0, 0, x1 - x0, u.h, RGBA(0, 0, 0, 0.42f * a * (1 - k / 24.0f))); }
    float x = u.S(120), y = u.h * 0.2f;
    u.Text("SUNDOWN", x, y, u.S(130), Gold(a), ALIGN_LEFT, FONT_TITLE);
    u.Text("RIDGE", x + u.S(6), y + u.S(118), u.S(130), Gold(a), ALIGN_LEFT, FONT_TITLE);
    u.Rect(x + u.S(8), y + u.S(272), u.S(380), u.S(2), Parch(0.6f * a));
    u.Text("A Frontier Story", x + u.S(8), y + u.S(284), u.S(30), Parch(0.85f * a), ALIGN_LEFT);
    if (titleT < 1.2f) return;
    std::vector<std::string> items;
    std::vector<int> ids;
    if (hasSave) { items.push_back("Continue"); ids.push_back(0); }
    items.push_back("New Game"); ids.push_back(1);
    items.push_back("Settings"); ids.push_back(2);
    items.push_back("Controls"); ids.push_back(3);
    items.push_back("Quit"); ids.push_back(4);
    int c = MenuList(items, titleSel, x + u.S(30), u.h * 0.58f, u.S(40), u.S(56), ALIGN_LEFT);
    if (c >= 0) {
        switch (ids[c]) {
        case 0: LoadGame(); break;
        case 1: NewGame(); break;
        case 2: screen = SCR_SETTINGS; settingsReturn = SCR_TITLE_MENU; settingsSel = 0; break;
        case 3: screen = SCR_CONTROLS; settingsReturn = SCR_TITLE_MENU; break;
        case 4: quitRequested = true; break;
        }
    }
#ifdef __EMSCRIPTEN__
    u.Text("WebGPU  |  Every sight and sound generated at launch", u.w - u.S(40), u.h - u.S(56), u.S(22), Parch(0.45f), ALIGN_RIGHT);
#else
    u.Text("DirectX 12  |  Every sight and sound generated at launch", u.w - u.S(40), u.h - u.S(56), u.S(22), Parch(0.45f), ALIGN_RIGHT);
#endif
    (void)in;
}

void Game::DrawDeath() {
    Ui& u = g_ui;
    float a = Saturate((deathT - 1.0f) / 1.5f);
    u.Text("You have fallen", u.w / 2, u.h * 0.4f, u.S(96), Blood(a), ALIGN_CENTER, FONT_TITLE);
    u.Text("The frontier is unforgiving.", u.w / 2, u.h * 0.4f + u.S(120), u.S(30), Parch(a * 0.8f), ALIGN_CENTER);
    if (deathT > 4) u.Text("Press Enter to continue", u.w / 2, u.h * 0.72f, u.S(28), Parch(0.5f + 0.3f * sinf(realTime * 3)), ALIGN_CENTER);
}

// ------------------------------------------------------------------ play HUD
void Game::DrawPlayHud() {
    Ui& u = g_ui;
    if (dialogT > 0) { DrawStory(); return; }
    float mr = u.S(108), mcx = u.S(56) + mr, mcy = u.h - u.S(56) - mr;
    DrawMinimap(mcx, mcy, mr);
    DrawCores(mcx + mr + u.S(34), mcy - mr + u.S(26));
    DrawCompass();
    DrawLawHud();
    DrawTalkHud();
    // money / time
    float rx = u.w - u.S(48), ty = u.S(36);
    u.Text(Format("$%d", pl.money), rx, ty, u.S(44), Parch(), ALIGN_RIGHT, FONT_BODY);
    const char* weather = env.rain > 0.3f ? "Rain" : (env.cloudCover > 0.65f ? "Overcast" : (env.cloudCover > 0.4f ? "Cloudy" : "Clear"));
    u.Text(Format("Day %d   %s   %s", env.day, env.ClockString(), weather), rx, ty + u.S(50), u.S(24), Parch(0.75f), ALIGN_RIGHT);
    if (saveIconT > 0) u.Text("Game saved", u.w / 2, u.S(96), u.S(22), Parch(0.8f * Saturate(saveIconT)), ALIGN_CENTER);
    if (activeBounty >= 0) {
        const Bounty& b = bounties[activeBounty];
        u.Text(b.status == 2 ? "Collect your reward" : "Bounty", rx, ty + u.S(92), u.S(22), Gold(0.9f), ALIGN_RIGHT);
        u.Text(b.name, rx, ty + u.S(118), u.S(26), Parch(0.9f), ALIGN_RIGHT);
    }
    // weapon
    {
        float wx = u.w - u.S(48), wy = u.h - u.S(110);
        bool rifle = pl.weapon == 2;
        int clip = rifle ? pl.rifleClip : pl.revolverClip, res = rifle ? pl.rifleAmmo : pl.revolverAmmo, mx = rifle ? 8 : 6;
        u.Text(rifle ? "Lever-Action Rifle" : (pl.longBarrel ? "Long-Barrel Revolver" : "Cattleman Revolver"), wx, wy, u.S(24), Parch(0.8f), ALIGN_RIGHT);
        for (int i = 0; i < mx; i++) {
            float bx = wx - u.S(110) - i * u.S(14);
            u.Rect(bx, wy + u.S(40), u.S(8), u.S(22), i < clip ? Gold() : Parch(0.18f));
        }
        u.Text(Format("%d", res), wx, wy + u.S(34), u.S(32), Parch(), ALIGN_RIGHT);
        if (pl.reloadT > 0) {
            float full = rifle ? 2.3f : 1.7f;
            u.Rect(wx - u.S(200), wy + u.S(72), u.S(200), u.S(3), Parch(0.2f));
            u.Rect(wx - u.S(200), wy + u.S(72), u.S(200) * (1 - pl.reloadT / full), u.S(3), Parch(0.9f));
            u.Text("Reloading", wx, wy + u.S(80), u.S(20), Parch(0.6f), ALIGN_RIGHT);
        }
        if (pl.tonics > 0) u.Text(Format("[T] Tonic x%d", pl.tonics), wx, wy - u.S(36), u.S(20), Parch(0.55f), ALIGN_RIGHT);
    }
    // crosshair
    float cx = u.w / 2, cy = u.h / 2;
    // reticle: a small white dot with a soft dark rim, a touch larger when the gun is up and red over a target
    {
        float k = pl.aimBlend;
        float r = std::max(u.S(Lerp(2.3f, 3.1f, k)), 1.8f);
        float al = Lerp(0.7f, 0.95f, k);
        u32 dot = (aimOnTarget && k > 0.5f) ? RGBA(0.86f, 0.10f, 0.07f, al) : RGBA(1, 1, 1, al);
        u.Circle(cx, cy, r + std::max(u.S(1.3f), 1.0f), RGBA(0, 0, 0, 0.45f * al));
        u.Circle(cx, cy, r, dot);
    }
    if (aimLock && pl.aimBlend > 0.5f) u.Text("Aim locked  -  tap Q to lower", cx, cy + u.S(60), u.S(18), Parch(0.5f), ALIGN_CENTER);
    // hits: a small white X around the dot; kills: the X turns red and opens up
    if (hitMarker > 0) {
        bool kill = killMarker > 0;
        float t = Saturate(hitMarker * 4), g = u.S(kill ? 7.0f + (1 - t) * 4 : 6.0f), s = u.S(kill ? 8.0f : 6.0f);
        u32 c = kill ? RGBA(0.86f, 0.10f, 0.07f, t) : RGBA(1, 1, 1, t * 0.9f);
        u32 sh = RGBA(0, 0, 0, t * 0.4f);
        for (int pass = 0; pass < 2; pass++) {
            float w = u.S(pass ? 2.0f : 3.4f); u32 col = pass ? c : sh;
            u.Line(cx - g - s, cy - g - s, cx - g, cy - g, w, col); u.Line(cx + g + s, cy - g - s, cx + g, cy - g, w, col);
            u.Line(cx - g - s, cy + g + s, cx - g, cy + g, w, col); u.Line(cx + g + s, cy + g + s, cx + g, cy + g, w, col);
        }
    }
    // NPC speech: kept whole on screen, the same line said by two people at once shown once, and lines that would
    // overlap stacked rather than drawn over each other (nearest speaker first)
    {
        struct Bark { const Npc* n; float d; Vec2 sp; };
        std::vector<Bark> barks;
        for (auto& n : npcs) {
            if (n.sayT <= 0 || n.say.empty() || n.state == NS_DEAD) continue;
            Vec3 hp = n.pose.pos + Vec3(0, 2.15f, 0);
            float d = Distance(hp, cam.pos);
            Vec2 sp;
            if (d > 30 || !cam.Project(hp, u.w, u.h, sp)) continue;
            barks.push_back({&n, d, sp});
        }
        std::sort(barks.begin(), barks.end(), [](const Bark& a, const Bark& b) { return a.d < b.d; });
        struct Box { float x0, y0, x1, y1; };
        std::vector<Box> used;
        std::vector<const std::string*> said;
        const float fs = u.S(24), lineH = u.S(58), edge = u.S(16);
        for (const Bark& b : barks) {
            const Npc& n = *b.n;
            bool dup = false;
            for (auto* t : said) dup |= *t == n.say;
            if (dup) continue;
            said.push_back(&n.say);
            float hw = std::max(u.TextWidth(n.say, fs), n.name.empty() ? 0.0f : u.TextWidth(n.name, u.S(20))) * 0.5f + u.S(6);
            float x = Clamp(b.sp.x, hw + edge, u.w - hw - edge);
            float y = Clamp(b.sp.y, u.S(150), u.h - u.S(230));
            for (int guard = 0; guard < 6; guard++) {
                bool hit = false;
                for (const Box& o : used)
                    if (x - hw < o.x1 && x + hw > o.x0 && y - u.S(32) < o.y1 && y + u.S(26) > o.y0) { hit = true; break; }
                if (!hit) break;
                y -= lineH;
            }
            used.push_back({x - hw, y - u.S(32), x + hw, y + u.S(26)});
            float al = Saturate(n.sayT * 2);
            if (!n.name.empty()) u.Text(n.name, x, y - u.S(30), u.S(20), Gold(al), ALIGN_CENTER);
            u.Text(n.say, x, y, fs, Parch(al), ALIGN_CENTER);
        }
    }
    // bounty target marker
    for (auto& n : npcs) {
        if (n.role != ROLE_LEADER || n.state == NS_DEAD) continue;
        Vec2 sp;
        if (Distance(n.pose.pos, cam.pos) < 150 && cam.Project(n.pose.pos + Vec3(0, 2.3f, 0), u.w, u.h, sp)) {
            u.Diamond(sp.x, sp.y, u.S(7), Blood(0.9f));
            u.Text(n.name, sp.x, sp.y - u.S(34), u.S(20), Blood(0.9f), ALIGN_CENTER);
        }
    }
    // prompts
    if (!prompt.empty()) {
        float pw = u.TextWidth(prompt, u.S(28)), py = u.h - u.S(150);
        u.Panel(u.w / 2 - pw / 2 - u.S(10), py - u.S(4), pw + u.S(20), u.S(36), 0.55f);
        u.Text(prompt, u.w / 2, py, u.S(28), Parch(), ALIGN_CENTER);
        if (!prompt2.empty()) u.Text(prompt2, u.w / 2, py + u.S(44), u.S(22), Parch(0.6f), ALIGN_CENTER);
    }
    if (pl.steadyActive) u.Text("STEADY HAND", u.w / 2, u.S(120), u.S(26), Gold(0.6f + 0.3f * sinf(realTime * 6)), ALIGN_CENTER);
    if (pl.mounted && horse.stamina < 15 && horse.gallopBoost > 0.3f) u.Text(horse.name + " is exhausted", u.w / 2, u.h - u.S(200), u.S(24), Blood(0.85f), ALIGN_CENTER);
    DrawStory();
}

// story: objective, talk markers, chapter cards, conversation subtitles
void Game::DrawStory() {
    Ui& u = g_ui;
    if (dialogT > 0 && dialogIdx < dialog.size()) {
        DrawCutsceneOverlay();
        const DialogLine& d = dialog[dialogIdx];
        float a = Saturate(dialogT * 5);
        float y = u.h * 0.80f;
        if (cutActive && d.speaker.empty() && !d.text.empty()) {   // a caption: place and time
            float ca = SmoothStep(0.4f, 1.6f, dialogT) * (1 - SmoothStep(d.dur - 1.2f, d.dur - 0.2f, dialogT));
            u.Text(d.text, u.w / 2, u.h * 0.5f - u.S(20), u.S(54), Parch(ca), ALIGN_CENTER, FONT_TITLE);
            u.Text("[E] Next    [Esc] Skip scene", u.w - u.S(60), u.h - u.S(150), u.S(20), Parch(0.35f), ALIGN_RIGHT);
            return;
        }
        u.Text(d.speaker, u.w / 2, y - u.S(46), u.S(26), d.player ? Parch(0.75f * a) : Gold(a), ALIGN_CENTER);
        float wrap = u.S(1100);
        float tw = u.TextWidth(d.text, u.S(32));
        if (tw <= wrap) u.Text(d.text, u.w / 2, y, u.S(32), Parch(a), ALIGN_CENTER);
        else u.TextWrapped(d.text, u.w / 2 - wrap / 2, y, wrap, u.S(32), Parch(a), 1.2f, ALIGN_CENTER);
        u.Text(cutActive ? "[E] Next    [Esc] Skip scene" : "[E] Continue", u.w - u.S(60), u.h - u.S(150), u.S(20), Parch(0.45f), ALIGN_RIGHT);
        return;
    }
    // objective under the clock (and under the bounty, if one is active)
    if (hasObjective && !objective.empty() && vistaPlace < 0) {
        float rx = u.w - u.S(48), y = u.S(36) + u.S(92) + (activeBounty >= 0 ? u.S(66) : 0);
        u.Text("OBJECTIVE", rx, y, u.S(20), Gold(0.9f), ALIGN_RIGHT);
        u.Text(objective, rx, y + u.S(24), u.S(26), Parch(0.92f), ALIGN_RIGHT);
    }
    // a chapter card has the screen to itself: markers and names fade out under it
    float cardA = 0;
    if (cardT >= 0) {
        float dur = chapter == kFinalChapter ? 9.0f : 7.0f;
        cardA = SmoothStep(0.0f, 0.6f, cardT) * (1 - SmoothStep(dur - 1.0f, dur, cardT));
    }
    // gold marker over anyone with something to say
    for (auto& n : npcs) {
        if (cardA > 0.98f) break;
        if (!n.story || n.state == NS_DEAD || !StoryCanTalk(n)) continue;
        Vec3 hp = n.pose.pos + Vec3(0, n.pose.sitting ? 1.6f : 2.25f, 0);
        float dd = Distance(hp, cam.pos);
        Vec2 sp;
        if (dd < 60 && cam.Project(hp, u.w, u.h, sp)) {
            float bob = sinf(realTime * 3) * u.S(3);
            u.Diamond(sp.x, sp.y + bob, u.S(8), Gold(0.95f * (1 - cardA)));
            if (dd < 20) u.Text(n.name, sp.x, sp.y - u.S(34), u.S(20), Gold(0.9f * (1 - cardA)), ALIGN_CENTER);
        }
    }
    // chapter card
    if (cardT >= 0) {
        float dur = chapter == kFinalChapter ? 9.0f : 7.0f;
        float a = SmoothStep(0.3f, 1.3f, cardT) * (1 - SmoothStep(dur - 1.4f, dur - 0.2f, cardT));
        float y = u.h * 0.36f;
        u.Gradient(0, y - u.S(120), u.w, u.S(330), RGBA(0, 0, 0, 0.35f * a));
        u.Text(cardKicker, u.w / 2, y - u.S(44), u.S(26), Parch(0.85f * a), ALIGN_CENTER);
        u.Text(cardTitle, u.w / 2, y, u.S(88), Gold(a), ALIGN_CENTER, FONT_TITLE);
        float lw = u.S(220) * SmoothStep(0.6f, 1.8f, cardT);
        u.Rect(u.w / 2 - lw, y + u.S(110), lw * 2, u.S(2), Parch(0.55f * a));
        if (chapter == kFinalChapter) u.Text("Thank you for playing", u.w / 2, y + u.S(126), u.S(26), Parch(0.85f * a), ALIGN_CENTER);
        else if (!objective.empty()) u.Text(objective, u.w / 2, y + u.S(126), u.S(26), Parch(0.85f * a), ALIGN_CENTER);
    }
}

void Game::DrawMinimap(float cx, float cy, float r) {
    Ui& u = g_ui;
    Vec3 p = pl.mounted ? horse.a.pose.pos : pl.pos;
    const float worldR = 320;
    Vec2 c = MapUV(p);
    float h = worldR / kMapSpan;
    u.Circle(cx, cy, r + u.S(6), RGBA(0, 0, 0, 0.45f));
    g_renderer.uiMask = Vec4(cx, cy, r, 0);
    g_renderer.UiQuadRotated(cx, cy, r * 2, r * 2, -camYaw, c.x - h, c.y - h, c.x + h, c.y + h, RGBA(1, 1, 1, 0.92f), 4);
    u.Ring(cx, cy, r + u.S(2), 0.05f, Parch(0.7f));
    float scale = r / worldR;
    auto toScreen = [&](const Vec3& w, bool clampEdge, bool& inside) {
        float sx = (w.x - p.x) * scale, sy = -(w.z - p.z) * scale;
        float a = -camYaw, cs = cosf(a), sn = sinf(a);
        Vec2 s(sx * cs - sy * sn, sx * sn + sy * cs);
        float l = Length(s);
        inside = l < r - u.S(6);
        if (!inside && clampEdge) s = s * ((r - u.S(6)) / l);
        return Vec2(cx + s.x, cy + s.y);
    };
    bool in;
    for (auto& a : animals) {
        if (a.state == AS_DEAD && !a.skinned) { Vec2 s = toScreen(a.pose.pos, false, in); if (in) u.Circle(s.x, s.y, u.S(3), RGBA(0.95f, 0.95f, 0.95f, 0.85f)); }
    }
    if (lawState == LAW_WANTED) {   // the search area, clipped to the minimap
        float sx = (lawCenter.x - p.x) * scale, sy = -(lawCenter.z - p.z) * scale;
        float a = -camYaw, cs = cosf(a), sn = sinf(a);
        Vec2 c0(cx + sx * cs - sy * sn, cy + sx * sn + sy * cs);
        float rr = lawRadius * scale;
        for (int i = 0; i < 72; i++) {
            float t0 = i * TAU / 72;
            Vec2 q(c0.x + cosf(t0) * rr, c0.y + sinf(t0) * rr);
            if (Length(q - Vec2(cx, cy)) < r - u.S(3)) u.Circle(q.x, q.y, u.S(2.2f), Blood(0.85f));
        }
        // a wash inside it: dots on a grid
        float stepPx = u.S(9);
        for (float gy = -r; gy <= r; gy += stepPx)
            for (float gx = -r; gx <= r; gx += stepPx) {
                Vec2 q(cx + gx, cy + gy);
                if (gx * gx + gy * gy > (r - u.S(4)) * (r - u.S(4)) || Length(q - c0) > rr) continue;
                u.Circle(q.x, q.y, u.S(1.6f), Blood(0.35f));
            }
    }
    for (auto& n : npcs) {
        if (n.role == ROLE_LAWMAN && n.state != NS_DEAD && lawState == LAW_WANTED) { Vec2 s = toScreen(n.pose.pos, false, in); if (in) { u.Circle(s.x, s.y, u.S(5), RGBA(0, 0, 0, 0.6f)); u.Circle(s.x, s.y, u.S(4), Blood(1)); } }
        else if (n.state == NS_COMBAT) { Vec2 s = toScreen(n.pose.pos, false, in); if (in) u.Circle(s.x, s.y, u.S(4), Blood(0.95f)); }
        else if (n.role == ROLE_LEADER && n.state != NS_DEAD) { Vec2 s = toScreen(n.pose.pos, false, in); if (in) u.Diamond(s.x, s.y, u.S(4), Blood(0.95f)); }
    }
    for (auto& sp : spots) { Vec2 s = toScreen(sp.pos, false, in); if (in) u.Rect(s.x - u.S(3), s.y - u.S(3), u.S(6), u.S(6), Ink(0.8f)); }
    if (!pl.mounted) { Vec2 s = toScreen(horse.a.pose.pos, true, in); u.Circle(s.x, s.y, u.S(5), RGBA(0.45f, 0.28f, 0.14f, 1)); u.Ring(s.x, s.y, u.S(5), 0.3f, Parch()); }
    for (size_t i = 0; i < g_world.places.size(); i++) {
        const Place& pc = g_world.places[i];
        if (pc.type == 2 && !pc.discovered && DistanceXZ(pc.pos, p) < 450) { Vec2 s = toScreen(pc.pos, false, in); if (in) u.Text("?", s.x, s.y - u.S(12), u.S(24), Ink(0.8f), ALIGN_CENTER, FONT_BODY, false); }
    }
    if (hasWaypoint) { Vec2 s = toScreen(waypoint, true, in); u.Diamond(s.x, s.y, u.S(6), Gold()); }
    // player arrow
    u.Triangle(cx, cy, u.S(9), (pl.mounted ? horse.a.pose.yaw : pl.yaw) - camYaw - PI / 2, RGBA(1, 1, 1, 1));
    // north indicator
    float na = -camYaw - PI / 2;
    u.Text("N", cx + cosf(na) * (r + u.S(16)), cy + sinf(na) * (r + u.S(16)) - u.S(12), u.S(22), Parch(), ALIGN_CENTER);
}

void Game::DrawCores(float x, float y) {
    Ui& u = g_ui;
    struct C { float v, core; u32 col; const char* label; };
    std::vector<C> cs = {{pl.health / 100, pl.healthCore / 100, RGBA(0.95f, 0.92f, 0.88f, 1), "Health"},
                         {pl.stamina / 100, pl.staminaCore / 100, RGBA(0.95f, 0.92f, 0.88f, 1), "Stamina"},
                         {pl.steady / 100, pl.steadyCore / 100, Gold(), "Steady"}};
    if (pl.mounted || DistanceXZ(horse.a.pose.pos, pl.pos) < 25) cs.push_back({horse.stamina / 100, 1, RGBA(0.75f, 0.52f, 0.3f, 1), "Horse"});
    float r = u.S(17);
    for (size_t i = 0; i < cs.size(); i++) {
        float cy = y + i * u.S(46);
        const C& c = cs[i];
        u.Circle(x, cy, r + u.S(3), RGBA(0, 0, 0, 0.45f));
        u.Arc(x, cy, r, 0.999f, RGBA(1, 1, 1, 0.12f));
        u32 col = (i == 0 && c.v < 0.3f) ? Blood(0.6f + 0.4f * sinf(realTime * 8)) : c.col;
        u.Arc(x, cy, r, c.v, col);
        u.Circle(x, cy, r * 0.62f * Lerp(0.25f, 1.0f, c.core), WithAlpha(col, 0.55f));
    }
}

void Game::DrawCompass() {
    Ui& u = g_ui;
    float cx = u.w / 2, y = u.S(34), half = u.S(300);
    float range = PI * 0.55f;
    u.Gradient(cx - half, y - u.S(6), half * 2, u.S(40), RGBA(0, 0, 0, 0.25f));
    static const char* names[] = {"N", "NE", "E", "SE", "S", "SW", "W", "NW"};
    for (int i = 0; i < 24; i++) {
        float a = i * TAU / 24;
        float rel = WrapAngle(a - camYaw);
        if (fabsf(rel) > range) continue;
        float x = cx + rel / range * half;
        float al = 1 - fabsf(rel) / range;
        if (i % 3 == 0) u.Text(names[i / 3], x, y - u.S(2), u.S(i % 6 == 0 ? 26 : 20), Parch(al), ALIGN_CENTER);
        else u.Rect(x - u.S(1), y + u.S(6), u.S(2), u.S(10), Parch(al * 0.6f));
    }
    Vec3 p = pl.mounted ? horse.a.pose.pos : pl.pos;
    auto marker = [&](const Vec3& w, u32 col, bool diamond) {
        float a = atan2f(w.x - p.x, w.z - p.z);
        float rel = WrapAngle(a - camYaw);
        float x = cx + Clamp(rel / range, -1, 1) * half;
        if (diamond) u.Diamond(x, y + u.S(34), u.S(5), col); else u.Circle(x, y + u.S(34), u.S(4), col);
    };
    if (hasWaypoint) { marker(waypoint, Gold(), true); u.Text(Format("%.0f m", DistanceXZ(p, waypoint)), cx, y + u.S(44), u.S(18), Gold(0.7f), ALIGN_CENTER); }
    if (!pl.mounted && DistanceXZ(horse.a.pose.pos, p) > 30) marker(horse.a.pose.pos, RGBA(0.75f, 0.5f, 0.28f, 1), false);
}

void Game::DrawNotes() {
    Ui& u = g_ui;
    float y = u.S(48), x = u.S(48);
    for (auto& n : notes) {
        float a = Saturate(n.t * 4) * Saturate((n.dur - n.t) * 2);
        float slide = (1 - Saturate(n.t * 5)) * u.S(-30);
        float w = std::max(u.TextWidth(n.title, u.S(30)), std::min(u.S(560), u.TextWidth(n.text, u.S(22)))) + u.S(10);
        float hh = n.text.empty() ? u.S(36) : u.S(36) + u.S(28) * (1 + (int)(u.TextWidth(n.text, u.S(22)) / u.S(560)));
        u.Panel(x + slide, y, w, hh, 0.5f * a);
        u.Text(n.title, x + slide, y, u.S(30), Gold(a), ALIGN_LEFT);
        if (!n.text.empty()) u.TextWrapped(n.text, x + slide, y + u.S(38), u.S(560), u.S(22), Parch(0.85f * a), 1.25f);
        y += hh + u.S(30);
    }
}

void Game::DrawVistaCard() {
    Ui& u = g_ui;
    if (vistaPlace < 0) return;
    float a = SmoothStep(0.8f, 1.8f, vistaT) * (1 - SmoothStep(5.8f, 6.8f, vistaT));
    const Place& pc = g_world.places[vistaPlace];
    float y = u.h * 0.68f;
    u.Text("VISTA DISCOVERED", u.w / 2, y - u.S(40), u.S(24), Parch(0.8f * a), ALIGN_CENTER);
    u.Text(pc.name, u.w / 2, y, u.S(84), Gold(a), ALIGN_CENTER, FONT_TITLE);
    u.Rect(u.w / 2 - u.S(160), y + u.S(104), u.S(320), u.S(2), Parch(0.5f * a));
    u.Text("+$10   Steady core restored", u.w / 2, y + u.S(116), u.S(24), Parch(0.85f * a), ALIGN_CENTER);
}

// ------------------------------------------------------------------ full map
Vec2 Game::WorldToMap(const Vec3& p, float x0, float y0, float size) const {
    Vec2 uv = MapUV(p);
    Vec2 c = MapUV(Vec3(mapCenter.x, 0, mapCenter.y));
    float span = 1.0f / mapZoom;
    return Vec2(x0 + ((uv.x - c.x) / span + 0.5f) * size, y0 + ((uv.y - c.y) / span + 0.5f) * size);
}

void Game::DrawMap() {
    Ui& u = g_ui;
    Input& in = Inp();
    u.Rect(0, 0, u.w, u.h, RGBA(0.04f, 0.03f, 0.02f, 0.94f));
    float size = std::min(u.w, u.h) * 0.88f;
    float x0 = u.w / 2 - size / 2, y0 = u.h / 2 - size / 2;
    // input: zoom, pan, waypoint
    float metersPerPx = kMapSpan / mapZoom / size;
    if (in.wheel != 0) mapZoom = Clamp(mapZoom * (in.wheel > 0 ? 1.25f : 0.8f), 1.0f, 8.0f);
    if (in.Down(VK_OEM_PLUS) || in.PadDown(PAD_RB)) mapZoom = std::min(8.0f, mapZoom * 1.02f);
    if (in.Down(VK_OEM_MINUS) || in.PadDown(PAD_LB)) mapZoom = std::max(1.0f, mapZoom / 1.02f);
    float pan = 600 / mapZoom * (1 / 60.0f);
    if (in.Down('W') || in.Down(VK_UP)) mapCenter.y += pan * 1.5f;
    if (in.Down('S') || in.Down(VK_DOWN)) mapCenter.y -= pan * 1.5f;
    if (in.Down('A') || in.Down(VK_LEFT)) mapCenter.x -= pan * 1.5f;
    if (in.Down('D') || in.Down(VK_RIGHT)) mapCenter.x += pan * 1.5f;
    mapCenter += Vec2(in.padL.x, in.padL.y) * pan * 2;
    static Vec2 lastMouse;
    Vec2 mouseNow((float)in.mouseX, (float)in.mouseY);
    if (in.MousePressed(0)) { mapDragging = true; mapDragStart = mouseNow; lastMouse = mouseNow; }
    if (mapDragging && in.MouseDown(0)) { Vec2 d = mouseNow - lastMouse; mapCenter.x -= d.x * metersPerPx; mapCenter.y += d.y * metersPerPx; }
    lastMouse = mouseNow;
    Vec2 cursor((float)in.mouseX, (float)in.mouseY);
    if (in.usingPad) cursor = Vec2(u.w / 2, u.h / 2);
    auto cursorWorld = [&]() { return Vec3(mapCenter.x + (cursor.x - u.w / 2) * metersPerPx, 0, mapCenter.y - (cursor.y - u.h / 2) * metersPerPx); };
    bool setWp = false;
    if (mapDragging && !in.MouseDown(0)) { mapDragging = false; if (Length(Vec2((float)in.mouseX, (float)in.mouseY) - mapDragStart) < 4) setWp = true; }
    if (in.MousePressed(1) || in.PadPressed(PAD_A)) setWp = true;
    if (setWp) {
        Vec3 w = cursorWorld();
        if (hasWaypoint && DistanceXZ(w, waypoint) < 40 * metersPerPx / 4) { hasWaypoint = false; g_audio.Play(SFX_UI_MOVE); }
        else { SetWaypoint(w); g_audio.Play(SFX_UI_CLICK, 0.6f); }
    }
    Vec3 pp = pl.mounted ? horse.a.pose.pos : pl.pos;
    if (in.Pressed('C') || in.PadPressed(PAD_Y)) mapCenter = Vec2(pp.x, pp.z);
    float half = kMapSpan * 0.5f / mapZoom;
    mapCenter.x = Clamp(mapCenter.x, -kMapSpan / 2 + half, kMapSpan / 2 - half);
    mapCenter.y = Clamp(mapCenter.y, -kMapSpan / 2 + half, kMapSpan / 2 - half);
    // image
    Vec2 c = MapUV(Vec3(mapCenter.x, 0, mapCenter.y));
    float s = 0.5f / mapZoom;
    u.Rect(x0 - u.S(8), y0 - u.S(8), size + u.S(16), size + u.S(16), RGBA(0.3f, 0.2f, 0.12f, 1));
    u.Image(x0, y0, size, size, c.x - s, c.y - s, c.x + s, c.y + s, RGBA(1, 1, 1, 1), false);
    auto inMap = [&](Vec2 q) { return q.x > x0 && q.x < x0 + size && q.y > y0 && q.y < y0 + size; };
    std::string hoverName;
    float hoverD = u.S(18);
    for (size_t i = 0; i < g_world.places.size(); i++) {
        const Place& pc = g_world.places[i];
        Vec2 q = WorldToMap(pc.pos, x0, y0, size);
        if (!inMap(q)) continue;
        bool bountyCamp = false;
        if (pc.type == 1) { int ci = CampOfPlace((int)i); if (ci >= 0) { for (auto& b : bounties) if (b.camp == ci && b.status == 1) bountyCamp = true; if (!camps[ci].discovered && !bountyCamp) continue; } }
        else if (!pc.discovered && pc.type != 2 && pc.type != 0) continue;   // towns are always on the map
        if (pc.type == 2 && !pc.discovered) { u.Text("?", q.x, q.y - u.S(14), u.S(26), Ink(0.55f), ALIGN_CENTER, FONT_BODY, false); continue; }
        u32 col = pc.type == 0 ? Ink(0.95f) : (pc.type == 1 ? Blood(bountyCamp ? 1.0f : 0.8f) : (pc.type == 2 ? RGBA(0.15f, 0.3f, 0.45f, 0.95f) : Ink(0.75f)));
        if (pc.type == 0) { u.Rect(q.x - u.S(7), q.y - u.S(7), u.S(14), u.S(14), col); }
        else if (pc.type == 1) { u.Circle(q.x, q.y, u.S(bountyCamp ? 9 : 6), col); if (camps[CampOfPlace((int)i)].cleared) u.Ring(q.x, q.y, u.S(11), 0.25f, Ink(0.6f)); }
        else u.Diamond(q.x, q.y, u.S(6), col);
        float d = Length(q - cursor);
        if (d < hoverD) { hoverD = d; hoverName = pc.name; }
        if (pc.type == 0 || mapZoom > 2.2f) u.Text(pc.name, q.x, q.y + u.S(10), u.S(pc.type == 0 ? 24 : 18), Ink(0.85f), ALIGN_CENTER, FONT_BODY, false);
    }
    if (hasWaypoint) { Vec2 q = WorldToMap(waypoint, x0, y0, size); if (inMap(q)) { u.Diamond(q.x, q.y, u.S(9), Gold()); u.Ring(q.x, q.y, u.S(14), 0.2f, Ink(0.8f)); } }
    { Vec2 q = WorldToMap(horse.a.pose.pos, x0, y0, size); if (!pl.mounted && inMap(q)) { u.Circle(q.x, q.y, u.S(6), RGBA(0.45f, 0.28f, 0.14f, 1)); } }
    { Vec2 q = WorldToMap(pp, x0, y0, size); if (inMap(q)) { u.Circle(q.x, q.y, u.S(11), RGBA(0, 0, 0, 0.5f)); u.Triangle(q.x, q.y, u.S(10), (pl.mounted ? horse.a.pose.yaw : pl.yaw) - PI / 2, RGBA(1, 1, 1, 1)); } }
    if (!hoverName.empty()) {
        float tw = u.TextWidth(hoverName, u.S(26));
        u.Panel(cursor.x + u.S(20), cursor.y - u.S(10), tw, u.S(32), 0.8f);
        u.Text(hoverName, cursor.x + u.S(20), cursor.y - u.S(10), u.S(26), Parch(), ALIGN_LEFT);
    }
    if (in.usingPad) u.Ring(cursor.x, cursor.y, u.S(10), 0.2f, Ink());
    // legend
    float lx = u.S(40), ly = u.S(60);
    u.Text("MAP", lx, ly, u.S(48), Gold(), ALIGN_LEFT, FONT_TITLE);
    const char* lines[] = {"Click / Right-click  Set waypoint", "Drag  Pan       Wheel  Zoom", "C  Centre on you", "M / Esc  Close"};
    for (int i = 0; i < 4; i++) u.Text(lines[i], lx, ly + u.S(70) + i * u.S(30), u.S(20), Parch(0.7f), ALIGN_LEFT);
    float ky = u.h - u.S(200);
    u.Rect(lx, ky + u.S(8), u.S(12), u.S(12), Ink()); u.Text("Town", lx + u.S(24), ky, u.S(22), Parch(0.8f));
    u.Circle(lx + u.S(6), ky + u.S(46), u.S(6), Blood()); u.Text("Outlaw camp", lx + u.S(24), ky + u.S(32), u.S(22), Parch(0.8f));
    u.Diamond(lx + u.S(6), ky + u.S(78), u.S(6), RGBA(0.35f, 0.55f, 0.8f, 1)); u.Text("Vista", lx + u.S(24), ky + u.S(64), u.S(22), Parch(0.8f));
    u.Diamond(lx + u.S(6), ky + u.S(110), u.S(6), Gold()); u.Text("Waypoint", lx + u.S(24), ky + u.S(96), u.S(22), Parch(0.8f));
    int disc = 0, total = 0;
    for (auto& pc : g_world.places) if (pc.type == 2) { total++; if (pc.discovered) disc++; }
    u.Text(Format("Vistas %d / %d", disc, total), u.w - u.S(40), u.S(60), u.S(26), Parch(0.85f), ALIGN_RIGHT);
}

// ------------------------------------------------------------------ pause / settings / controls
void Game::DrawPause() {
    Ui& u = g_ui;
    u.Rect(0, 0, u.w, u.h, RGBA(0, 0, 0, 0.45f));
    for (int k = 0; k < 24; k++) { float x0 = floorf(u.w * 0.02f * k), x1 = floorf(u.w * 0.02f * (k + 1)); u.Rect(x0, 0, x1 - x0, u.h, RGBA(0.03f, 0.02f, 0.015f, 0.65f * (1 - k / 24.0f))); }
    float x = u.S(110), y = u.h * 0.2f;
    u.Text("Paused", x, y, u.S(80), Gold(), ALIGN_LEFT, FONT_TITLE);
    std::vector<std::string> items = {"Resume", "Map", "Photo Mode", "Settings", "Controls", "Save Game", "Quit to Title", "Quit to Desktop"};
    std::vector<bool> en(items.size(), true);
    en[5] = combatT > 8;
    int c = MenuList(items, pauseSel, x + u.S(26), y + u.S(140), u.S(34), u.S(50), ALIGN_LEFT, &en);
    switch (c) {
    case 0: screen = SCR_NONE; break;
    case 1: screen = SCR_MAP; mapCenter = Vec2(pl.pos.x, pl.pos.z); mapZoom = 1.6f; break;
    case 2: screen = SCR_NONE; state = GS_PHOTO; photoPos = cam.pos; photoYaw = cam.yaw; photoPitch = cam.pitch; photoFov = g_renderer.settings.fovDeg; break;
    case 3: screen = SCR_SETTINGS; settingsReturn = SCR_PAUSE; settingsSel = 0; break;
    case 4: screen = SCR_CONTROLS; settingsReturn = SCR_PAUSE; break;
    case 5: if (SaveGame()) Notify("Game saved", "Progress written to save.txt.", 3); break;
    case 6: SaveGame(); state = GS_TITLE; screen = SCR_TITLE_MENU; titleT = 0; fadeIn = 1; g_audio.SetMusic(MUSIC_TITLE); npcs.clear(); animals.clear(); break;
    case 7: SaveGame(); quitRequested = true; break;
    default: break;
    }
    // journal panel
    float px = u.w * 0.58f, py = u.h * 0.22f, pw = u.S(560);
    u.Panel(px, py, pw, u.S(470), 0.55f);
    u.Text("Journal", px, py, u.S(44), Gold(), ALIGN_LEFT, FONT_TITLE);
    int disc = 0, total = 0;
    for (auto& pc : g_world.places) if (pc.type == 2) { total++; if (pc.discovered) disc++; }
    int campsCleared = 0; for (auto& cp : camps) if (cp.cleared) campsCleared++;
    std::vector<std::string> lines = {
        Format("Day %d, %s", env.day, env.ClockString()), Format("Money: $%d", pl.money), Format("Bounties collected: %d of %zu", pl.bountiesDone, bounties.size()),
        Format("Outlaws defeated: %d", pl.kills), Format("Animals hunted: %d", pl.animalsHunted), Format("Vistas found: %d of %d", disc, total),
        Format("Camps currently cleared: %d of %zu", campsCleared, camps.size()),
        Format("Pelts: %d deer, %d elk, %d wolf, %d bison", pl.pelts[SP_DEER], pl.pelts[SP_ELK], pl.pelts[SP_WOLF], pl.pelts[SP_BISON])};
    for (size_t i = 0; i < lines.size(); i++) u.Text(lines[i], px, py + u.S(80) + i * u.S(40), u.S(26), Parch(0.85f), ALIGN_LEFT);
    if (activeBounty >= 0) u.Text("Hunting: " + bounties[activeBounty].name, px, py + u.S(80) + lines.size() * u.S(40) + u.S(10), u.S(26), Blood(), ALIGN_LEFT);
}

void Game::DrawSettings() {
    Ui& u = g_ui;
    Input& in = Inp();
    GfxSettings& s = g_renderer.settings;
    u.Rect(0, 0, u.w, u.h, RGBA(0.02f, 0.015f, 0.01f, state == GS_TITLE ? 0.75f : 0.85f));
    float x = u.w / 2 - u.S(420), y = u.h * 0.1f;
    u.Text("Settings", x, y, u.S(70), Gold(), ALIGN_LEFT, FONT_TITLE);
    static const char* presets[] = {"Low", "Medium", "High", "Ultra"};
    static const char* shadowN[] = {"Off", "Low", "High"};
    static const char* grassN[] = {"Off", "Low", "Medium", "High"};
    auto onoff = [](bool b) { return std::string(b ? "On" : "Off"); };
    struct Row { std::string label, value; };
    std::vector<Row> rows = {
        {"Graphics preset", presets[std::max(0, std::min(3, opts.quality))]},
        {"Render resolution", Format("%d%%", (int)roundf(s.renderScale * 100))},
        {"Shadows", shadowN[s.shadowQuality]},
        {"Shadow distance", Format("%.0f m", s.shadowDistance)},
        {"Grass and flowers", grassN[s.grassDensity]},
        {"Water reflections", onoff(s.reflections)},
        {"Light shafts", onoff(s.godRays)},
        {"Bloom", onoff(s.bloom)},
        {"Anti-aliasing (TAA)", onoff(s.fxaa)},
        {"V-Sync", onoff(s.vsync)},
        {"Field of view", Format("%.0f", s.fovDeg)},
        {"Draw distance", Format("%.0f m", s.treeDistance)},
        {"Mouse sensitivity", Format("%.2f", opts.mouseSens)},
        {"Invert look", onoff(opts.invertY)},
        {"Master volume", Format("%d%%", (int)roundf(g_audio.master * 100))},
        {"Music volume", Format("%d%%", (int)roundf(g_audio.music * 100))},
        {"Effects volume", Format("%d%%", (int)roundf(g_audio.sfx * 100))},
        {"Fullscreen (Alt+Enter)", onoff(g_platform.fullscreen)},
        {"Back", ""},
    };
    int n = (int)rows.size();
    int dir = 0;
    if (in.Pressed('W') || in.Pressed(VK_UP) || in.PadPressed(PAD_UP)) { settingsSel = (settingsSel + n - 1) % n; g_audio.Play(SFX_UI_MOVE, 0.4f); }
    if (in.Pressed('S') || in.Pressed(VK_DOWN) || in.PadPressed(PAD_DOWN)) { settingsSel = (settingsSel + 1) % n; g_audio.Play(SFX_UI_MOVE, 0.4f); }
    if (in.Pressed('A') || in.Pressed(VK_LEFT) || in.PadPressed(PAD_LEFT)) dir = -1;
    if (in.Pressed('D') || in.Pressed(VK_RIGHT) || in.PadPressed(PAD_RIGHT)) dir = 1;
    bool activate = in.Pressed(VK_RETURN) || in.Pressed(VK_SPACE) || in.PadPressed(PAD_A);
    float rowH = u.S(40), ry = y + u.S(110);
    for (int i = 0; i < n; i++) {
        float yy = ry + i * rowH;
        bool hover = in.mouseX > x && in.mouseX < x + u.S(840) && in.mouseY > yy && in.mouseY < yy + rowH;
        if (hover && in.mouseMovedThisFrame) settingsSel = i;
        if (hover && in.MousePressed(0)) { settingsSel = i; dir = in.mouseX > x + u.S(600) ? 1 : (in.mouseX > x + u.S(420) ? -1 : 1); if (i == n - 1) activate = true; }
        bool sel = settingsSel == i;
        if (sel) u.Rect(x - u.S(14), yy, u.S(870), rowH - u.S(4), RGBA(1, 0.85f, 0.5f, 0.08f));
        u.Text(rows[i].label, x, yy + u.S(4), u.S(26), sel ? Gold() : Parch(0.85f), ALIGN_LEFT);
        if (!rows[i].value.empty()) {
            u.Text(rows[i].value, x + u.S(700), yy + u.S(4), u.S(26), Parch(), ALIGN_CENTER);
            if (sel) { u.Text("<", x + u.S(560), yy + u.S(4), u.S(26), Gold(0.8f), ALIGN_CENTER); u.Text(">", x + u.S(840), yy + u.S(4), u.S(26), Gold(0.8f), ALIGN_CENTER); }
        }
    }
    if (activate && settingsSel == n - 1) { screen = settingsReturn; SaveSettings(); g_audio.Play(SFX_UI_CLICK); return; }
    if (activate && dir == 0) dir = 1;
    if (dir) {
        bool resize = false;
        auto toggle = [&](bool& b) { b = !b; };
        switch (settingsSel) {
        case 0: ApplyQuality((opts.quality + dir + 4) % 4); break;
        case 1: s.renderScale = Clamp(s.renderScale + dir * 0.05f, 0.5f, 1.0f); resize = true; break;
        case 2: s.shadowQuality = (s.shadowQuality + dir + 3) % 3; resize = true; break;
        case 3: s.shadowDistance = Clamp(s.shadowDistance + dir * 40, 120, 480); break;
        case 4: s.grassDensity = (s.grassDensity + dir + 4) % 4; break;
        case 5: toggle(s.reflections); break;
        case 6: toggle(s.godRays); break;
        case 7: toggle(s.bloom); break;
        case 8: toggle(s.fxaa); break;
        case 9: toggle(s.vsync); break;
        case 10: s.fovDeg = Clamp(s.fovDeg + dir * 2, 45, 90); break;
        case 11: s.treeDistance = Clamp(s.treeDistance + dir * 200, 600, 2600); break;
        case 12: opts.mouseSens = Clamp(opts.mouseSens + dir * 0.1f, 0.2f, 3.0f); break;
        case 13: toggle(opts.invertY); break;
        case 14: g_audio.master = Clamp(g_audio.master + dir * 0.1f, 0, 1); break;
        case 15: g_audio.music = Clamp(g_audio.music + dir * 0.1f, 0, 1); break;
        case 16: g_audio.sfx = Clamp(g_audio.sfx + dir * 0.1f, 0, 1); break;
        case 17: g_platform.SetFullscreen(!g_platform.fullscreen); break;
        default: break;
        }
        if (resize) g_renderer.OnResize();
        g_audio.Play(SFX_UI_MOVE, 0.5f);
    }
    u.Text("Esc to go back  |  Left / Right to change", u.w / 2, u.h - u.S(60), u.S(22), Parch(0.5f), ALIGN_CENTER);
}

void Game::DrawControls() {
    Ui& u = g_ui;
    Input& in = Inp();
    u.Rect(0, 0, u.w, u.h, RGBA(0.02f, 0.015f, 0.01f, 0.85f));
    float x = u.w / 2 - u.S(560), y = u.h * 0.1f;
    u.Text("Controls", x, y, u.S(70), Gold(), ALIGN_LEFT, FONT_TITLE);
    struct K { const char* key; const char* what; };
    static const K left[] = {{"W A S D", "Move / steer horse"}, {"Mouse", "Look"}, {"Shift", "Sprint / spur horse (tap to gallop)"}, {"Space", "Jump"},
                             {"C", "Crouch (sneak)"}, {"E", "Interact, mount, dismount"}, {"H", "Whistle for your horse"}, {"V", "Cinematic ride to waypoint"},
                             {"T", "Drink health tonic"}, {"G", "Greet, chat, defuse"}, {"X", "Antagonize"}, {"M", "Map"}, {"Esc", "Pause"}};
    static const K right[] = {{"Q  or right mouse", "Aim (tap Q to lock)"}, {"Left mouse", "Shoot"}, {"R", "Reload"}, {"1 / 2  or wheel", "Revolver / rifle"},
                              {"F (while aiming)", "Steady Hand (slow time)"}, {"Z (aiming at someone)", "Hold up / rob"}, {"B", "Brush or pat your horse"}, {"P", "Photo mode"}, {"F5", "Quick save"}, {"F12", "Screenshot"},
                              {"Alt + Enter", "Fullscreen"}, {"Gamepad", "Fully supported (XInput)"}};
    for (size_t i = 0; i < sizeof left / sizeof left[0]; i++) {
        float yy = y + u.S(120) + i * u.S(46);
        u.Text(left[i].key, x, yy, u.S(26), Gold(), ALIGN_LEFT);
        u.Text(left[i].what, x + u.S(150), yy, u.S(26), Parch(0.9f), ALIGN_LEFT);
    }
    for (size_t i = 0; i < sizeof right / sizeof right[0]; i++) {
        float yy = y + u.S(120) + i * u.S(46);
        u.Text(right[i].key, x + u.S(600), yy, u.S(26), Gold(), ALIGN_LEFT);
        u.Text(right[i].what, x + u.S(830), yy, u.S(26), Parch(0.9f), ALIGN_LEFT);
    }
    u.Text("Esc to go back", u.w / 2, u.h - u.S(60), u.S(22), Parch(0.5f), ALIGN_CENTER);
    if (in.Pressed(VK_RETURN) || in.MousePressed(0) || in.PadPressed(PAD_A | PAD_B)) { screen = settingsReturn; g_audio.Play(SFX_UI_MOVE); }
}

// ------------------------------------------------------------------ shops
void Game::DrawShop() {
    Ui& u = g_ui;
    shopMsgT = std::max(0.0f, shopMsgT - 1 / 60.0f);
    u.Rect(0, 0, u.w, u.h, RGBA(0, 0, 0, 0.35f));
    float x = u.S(110), y = u.h * 0.14f, w = u.S(820);
    u.Panel(x - u.S(20), y - u.S(20), w + u.S(40), u.h * 0.72f + u.S(40), 0.78f);
    u.Text(shopTitle, x, y, u.S(54), Gold(), ALIGN_LEFT, FONT_TITLE);
    u.Text(shopSub, x, y + u.S(66), u.S(24), Parch(0.7f), ALIGN_LEFT);
    u.Text(Format("$%d", pl.money), x + w, y + u.S(6), u.S(40), Parch(), ALIGN_RIGHT);
    std::vector<std::string> labels; std::vector<bool> en;
    for (auto& it : shopItems) { labels.push_back(it.label); en.push_back(it.enabled); }
    float ly = y + u.S(130), sp = u.S(48);
    for (size_t i = 0; i < shopItems.size(); i++) {
        const MenuItem& it = shopItems[i];
        if (it.price == 0) continue;
        std::string p = it.price > 0 ? Format("$%d", it.price) : Format("+$%d", -it.price);
        u.Text(p, x + w, ly + i * sp, u.S(28), it.enabled ? (it.price < 0 ? Gold() : Parch()) : Parch(0.35f), ALIGN_RIGHT);
    }
    int c = MenuList(labels, menuSel, x + u.S(26), ly, u.S(28), sp, ALIGN_LEFT, &en);
    if (menuSel >= 0 && menuSel < (int)shopItems.size() && !shopItems[menuSel].detail.empty())
        u.TextWrapped(shopItems[menuSel].detail, x, ly + shopItems.size() * sp + u.S(30), w, u.S(24), Parch(0.75f), 1.3f);
    if (shopMsgT > 0 && !shopMessage.empty()) u.Text(shopMessage, x, y + u.h * 0.72f - u.S(30), u.S(26), Gold(Saturate(shopMsgT)), ALIGN_LEFT);
    if (c >= 0) ShopBuy(shopItems[c].id);
}

// ------------------------------------------------------------------ photo mode
void Game::DrawPhotoHud() {
    Ui& u = g_ui;
    if (hideUiThisFrame) return;
    static const char* filters[] = {"Natural", "Golden", "Old West", "Black & White", "Vivid"};
    float y = u.h - u.S(52);
    u.Gradient(0, y - u.S(20), u.w, u.S(80), RGBA(0, 0, 0, 0.0f));
    u.Rect(0, y - u.S(14), u.w, u.S(66), RGBA(0, 0, 0, 0.45f));
    std::string line = Format("WASD Move   Q/E Down/Up   Shift Fast   Wheel Zoom (%.0f)   [ ] Time (%s)   F Filter (%s)   L Letterbox   H Hide   Enter Take photo   Esc Exit",
                              photoFov, env.ClockString(), filters[photoFilter]);
    u.Text(line, u.w / 2, y, u.S(22), Parch(0.9f), ALIGN_CENTER);
    u.Text("PHOTO MODE", u.S(40), u.S(30), u.S(30), Gold(0.8f), ALIGN_LEFT, FONT_BODY);
    // rule of thirds guides
    for (int i = 1; i < 3; i++) {
        u.Rect(u.w * i / 3, 0, 1, u.h, RGBA(1, 1, 1, 0.08f));
        u.Rect(0, u.h * i / 3, u.w, 1, RGBA(1, 1, 1, 0.08f));
    }
}
