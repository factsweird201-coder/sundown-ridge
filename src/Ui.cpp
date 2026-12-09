#include "Ui.h"
#include "Renderer.h"

Ui g_ui;

#ifdef __EMSCRIPTEN__
// glyph atlas drawn by the browser's canvas text renderer (web/platform.js)
extern "C" void sr_font_atlas(u8* rgba, int aw, int ah, float* glyphs, float* lineHeights, float px0, float px1);
void Ui::Init() {
    const int AW = 1024, AH = 2048;
    std::vector<u32> px(AW * AH, 0);
    float g[2 * 96 * 9] = {}, lh[2] = {};
    sr_font_atlas((u8*)px.data(), AW, AH, g, lh, fontPx[0], fontPx[1]);
    for (int f = 0; f < 2; f++) {
        lineHeight[f] = lh[f];
        for (int c = 0; c < 96; c++) memcpy(&glyphs[f][c], &g[(f * 96 + c) * 9], sizeof(Glyph));
    }
    g_renderer.fontTex = g_gfx.CreateTexture2D(AW, AH, DXGI_FORMAT_R8G8B8A8_UNORM, px.data(), AW * 4, 4);
}
#else
void Ui::Init() {
    const int AW = 1024, AH = 2048;
    HDC dc = CreateCompatibleDC(nullptr);
    BITMAPINFO bi{};
    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth = AW; bi.bmiHeader.biHeight = -AH; bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32;
    void* bits = nullptr;
    HBITMAP bmp = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    SelectObject(dc, bmp);
    memset(bits, 0, AW * AH * 4);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, RGB(255, 255, 255));

    auto pickFont = [&](int px, int weight, const char* const* faces, int n, bool italic) {
        HFONT f = nullptr;
        for (int i = 0; i < n; i++) {
            f = CreateFontA(-px, 0, 0, 0, weight, italic, 0, 0, DEFAULT_CHARSET, OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY,
                            DEFAULT_PITCH, faces[i]);
            SelectObject(dc, f);
            char got[64] = {};
            GetTextFaceA(dc, sizeof got, got);
            if (_stricmp(got, faces[i]) == 0) { LOG("Font %dpx: %s", px, got); return f; }
            DeleteObject(f);
        }
        f = CreateFontA(-px, 0, 0, 0, weight, italic, 0, 0, DEFAULT_CHARSET, OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY,
                        VARIABLE_PITCH | FF_ROMAN, nullptr);
        LOG("Font %dpx: fallback serif", px);
        return f;
    };
    const char* bodyFaces[] = {"Georgia", "Palatino Linotype", "Book Antiqua", "Cambria", "Times New Roman", "Liberation Serif", "DejaVu Serif"};
    const char* titleFaces[] = {"Rockwell Extra Bold", "Rockwell", "Bookman Old Style", "Georgia", "Times New Roman", "Liberation Serif", "DejaVu Serif"};
    HFONT fonts[2] = {pickFont((int)fontPx[0], FW_SEMIBOLD, bodyFaces, 7, false), pickFont((int)fontPx[1], FW_BOLD, titleFaces, 7, false)};

    int x = 2, y = 2, rowH = 0;
    for (int f = 0; f < 2; f++) {
        SelectObject(dc, fonts[f]);
        TEXTMETRICA tm; GetTextMetricsA(dc, &tm);
        lineHeight[f] = (float)tm.tmHeight;
        if (f == 1) { x = 2; y += rowH + 4; rowH = 0; }
        for (int c = 32; c < 128; c++) {
            char ch = (char)c;
            SIZE sz; GetTextExtentPoint32A(dc, &ch, 1, &sz);
            ABC abc{};
            int pad = 4;
            int gw = sz.cx + pad * 2, gh = tm.tmHeight + 2;
            if (GetCharABCWidthsA(dc, c, c, &abc)) {
                int left = std::min(0, abc.abcA), right = std::max(0, -abc.abcC);
                gw = sz.cx + pad * 2 + (-left) + right;
            }
            if (x + gw >= AW) { x = 2; y += rowH + 4; rowH = 0; }
            if (y + gh >= AH) break;
            TextOutA(dc, x + pad - std::min(0, (int)abc.abcA), y, &ch, 1);
            Glyph& g = glyphs[f][c - 32];
            g.u0 = (float)x / AW; g.v0 = (float)y / AH; g.u1 = (float)(x + gw) / AW; g.v1 = (float)(y + gh) / AH;
            g.w = (float)gw; g.h = (float)gh; g.xoff = -(float)(pad - std::min(0, (int)abc.abcA)); g.yoff = 0; g.adv = (float)sz.cx;
            x += gw + 2;
            rowH = std::max(rowH, gh);
        }
    }
    GdiFlush();
    std::vector<u32> px(AW * AH);
    const u8* src = (const u8*)bits;
    for (int i = 0; i < AW * AH; i++) {
        u8 v = std::max(src[i * 4], std::max(src[i * 4 + 1], src[i * 4 + 2]));
        px[i] = v | (v << 8) | (v << 16) | (255u << 24);
    }
    g_renderer.fontTex = g_gfx.CreateTexture2D(AW, AH, DXGI_FORMAT_R8G8B8A8_UNORM, px.data(), AW * 4, 4);
    for (auto f : fonts) DeleteObject(f);
    DeleteObject(bmp); DeleteDC(dc);
}

#endif

void Ui::BeginFrame(float sw, float sh) { w = sw; h = sh; scale = sh / 1080.0f; }

float Ui::TextWidth(const std::string& s, float size, FontId f) const {
    float k = size / fontPx[f], wsum = 0;
    for (char c : s) { if (c < 32 || c > 127) continue; wsum += glyphs[f][c - 32].adv * k; }
    return wsum;
}

float Ui::Text(const std::string& s, float x, float y, float size, u32 color, Align a, FontId f, bool shadow) {
    float tw = TextWidth(s, size, f);
    if (a == ALIGN_CENTER) x -= tw * 0.5f; else if (a == ALIGN_RIGHT) x -= tw;
    float k = size / fontPx[f];
    if (shadow) {
        float off = std::max(1.0f, size * 0.06f);
        u32 sc = WithAlpha(0xFF000000, ((color >> 24) & 255) / 255.0f * 0.75f);
        float cx = x + off;
        for (char c : s) {
            if (c < 32 || c > 127) continue;
            const Glyph& g = glyphs[f][c - 32];
            g_renderer.UiQuad(cx + g.xoff * k, y + off, g.w * k, g.h * k, g.u0, g.v0, g.u1, g.v1, sc, 0);
            cx += g.adv * k;
        }
    }
    float cx = x;
    for (char c : s) {
        if (c < 32 || c > 127) continue;
        const Glyph& g = glyphs[f][c - 32];
        g_renderer.UiQuad(cx + g.xoff * k, y, g.w * k, g.h * k, g.u0, g.v0, g.u1, g.v1, color, 0);
        cx += g.adv * k;
    }
    return tw;
}

void Ui::TextWrapped(const std::string& s, float x, float y, float width, float size, u32 color, float lineGap, Align a) {
    std::string line, word;
    float lh = size * lineGap;
    auto flush = [&]() { float lx = a == ALIGN_CENTER ? x + width / 2 : x; Text(line, lx, y, size, color, a); y += lh; line.clear(); };
    for (size_t i = 0; i <= s.size(); i++) {
        char c = i < s.size() ? s[i] : ' ';
        if (c == ' ' || c == '\n') {
            std::string cand = line.empty() ? word : line + " " + word;
            if (TextWidth(cand, size) > width && !line.empty()) { flush(); line = word; }
            else line = cand;
            word.clear();
            if (c == '\n') flush();
        } else word.push_back(c);
    }
    if (!line.empty()) flush();
}

void Ui::Rect(float x, float y, float ww, float hh, u32 c) { g_renderer.UiQuad(x, y, ww, hh, 0, 0, 1, 1, c, 1); }
void Ui::Panel(float x, float y, float ww, float hh, float alpha) {
    float pad = S(14);
    g_renderer.UiQuad(x - pad, y - pad, ww + pad * 2, hh + pad * 2, -1, -1, 1, 1, RGBA(0.03f, 0.025f, 0.02f, alpha), 7);
}
void Ui::Circle(float cx, float cy, float r, u32 c) { g_renderer.UiQuad(cx - r, cy - r, r * 2, r * 2, -1, -1, 1, 1, c, 2); }
void Ui::Ring(float cx, float cy, float r, float t, u32 c) { g_renderer.UiQuad(cx - r, cy - r, r * 2, r * 2, -1, -1, 1, 1, c, 3 + Clamp(t, 0.02f, 0.98f)); }
void Ui::Arc(float cx, float cy, float r, float fill, u32 c) {
    if (fill <= 0.001f) return;
    g_renderer.UiQuad(cx - r, cy - r, r * 2, r * 2, -1, -1, 1, 1, c, 6 + Clamp(fill, 0.0f, 0.998f));
}
void Ui::Line(float x0, float y0, float x1, float y1, float ww, u32 c) {
    float dx = x1 - x0, dy = y1 - y0, len = sqrtf(dx * dx + dy * dy);
    if (len < 0.5f) return;
    g_renderer.UiQuadRotated((x0 + x1) * 0.5f, (y0 + y1) * 0.5f, len, ww, atan2f(dy, dx), 0, 0, 1, 1, c, 1);
}
void Ui::Gradient(float x, float y, float ww, float hh, u32 c) { g_renderer.UiQuad(x, y, ww, hh, 0, 0, 1, 1, c, 8); }
void Ui::Image(float x, float y, float ww, float hh, float u0, float v0, float u1, float v1, u32 tint, bool circle) {
    g_renderer.UiQuad(x, y, ww, hh, u0, v0, u1, v1, tint, circle ? 4 : 5);
}
void Ui::ImageRotated(float cx, float cy, float size, float angle, float u0, float v0, float u1, float v1, u32 tint) {
    g_renderer.UiQuadRotated(cx, cy, size, size, angle, u0, v0, u1, v1, tint, 4);
}
void Ui::Diamond(float cx, float cy, float r, u32 c) { g_renderer.UiQuadRotated(cx, cy, r * 1.4f, r * 1.4f, PI / 4, 0, 0, 1, 1, c, 1); }
void Ui::Triangle(float cx, float cy, float r, float angle, u32 c) {
    // drawn as two thin rotated rects forming an arrowhead
    float a1 = angle + PI * 0.82f, a2 = angle - PI * 0.82f;
    Vec2 tip(cx + cosf(angle) * r, cy + sinf(angle) * r);
    Vec2 l(cx + cosf(a1) * r, cy + sinf(a1) * r), rr(cx + cosf(a2) * r, cy + sinf(a2) * r);
    Line(tip.x, tip.y, l.x, l.y, r * 0.45f, c);
    Line(tip.x, tip.y, rr.x, rr.y, r * 0.45f, c);
    Line(l.x, l.y, rr.x, rr.y, r * 0.3f, c);
}
