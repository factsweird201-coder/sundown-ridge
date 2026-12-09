#include "Platform.h"
#include <xinput.h>

Platform g_platform;

typedef DWORD(WINAPI* PFN_XInputGetState)(DWORD, XINPUT_STATE*);
typedef DWORD(WINAPI* PFN_XInputSetState)(DWORD, XINPUT_VIBRATION*);
static PFN_XInputGetState s_xGet;
static PFN_XInputSetState s_xSet;

static LRESULT CALLBACK WndProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (g_platform.hwnd == h || g_platform.hwnd == nullptr) {
        if (m == WM_NCCREATE) g_platform.hwnd = h;
        return g_platform.HandleMessage(m, w, l);
    }
    return DefWindowProcA(h, m, w, l);
}

bool Platform::Init(const char* title, u32 w, u32 h) {
    LARGE_INTEGER f, c;
    QueryPerformanceFrequency(&f); QueryPerformanceCounter(&c);
    qpcFreq = f.QuadPart; qpcStart = c.QuadPart;

    SetProcessDPIAware();
    HINSTANCE inst = GetModuleHandleA(nullptr);
    WNDCLASSEXA wc{};
    wc.cbSize = sizeof wc;
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = WndProc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.hIcon = LoadIcon(inst, MAKEINTRESOURCE(1));
    wc.hbrBackground = (HBRUSH)GetStockObject(BLACK_BRUSH);
    wc.lpszClassName = "SundownRidgeWindow";
    RegisterClassExA(&wc);

    // Fit the window to ~80% of the work area if the requested size is too big.
    RECT work; SystemParametersInfoA(SPI_GETWORKAREA, 0, &work, 0);
    int ww = work.right - work.left, wh = work.bottom - work.top;
    if ((int)w > ww * 9 / 10) { float s = ww * 0.85f / w; w = (u32)(w * s); h = (u32)(h * s); }
    if ((int)h > wh * 9 / 10) { float s = wh * 0.85f / h; w = (u32)(w * s); h = (u32)(h * s); }
    DWORD style = WS_OVERLAPPEDWINDOW;
    RECT r{0, 0, (LONG)w, (LONG)h};
    AdjustWindowRect(&r, style, FALSE);
    int x = work.left + (ww - (r.right - r.left)) / 2, y = work.top + (wh - (r.bottom - r.top)) / 2;
    hwnd = CreateWindowExA(0, wc.lpszClassName, title, style, x, y, r.right - r.left, r.bottom - r.top, nullptr, nullptr, inst, nullptr);
    if (!hwnd) return false;
    ShowWindow(hwnd, SW_SHOW);
    UpdateWindow(hwnd);
    RECT cr; GetClientRect(hwnd, &cr);
    width = std::max<LONG>(cr.right, 1); height = std::max<LONG>(cr.bottom, 1);

    RAWINPUTDEVICE rid{};
    rid.usUsagePage = 0x01; rid.usUsage = 0x02; rid.hwndTarget = hwnd;  // mouse
    RegisterRawInputDevices(&rid, 1, sizeof rid);

    const char* xdlls[] = {"xinput1_4.dll", "xinput1_3.dll", "xinput9_1_0.dll"};
    for (auto d : xdlls) {
        if (HMODULE m = LoadLibraryA(d)) {
            s_xGet = (PFN_XInputGetState)GetProcAddress(m, "XInputGetState");
            s_xSet = (PFN_XInputSetState)GetProcAddress(m, "XInputSetState");
            if (s_xGet) { LOG("XInput: %s", d); break; }
        }
    }
    return true;
}

double Platform::Now() const {
    LARGE_INTEGER c; QueryPerformanceCounter(&c);
    return double(c.QuadPart - qpcStart) / double(qpcFreq);
}

LRESULT Platform::HandleMessage(UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_CLOSE: quit = true; return 0;
    case WM_DESTROY: quit = true; return 0;
    case WM_SIZE: {
        minimized = (wp == SIZE_MINIMIZED);
        u32 w = LOWORD(lp), h = HIWORD(lp);
        if (!minimized && w > 0 && h > 0 && (w != width || h != height)) { width = w; height = h; resized = true; }
        if (mouseCaptured) CaptureMouse(true);  // re-clip
        return 0;
    }
    case WM_ACTIVATEAPP:
        focused = wp != 0;
        if (!focused) {
            memset(in.key, 0, sizeof in.key);
            memset(in.mouse, 0, sizeof in.mouse);
            if (mouseCaptured) { ClipCursor(nullptr); while (ShowCursor(TRUE) < 0) {} }
        } else if (mouseCaptured) { mouseCaptured = false; CaptureMouse(true); }
        return 0;
    case WM_SYSKEYDOWN:
        if (wp == VK_RETURN && (lp & (1 << 29))) { SetFullscreen(!fullscreen); return 0; }
        if (wp == VK_F4 && (lp & (1 << 29))) { quit = true; return 0; }
        // fallthrough
    case WM_KEYDOWN:
        if (wp < 256) in.key[wp] = true;
        if (wp == VK_SHIFT) { in.key[VK_LSHIFT] = (GetKeyState(VK_LSHIFT) & 0x8000) != 0; in.key[VK_RSHIFT] = (GetKeyState(VK_RSHIFT) & 0x8000) != 0; }
        in.usingPad = false;
        return 0;
    case WM_SYSKEYUP:
    case WM_KEYUP:
        if (wp < 256) in.key[wp] = false;
        if (wp == VK_SHIFT) { in.key[VK_LSHIFT] = false; in.key[VK_RSHIFT] = false; }
        return 0;
    case WM_CHAR:
        if (wp >= 32 && wp < 127) in.typed.push_back((char)wp);
        return 0;
    case WM_SYSCHAR: return 0;  // no menu beep on Alt+Enter
    case WM_LBUTTONDOWN: in.mouse[0] = true; in.usingPad = false; SetCapture(hwnd); return 0;
    case WM_LBUTTONUP: in.mouse[0] = false; ReleaseCapture(); return 0;
    case WM_RBUTTONDOWN: in.mouse[1] = true; in.usingPad = false; return 0;
    case WM_RBUTTONUP: in.mouse[1] = false; return 0;
    case WM_MBUTTONDOWN: in.mouse[2] = true; return 0;
    case WM_MBUTTONUP: in.mouse[2] = false; return 0;
    case WM_MOUSEWHEEL: in.wheel += (short)HIWORD(wp) / 120.0f; return 0;
    case WM_MOUSEMOVE: {
        int x = (short)LOWORD(lp), y = (short)HIWORD(lp);
        if (x != in.mouseX || y != in.mouseY) { in.mouseMovedThisFrame = true; if (!mouseCaptured) in.usingPad = false; }
        in.mouseX = x; in.mouseY = y;
        return 0;
    }
    case WM_INPUT: {
        RAWINPUT ri; UINT sz = sizeof ri;
        if (GetRawInputData((HRAWINPUT)lp, RID_INPUT, &ri, &sz, sizeof(RAWINPUTHEADER)) != (UINT)-1 && ri.header.dwType == RIM_TYPEMOUSE) {
            if (!(ri.data.mouse.usFlags & MOUSE_MOVE_ABSOLUTE) && (ri.data.mouse.lLastX || ri.data.mouse.lLastY)) {
                rawSeen = true;
                if (mouseCaptured && focused) { in.mouseDX += ri.data.mouse.lLastX; in.mouseDY += ri.data.mouse.lLastY; in.usingPad = false; }
            }
        }
        break;
    }
    case WM_SETCURSOR:
        if (LOWORD(lp) == HTCLIENT && mouseCaptured) { SetCursor(nullptr); return TRUE; }
        break;
    }
    return DefWindowProcA(hwnd, msg, wp, lp);
}

void Platform::Pump() {
    MSG m;
    while (PeekMessageA(&m, nullptr, 0, 0, PM_REMOVE)) {
        if (m.message == WM_QUIT) quit = true;
        TranslateMessage(&m);
        DispatchMessageA(&m);
    }
    // Fallback mouse-look for systems without raw input: warp the cursor to the center.
    if (mouseCaptured && focused) {
        RECT cr; GetClientRect(hwnd, &cr);
        POINT c{cr.right / 2, cr.bottom / 2}; ClientToScreen(hwnd, &c);
        POINT p; GetCursorPos(&p);
        if (!rawSeen) { in.mouseDX += p.x - c.x; in.mouseDY += p.y - c.y; }
        if (p.x != c.x || p.y != c.y) SetCursorPos(c.x, c.y);
    }
    // Gamepad
    in.padPrev = in.pad;
    in.pad = 0; in.padL = {}; in.padR = {}; in.padLT = in.padRT = 0;
    in.padConnected = false;
    if (s_xGet) {
        XINPUT_STATE st{};
        if (s_xGet(0, &st) == ERROR_SUCCESS) {
            in.padConnected = true;
            auto stick = [](SHORT x, SHORT y, float dead) {
                Vec2 v(x / 32767.0f, y / 32767.0f);
                float l = Length(v);
                if (l < dead) return Vec2(0, 0);
                float n = std::min(1.0f, (l - dead) / (1 - dead));
                return v * (n / l);
            };
            in.pad = st.Gamepad.wButtons;
            in.padL = stick(st.Gamepad.sThumbLX, st.Gamepad.sThumbLY, 0.24f);
            in.padR = stick(st.Gamepad.sThumbRX, st.Gamepad.sThumbRY, 0.20f);
            in.padLT = st.Gamepad.bLeftTrigger / 255.0f;
            in.padRT = st.Gamepad.bRightTrigger / 255.0f;
            if (in.padLT > 0.35f) in.pad |= PAD_LT;
            if (in.padRT > 0.35f) in.pad |= PAD_RT;
            if (in.pad || Length(in.padL) > 0 || Length(in.padR) > 0) in.usingPad = true;
        }
    }
}

void Platform::Rumble(float lo, float hi, float seconds) {
    if (!s_xSet || !in.padConnected) return;
    XINPUT_VIBRATION v{(WORD)(Saturate(lo) * 65535), (WORD)(Saturate(hi) * 65535)};
    s_xSet(0, &v);
    rumbleTime = std::max(rumbleTime, seconds);
}

void Platform::EndFrame() {
    memcpy(in.keyPrev, in.key, sizeof in.key);
    memcpy(in.mousePrev, in.mouse, sizeof in.mouse);
    in.mouseDX = in.mouseDY = in.wheel = 0;
    in.mouseMovedThisFrame = false;
    in.typed.clear();
    if (rumbleTime > 0) {
        rumbleTime -= 1.0f / 60.0f;
        if (rumbleTime <= 0 && s_xSet) { XINPUT_VIBRATION v{0, 0}; s_xSet(0, &v); }
    }
}

void Platform::SetFullscreen(bool fs) {
    if (fs == fullscreen) return;
    fullscreen = fs;
    if (fs) {
        GetWindowRect(hwnd, &windowedRect);
        windowedStyle = GetWindowLongA(hwnd, GWL_STYLE);
        MONITORINFO mi{sizeof mi};
        GetMonitorInfoA(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &mi);
        SetWindowLongA(hwnd, GWL_STYLE, WS_POPUP | WS_VISIBLE);
        SetWindowPos(hwnd, HWND_TOP, mi.rcMonitor.left, mi.rcMonitor.top, mi.rcMonitor.right - mi.rcMonitor.left,
                     mi.rcMonitor.bottom - mi.rcMonitor.top, SWP_FRAMECHANGED | SWP_SHOWWINDOW);
    } else {
        SetWindowLongA(hwnd, GWL_STYLE, windowedStyle ? windowedStyle : WS_OVERLAPPEDWINDOW | WS_VISIBLE);
        SetWindowPos(hwnd, HWND_NOTOPMOST, windowedRect.left, windowedRect.top, windowedRect.right - windowedRect.left,
                     windowedRect.bottom - windowedRect.top, SWP_FRAMECHANGED | SWP_SHOWWINDOW);
    }
}

void Platform::CaptureMouse(bool capture) {
    if (capture) {
        RECT cr; GetClientRect(hwnd, &cr);
        POINT tl{0, 0}, br{cr.right, cr.bottom};
        ClientToScreen(hwnd, &tl); ClientToScreen(hwnd, &br);
        RECT clip{tl.x, tl.y, br.x, br.y};
        if (focused) {
            ClipCursor(&clip);
            if (!mouseCaptured) { while (ShowCursor(FALSE) >= 0) {} }
            SetCursorPos((tl.x + br.x) / 2, (tl.y + br.y) / 2);
        }
    } else if (mouseCaptured) {
        ClipCursor(nullptr);
        while (ShowCursor(TRUE) < 0) {}
    }
    mouseCaptured = capture;
    in.mouseDX = in.mouseDY = 0;
}
