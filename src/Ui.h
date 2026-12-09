// UI: GDI-rasterised font atlas, text and shape drawing on the renderer's sprite batch.
#pragma once
#include "Common.h"

inline u32 RGBA(float r, float g, float b, float a = 1) {
    auto q = [](float v) { return (u32)(Saturate(v) * 255.0f + 0.5f); };
    return q(r) | (q(g) << 8) | (q(b) << 16) | (q(a) << 24);
}
inline u32 WithAlpha(u32 c, float a) { return (c & 0x00FFFFFF) | ((u32)(Saturate(a) * ((c >> 24) & 255)) << 24); }

namespace Col {
const u32 White = 0xFFFFFFFF, Black = 0xFF000000;
const u32 Parchment = 0xFFB8DCEF;   // (0.94,0.86,0.72)
const u32 Gold = 0xFF3FB4E6;        // (0.90,0.71,0.25)
const u32 Red = 0xFF2828C8;
const u32 Dim = 0xB4FFFFFF;
}

enum FontId { FONT_BODY = 0, FONT_TITLE = 1 };
enum Align { ALIGN_LEFT = 0, ALIGN_CENTER = 1, ALIGN_RIGHT = 2 };

struct Glyph { float u0, v0, u1, v1, w, h, xoff, yoff, adv; };

class Ui {
public:
    void Init();                         // builds the font atlas texture
    void BeginFrame(float screenW, float screenH);
    float S(float v) const { return v * scale; }   // scale from 1080p reference
    // text
    float Text(const std::string& s, float x, float y, float size, u32 color, Align a = ALIGN_LEFT, FontId f = FONT_BODY, bool shadow = true);
    float TextWidth(const std::string& s, float size, FontId f = FONT_BODY) const;
    void TextWrapped(const std::string& s, float x, float y, float width, float size, u32 color, float lineGap = 1.25f, Align a = ALIGN_LEFT);
    // shapes
    void Rect(float x, float y, float w, float h, u32 c);
    void Panel(float x, float y, float w, float h, float alpha = 0.72f);   // dark translucent panel with soft edges
    void Circle(float cx, float cy, float r, u32 c);
    void Ring(float cx, float cy, float r, float thickness01, u32 c);
    void Arc(float cx, float cy, float r, float fill01, u32 c);
    void Line(float x0, float y0, float x1, float y1, float w, u32 c);
    void Gradient(float x, float y, float w, float h, u32 c);              // fades towards the bottom
    void Image(float x, float y, float w, float h, float u0, float v0, float u1, float v1, u32 tint, bool circle);
    void ImageRotated(float cx, float cy, float size, float angle, float u0, float v0, float u1, float v1, u32 tint);
    void Diamond(float cx, float cy, float r, u32 c);
    void Triangle(float cx, float cy, float r, float angle, u32 c);

    float w = 1920, h = 1080, scale = 1;
    float lineHeight[2] = {32, 96};
private:
    Glyph glyphs[2][96];
    float fontPx[2] = {34, 110};
};
extern Ui g_ui;
