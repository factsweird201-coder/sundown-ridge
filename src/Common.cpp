#include "Common.h"
#include <cstdarg>
#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#endif

Rng g_rng(0x5D0A1D6Eull);
static FILE* s_log = nullptr;

void LogInit(const char* path) { s_log = fopen(path, "w"); }

void LogWrite(const char* fmt, ...) {
    char buf[2048];
    va_list ap; va_start(ap, fmt); vsnprintf(buf, sizeof buf, fmt, ap); va_end(ap);
    if (s_log) { fputs(buf, s_log); fputc('\n', s_log); fflush(s_log); }
    OutputDebugStringA(buf); OutputDebugStringA("\n");
}

void Fatal(const char* fmt, ...) {
    char buf[2048];
    va_list ap; va_start(ap, fmt); vsnprintf(buf, sizeof buf, fmt, ap); va_end(ap);
    LogWrite("FATAL: %s", buf);
#ifdef __EMSCRIPTEN__
    EM_ASM({ if (Module.onFatal) Module.onFatal(UTF8ToString($0)); }, buf);
    emscripten_force_exit(1);
    abort();
#else
    ClipCursor(nullptr);
    ShowCursor(TRUE);
    MessageBoxA(nullptr, buf, "Sundown Ridge - fatal error", MB_OK | MB_ICONERROR);
    ExitProcess(1);
#endif
}

std::string Format(const char* fmt, ...) {
    char buf[1024];
    va_list ap; va_start(ap, fmt); vsnprintf(buf, sizeof buf, fmt, ap); va_end(ap);
    return buf;
}

// ---------------------------------------------------------------- noise
float Hash2(int x, int y, u32 seed) {
    u32 h = (u32)x * 374761393u + (u32)y * 668265263u + seed * 2246822519u;
    h = (h ^ (h >> 13)) * 1274126177u;
    h ^= h >> 16;
    return (h & 0xFFFFFF) / 16777215.0f;
}

float ValueNoise2(float x, float y, u32 seed) {
    int xi = (int)floorf(x), yi = (int)floorf(y);
    float fx = x - xi, fy = y - yi;
    float u = fx * fx * fx * (fx * (fx * 6 - 15) + 10);
    float v = fy * fy * fy * (fy * (fy * 6 - 15) + 10);
    float a = Hash2(xi, yi, seed), b = Hash2(xi + 1, yi, seed);
    float c = Hash2(xi, yi + 1, seed), d = Hash2(xi + 1, yi + 1, seed);
    return Lerp(Lerp(a, b, u), Lerp(c, d, u), v) * 2 - 1;  // [-1,1]
}

float Fbm2(float x, float y, int octaves, u32 seed, float lacunarity, float gain) {
    float sum = 0, amp = 0.5f, freq = 1, norm = 0;
    for (int i = 0; i < octaves; i++) {
        sum += ValueNoise2(x * freq, y * freq, seed + i * 1013) * amp;
        norm += amp; amp *= gain; freq *= lacunarity;
    }
    return sum / norm;
}

float Ridged2(float x, float y, int octaves, u32 seed) {
    float sum = 0, amp = 0.5f, freq = 1, norm = 0;
    for (int i = 0; i < octaves; i++) {
        float n = 1 - fabsf(ValueNoise2(x * freq, y * freq, seed + i * 7919));
        sum += n * n * amp; norm += amp; amp *= 0.5f; freq *= 2.03f;
    }
    return sum / norm;
}
