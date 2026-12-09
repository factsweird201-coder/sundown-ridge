// Minimal stand-ins for the Win32 types and helpers the shared game code uses,
// so the same sources build for the browser (Emscripten / WebAssembly).
#pragma once
#include <cstdint>
#include <cstring>
#include <cstdlib>
#include <cstdio>
#include <strings.h>
#include <sys/stat.h>
#include <time.h>

typedef uint32_t UINT; typedef int32_t LONG; typedef uint32_t DWORD; typedef int BOOL; typedef long HRESULT;
typedef uint64_t UINT64; typedef uint8_t BYTE; typedef size_t SIZE_T; typedef void* HANDLE; typedef void* HWND; typedef void* HMODULE;
typedef uint16_t WORD; typedef int64_t LONGLONG; typedef int32_t INT;
#define WINAPI
#define FALSE 0
#define TRUE 1
#define S_OK 0
#define E_FAIL ((HRESULT)0x80004005L)
#define SUCCEEDED(hr) (((HRESULT)(hr)) >= 0)
#define FAILED(hr) (((HRESULT)(hr)) < 0)
#define LOWORD(l) ((WORD)(((uintptr_t)(l)) & 0xffff))
#define HIWORD(l) ((WORD)((((uintptr_t)(l)) >> 16) & 0xffff))
struct RECT { LONG left, top, right, bottom; };
struct POINT { LONG x, y; };
struct SYSTEMTIME { WORD wYear, wMonth, wDayOfWeek, wDay, wHour, wMinute, wSecond, wMilliseconds; };
struct IUnknown { virtual ~IUnknown() {} virtual void Release() { delete this; } };

// virtual-key codes (identical to the browser's KeyboardEvent.keyCode values)
enum {
    VK_LBUTTON = 1, VK_BACK = 8, VK_TAB = 9, VK_RETURN = 13, VK_SHIFT = 16, VK_CONTROL = 17, VK_MENU = 18, VK_ESCAPE = 27, VK_SPACE = 32,
    VK_LEFT = 37, VK_UP = 38, VK_RIGHT = 39, VK_DOWN = 40, VK_DELETE = 46,
    VK_F1 = 112, VK_F2, VK_F3, VK_F4, VK_F5, VK_F6, VK_F7, VK_F8, VK_F9, VK_F10, VK_F11, VK_F12,
    VK_LSHIFT = 160, VK_RSHIFT = 161, VK_OEM_PLUS = 187, VK_OEM_MINUS = 189, VK_OEM_4 = 219, VK_OEM_6 = 221,
};

inline DWORD GetTickCount() { timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (DWORD)(t.tv_sec * 1000 + t.tv_nsec / 1000000); }
inline void Sleep(DWORD) {}
inline int _stricmp(const char* a, const char* b) { return strcasecmp(a, b); }
inline void OutputDebugStringA(const char* s) { fputs(s, stdout); }
inline BOOL CreateDirectoryA(const char* p, void*) { return mkdir(p, 0755) == 0; }
inline void GetLocalTime(SYSTEMTIME* st) {
    time_t t = time(nullptr); tm* l = localtime(&t);
    st->wYear = l->tm_year + 1900; st->wMonth = l->tm_mon + 1; st->wDay = l->tm_mday; st->wHour = l->tm_hour; st->wMinute = l->tm_min; st->wSecond = l->tm_sec;
}
