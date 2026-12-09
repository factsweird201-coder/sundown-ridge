// ===================================================================== ui
// 2D sprite batch. mode (integer part) + parameter (fractional part):
// 0 text (font atlas alpha), 1 solid, 2 filled circle, 3 ring (param = thickness),
// 4 map texture in a circle, 5 map texture rect, 6 radial arc (param = fill amount),
// 7 soft shadow box, 8 vertical gradient (alpha fades bottom)
// tA = font atlas, tB = map texture. dp0: xy screen size, z ui time; dp1: minimap circle

struct VIn { float2 pos : POSITION; float2 uv : TEXCOORD0; float4 col : COLOR; float mode : TEXCOORD1; };
struct VOut { float4 pos : SV_Position; float2 uv : TEXCOORD0; float4 col : COLOR; float mode : TEXCOORD1; };

VOut UiVS(VIn v)
{
    VOut o;
    o.pos = float4(v.pos.x / dp0.x * 2 - 1, 1 - v.pos.y / dp0.y * 2, 0, 1);
    o.uv = v.uv; o.col = v.col; o.mode = v.mode;
    return o;
}

float4 UiPS(VOut i) : SV_Target
{
    float m = floor(i.mode + 0.001);
    float prm = i.mode - m;
    float4 c = i.col;
    if (m < 0.5)
    {
        float a = tA.SampleLevel(sClamp, i.uv, 0).r;
        c.a *= a;
    }
    else if (m < 1.5) { }
    else if (m < 2.5)
    {
        float r = length(i.uv);
        float aa = fwidth(r) * 1.2;
        c.a *= saturate((1 - r) / aa);
    }
    else if (m < 3.5)
    {
        float r = length(i.uv);
        float aa = fwidth(r) * 1.2;
        float th = max(prm, 0.02);
        c.a *= saturate((1 - r) / aa) * saturate((r - (1 - th)) / aa);
    }
    else if (m < 4.5)
    {
        // map texture clipped to a screen-space circle (dp1 = centre xy, radius z)
        float r = length(i.pos.xy - dp1.xy);
        c *= tB.SampleLevel(sClamp, i.uv, 0);
        c.a *= saturate((dp1.z - r) / 1.5);
    }
    else if (m < 5.5) c *= tB.SampleLevel(sClamp, i.uv, 0);
    else if (m < 6.5)
    {
        float r = length(i.uv);
        float aa = fwidth(r) * 1.2;
        float ang = atan2(i.uv.x, -i.uv.y) / (2 * PI) + 0.5;   // 0 at top, clockwise
        float inside = saturate((1 - r) / aa) * saturate((r - 0.78) / aa);
        c.a *= inside * step(1 - ang, prm + 0.0005);
    }
    else if (m < 7.5)
    {
        float2 d = abs(i.uv) - 0.7;
        float dd = length(max(d, 0)) / 0.3;
        c.a *= saturate(1 - dd);
    }
    else
    {
        c.a *= saturate(1 - i.uv.y);
    }
    return c;
}
