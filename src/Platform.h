// Window, timing and input (keyboard, mouse, XInput gamepad).
#pragma once
#include "Common.h"

enum PadButton : u32 {
    PAD_UP = 0x0001, PAD_DOWN = 0x0002, PAD_LEFT = 0x0004, PAD_RIGHT = 0x0008,
    PAD_START = 0x0010, PAD_BACK = 0x0020, PAD_LS = 0x0040, PAD_RS = 0x0080,
    PAD_LB = 0x0100, PAD_RB = 0x0200, PAD_A = 0x1000, PAD_B = 0x2000, PAD_X = 0x4000, PAD_Y = 0x8000,
    PAD_LT = 0x10000, PAD_RT = 0x20000,  // synthesized from triggers
};

struct Input {
    bool key[256] = {}, keyPrev[256] = {};
    bool mouse[3] = {}, mousePrev[3] = {};
    float mouseDX = 0, mouseDY = 0, wheel = 0;
    int mouseX = 0, mouseY = 0;          // client coordinates
    bool mouseMovedThisFrame = false;
    // gamepad
    bool padConnected = false;
    u32 pad = 0, padPrev = 0;
    Vec2 padL, padR;
    float padLT = 0, padRT = 0;
    bool usingPad = false;                // last input came from the pad
    std::string typed;                    // characters typed this frame

    bool Down(int vk) const { return key[vk & 255]; }
    bool Pressed(int vk) const { return key[vk & 255] && !keyPrev[vk & 255]; }
    bool MouseDown(int b) const { return mouse[b]; }
    bool MousePressed(int b) const { return mouse[b] && !mousePrev[b]; }
    bool PadDown(u32 b) const { return (pad & b) != 0; }
    bool PadPressed(u32 b) const { return (pad & b) && !(padPrev & b); }
};

struct Platform {
    HWND hwnd = nullptr;
    u32 width = 1280, height = 720;
    bool resized = false, quit = false, focused = true, minimized = false;
    bool fullscreen = false;
    bool mouseCaptured = false;
    Input in;

    bool Init(const char* title, u32 w, u32 h);
    void Pump();                        // process messages + poll pad; call once per frame
    void EndFrame();                    // roll input state
    void SetFullscreen(bool fs);
    void CaptureMouse(bool capture);
    double Now() const;                 // seconds
    void Rumble(float lo, float hi, float seconds);

    // internal
    RECT windowedRect{};
    LONG windowedStyle = 0;
    bool rawSeen = false;
    int escSynth = 0;
    i64 qpcFreq = 0, qpcStart = 0;
    float rumbleTime = 0;
#ifndef __EMSCRIPTEN__
    LRESULT HandleMessage(UINT msg, WPARAM wp, LPARAM lp);
#endif
};
extern Platform g_platform;
