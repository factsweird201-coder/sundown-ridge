// Browser platform layer: canvas sizing, keyboard/mouse (pointer lock), gamepad, timing.
#ifdef __EMSCRIPTEN__
#include "../Platform.h"
#include <emscripten.h>
#include <emscripten/html5.h>

Platform g_platform;
static const char* kCanvas = "#canvas";
static double s_lastEsc = 0;
// presses shorter than a frame must still be seen by one frame: releases wait until EndFrame
static bool s_keyFresh[256], s_keyRelease[256], s_mouseFresh[3], s_mouseRelease[3];

static void ResizeCanvas(Platform& p) {
    double cw = 0, ch = 0;
    emscripten_get_element_css_size(kCanvas, &cw, &ch);
    double dpr = std::min(emscripten_get_device_pixel_ratio(), 2.0);
    double w = std::max(1.0, cw * dpr), h = std::max(1.0, ch * dpr);
    // keep the pixel count reasonable on high-DPI laptop screens
    double maxPx = 1600.0 * 1000.0;
    if (w * h > maxPx) { double s = sqrt(maxPx / (w * h)); w *= s; h *= s; }
    u32 W = (u32)w, H = (u32)h;
    if (W != p.width || H != p.height) {
        p.width = W; p.height = H; p.resized = true;
        emscripten_set_canvas_element_size(kCanvas, (int)W, (int)H);
    }
}

static bool KeyUsedByGame(int k) {
    return k == VK_SPACE || k == VK_TAB || k == VK_BACK || (k >= VK_LEFT && k <= VK_DOWN) || k == VK_F5 || k == VK_F12;
}

static EM_BOOL OnKey(int type, const EmscriptenKeyboardEvent* e, void*) {
    Input& in = g_platform.in;
    int k = (int)e->keyCode;
    bool down = type == EMSCRIPTEN_EVENT_KEYDOWN;
    if (k > 0 && k < 256) {
        if (down) { if (!in.key[k]) s_keyFresh[k] = true; in.key[k] = true; s_keyRelease[k] = false; }
        else if (s_keyFresh[k]) s_keyRelease[k] = true;
        else in.key[k] = false;
    }
    if (k == VK_SHIFT) {
        if (!down) { in.key[VK_LSHIFT] = in.key[VK_RSHIFT] = false; }
        else in.key[e->location == DOM_KEY_LOCATION_RIGHT ? VK_RSHIFT : VK_LSHIFT] = true;
    }
    if (down && k == VK_ESCAPE) s_lastEsc = emscripten_get_now();
    if (down) {
        in.usingPad = false;
        if (!e->ctrlKey && !e->metaKey && strlen(e->key) == 1 && (unsigned char)e->key[0] >= 32 && (unsigned char)e->key[0] < 127) in.typed.push_back(e->key[0]);
    }
    if (e->ctrlKey || e->metaKey) return EM_FALSE;   // leave browser shortcuts alone
    return KeyUsedByGame(k) || (k >= 'A' && k <= 'Z') || k == VK_ESCAPE || k == VK_RETURN ? EM_TRUE : EM_FALSE;
}

static EM_BOOL OnMouse(int type, const EmscriptenMouseEvent* e, void*) {
    Platform& p = g_platform;
    Input& in = p.in;
    double cw = 1, ch = 1;
    emscripten_get_element_css_size(kCanvas, &cw, &ch);
    int x = (int)(e->targetX * p.width / std::max(1.0, cw)), y = (int)(e->targetY * p.height / std::max(1.0, ch));
    int b = e->button == 0 ? 0 : (e->button == 2 ? 1 : 2);
    EmscriptenPointerlockChangeEvent pl{};
    emscripten_get_pointerlock_status(&pl);
    if (!pl.isActive) {
        if (x != in.mouseX || y != in.mouseY) { in.mouseMovedThisFrame = true; in.usingPad = false; }
        in.mouseX = x; in.mouseY = y;
    }
    // the click that grabs the pointer only captures the mouse: it must not reach the game as a shot
    static bool swallow[3] = {false, false, false};
    if (type == EMSCRIPTEN_EVENT_MOUSEDOWN && p.mouseCaptured && !pl.isActive && !EM_ASM_INT({ return Module.lockFailed | 0; })) { swallow[b] = true; return EM_TRUE; }
    if (type == EMSCRIPTEN_EVENT_MOUSEUP && swallow[b]) { swallow[b] = false; return EM_TRUE; }
    switch (type) {
    case EMSCRIPTEN_EVENT_MOUSEDOWN: if (!in.mouse[b]) s_mouseFresh[b] = true; in.mouse[b] = true; s_mouseRelease[b] = false; in.usingPad = false; break;
    case EMSCRIPTEN_EVENT_MOUSEUP: if (s_mouseFresh[b]) s_mouseRelease[b] = true; else in.mouse[b] = false; break;
    case EMSCRIPTEN_EVENT_MOUSEMOVE:
        if (pl.isActive) { in.mouseDX += (float)e->movementX; in.mouseDY += (float)e->movementY; in.usingPad = false; }
        break;
    }
    return EM_TRUE;
}

static EM_BOOL OnWheel(int, const EmscriptenWheelEvent* e, void*) {
    double d = e->deltaY;
    if (e->deltaMode == DOM_DELTA_PIXEL) d /= 100.0; else if (e->deltaMode == DOM_DELTA_PAGE) d *= 3;
    g_platform.in.wheel -= (float)d;
    return EM_TRUE;
}

static EM_BOOL OnBlur(int, const EmscriptenFocusEvent*, void*) {
    Input& in = g_platform.in;
    memset(s_keyRelease, 0, sizeof s_keyRelease); memset(s_mouseRelease, 0, sizeof s_mouseRelease);
    memset(in.key, 0, sizeof in.key);
    memset(in.mouse, 0, sizeof in.mouse);
    return EM_FALSE;
}

static EM_BOOL OnPointerLock(int, const EmscriptenPointerlockChangeEvent* e, void*) {
    Platform& p = g_platform;
    // the browser drops pointer lock on Esc; treat that as the pause key if the game didn't see it
    if (!e->isActive && p.mouseCaptured && emscripten_get_now() - s_lastEsc > 250) {
        p.in.key[VK_ESCAPE] = true;
        p.escSynth = 2;
    }
    return EM_FALSE;
}

static EM_BOOL OnFullscreen(int, const EmscriptenFullscreenChangeEvent* e, void*) {
    g_platform.fullscreen = e->isFullscreen;
    return EM_FALSE;
}

bool Platform::Init(const char*, u32, u32) {
    ResizeCanvas(*this);
    resized = false;
    emscripten_set_keydown_callback(EMSCRIPTEN_EVENT_TARGET_WINDOW, nullptr, true, OnKey);
    emscripten_set_keyup_callback(EMSCRIPTEN_EVENT_TARGET_WINDOW, nullptr, true, OnKey);
    emscripten_set_mousedown_callback(kCanvas, nullptr, true, OnMouse);
    emscripten_set_mouseup_callback(EMSCRIPTEN_EVENT_TARGET_WINDOW, nullptr, true, OnMouse);
    emscripten_set_mousemove_callback(EMSCRIPTEN_EVENT_TARGET_WINDOW, nullptr, true, OnMouse);
    emscripten_set_wheel_callback(kCanvas, nullptr, true, OnWheel);
    emscripten_set_blur_callback(EMSCRIPTEN_EVENT_TARGET_WINDOW, nullptr, true, OnBlur);
    emscripten_set_pointerlockchange_callback(EMSCRIPTEN_EVENT_TARGET_DOCUMENT, nullptr, true, OnPointerLock);
    emscripten_set_fullscreenchange_callback(EMSCRIPTEN_EVENT_TARGET_DOCUMENT, nullptr, true, OnFullscreen);
    return true;
}

double Platform::Now() const { return emscripten_get_now() / 1000.0; }

void Platform::Pump() {
    ResizeCanvas(*this);
    focused = !EM_ASM_INT({ return document.hidden ? 1 : 0; });
    in.padPrev = in.pad;
    in.pad = 0; in.padL = {}; in.padR = {}; in.padLT = in.padRT = 0;
    in.padConnected = false;
    if (emscripten_sample_gamepad_data() == EMSCRIPTEN_RESULT_SUCCESS && emscripten_get_num_gamepads() > 0) {
        EmscriptenGamepadEvent g{};
        for (int i = 0; i < emscripten_get_num_gamepads(); i++)
            if (emscripten_get_gamepad_status(i, &g) == EMSCRIPTEN_RESULT_SUCCESS && g.connected) break;
        if (g.connected && g.numButtons >= 16 && g.numAxes >= 4) {
            in.padConnected = true;
            static const u32 map[16] = {PAD_A, PAD_B, PAD_X, PAD_Y, PAD_LB, PAD_RB, 0, 0, PAD_BACK, PAD_START, PAD_LS, PAD_RS, PAD_UP, PAD_DOWN, PAD_LEFT, PAD_RIGHT};
            for (int b = 0; b < 16; b++) if (g.digitalButton[b]) in.pad |= map[b];
            auto stick = [](double x, double y, float dead) {
                Vec2 v((float)x, (float)-y);
                float l = Length(v);
                if (l < dead) return Vec2(0, 0);
                float n = std::min(1.0f, (l - dead) / (1 - dead));
                return v * (n / l);
            };
            in.padL = stick(g.axis[0], g.axis[1], 0.24f);
            in.padR = stick(g.axis[2], g.axis[3], 0.20f);
            in.padLT = (float)g.analogButton[6]; in.padRT = (float)g.analogButton[7];
            if (in.padLT > 0.35f) in.pad |= PAD_LT;
            if (in.padRT > 0.35f) in.pad |= PAD_RT;
            if (in.pad || Length(in.padL) > 0 || Length(in.padR) > 0) in.usingPad = true;
        }
    }
}

void Platform::Rumble(float, float, float) {}

void Platform::EndFrame() {
    memcpy(in.keyPrev, in.key, sizeof in.key);
    memcpy(in.mousePrev, in.mouse, sizeof in.mouse);
    for (int k = 0; k < 256; k++) { if (s_keyRelease[k]) in.key[k] = false; s_keyFresh[k] = s_keyRelease[k] = false; }
    for (int b = 0; b < 3; b++) { if (s_mouseRelease[b]) in.mouse[b] = false; s_mouseFresh[b] = s_mouseRelease[b] = false; }
    in.mouseDX = in.mouseDY = in.wheel = 0;
    in.mouseMovedThisFrame = false;
    in.typed.clear();
    if (escSynth > 0 && --escSynth == 0) in.key[VK_ESCAPE] = false;   // release the synthesized Esc
}

void Platform::SetFullscreen(bool fs) {
    if (fs == fullscreen) return;
    if (fs) {
        EmscriptenFullscreenStrategy st{};
        st.scaleMode = EMSCRIPTEN_FULLSCREEN_SCALE_STRETCH;
        st.canvasResolutionScaleMode = EMSCRIPTEN_FULLSCREEN_CANVAS_SCALE_NONE;
        st.filteringMode = EMSCRIPTEN_FULLSCREEN_FILTERING_DEFAULT;
        emscripten_request_fullscreen_strategy("#game", true, &st);
    } else emscripten_exit_fullscreen();
}

void Platform::CaptureMouse(bool capture) {
    // the page grabs the pointer on the next click while Module.wantLock is set (web/platform.js)
    EM_ASM({ Module.setWantLock($0); }, capture ? 1 : 0);
    mouseCaptured = capture;
    in.mouseDX = in.mouseDY = 0;
}
#endif
