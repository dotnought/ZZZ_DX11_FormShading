#include "MenuLayout.hlsli"

Texture2D<float> LabelAtlas : register(t118);

static const float3 Panel = float3(0.075, 0.091, 0.118);
static const float3 Raised = float3(0.12, 0.148, 0.188);
static const float3 Border = float3(0.25, 0.30, 0.36);
static const float3 Ink = float3(0.92, 0.95, 0.96);
static const float3 Accent = float3(0.32, 0.84, 0.74);

float Box(float2 pixel, float2 low, float2 high, float radius)
{
    const float2 q = abs(pixel - (low + high) * 0.5) - (high - low) * 0.5 + radius;
    const float distance = length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - radius;
    return 1.0 - smoothstep(-0.65, 0.65, distance);
}

bool InBox(float2 pixel, float2 low, float2 high)
{
    return all(pixel >= low) && all(pixel < high);
}

float Circle(float2 pixel, float2 center, float radius)
{
    return 1.0 - smoothstep(radius - 0.65, radius + 0.65, length(pixel - center));
}

float Line(float2 p, float2 a, float2 b)
{
    const float2 delta = b - a;
    return Circle(p, a + delta * saturate(dot(p - a, delta) / dot(delta, delta)), 1.1);
}

float TextMask(float2 p)
{
    const float2 texel = p * 2.0 - 0.5;
    const int2 base = int2(floor(texel));
    const float2 f = frac(texel);
    const float a = lerp(LabelAtlas.Load(int3(base, 0)), LabelAtlas.Load(int3(base + int2(1, 0), 0)), f.x);
    const float b = lerp(LabelAtlas.Load(int3(base + int2(0, 1), 0)),
                         LabelAtlas.Load(int3(base + int2(1, 1), 0)), f.x);
    return lerp(a, b, f.y);
}

float NumberMask(float2 p, float top, float value)
{
    const float2 local = p - float2(274, top);
    if (!InBox(local, 0, float2(44, 16)))
        return 0;
    const uint place = (uint)(local.x / 11);
    const uint number = (uint)round(value * 100);
    const uint digits[4] = {number / 100, 10, (number / 10) % 10, number % 10};
    return TextMask(float2(local.x - 11 * place + 11 * digits[place], 386 + local.y));
}

float3 Switch(float3 color, float2 p, float2 mouse, float top, bool enabled)
{
    const float2 low = float2(14, top);
    const float2 high = float2(322, top + 34);
    const float3 face = InBox(mouse, low, high) ? lerp(Raised, Border, 0.36) : Raised;
    color = lerp(color, face, Box(p, low, high, 7));
    const float2 toggleLow = float2(274, top + 7);
    const float2 toggleHigh = float2(312, top + 27);
    color = lerp(color, enabled ? Accent : Border, Box(p, toggleLow, toggleHigh, 10));
    return lerp(color, enabled ? Panel : Ink, Circle(p, float2(enabled ? 301 : 285, top + 17), 6));
}

float3 Slider(float3 color, float2 p, float2 mouse, float y, float value, bool dragging)
{
    const float end = lerp(18.0, 318.0, value * 0.5);
    const bool active = dragging || InBox(mouse, float2(12, y - 11), float2(324, y + 12));
    color = lerp(color, Border, Box(p, float2(18, y - 2), float2(318, y + 2), 2));
    color = lerp(color, Accent, Box(p, float2(18, y - 2), float2(end, y + 2), 2) * (value > 0.0));
    color = lerp(color, Accent, Circle(p, float2(end, y), active ? 7.5 : 6));
    return lerp(color, Ink, NumberMask(p, y - 27, value));
}

float4 main(MenuVertex input) : SV_Target0
{
    const float2 p = input.local;
    const float2 mouse = IniParams[250].zw;
    const float4 settings = IniParams[251];
    const float3 sliders = clamp(IniParams[252].xyz, 0.0, 2.0);
    if (settings.w < 0.5)
    {
        const float2 end = float2(174, 38);
        float3 color = InBox(mouse, 0, end) ? Raised : Panel;
        color = lerp(Border, color, Box(p, 1, end - 1, 8));
        color = lerp(color, Accent, Circle(p, float2(19, 19), 5));
        color = lerp(color, Ink, TextMask(p + float2(0, 342)));
        color = lerp(color, Ink, max(Line(p, float2(152, 16), float2(156, 20)),
                                     Line(p, float2(156, 20), float2(160, 16))));
        return float4(color, Box(p, 0, end, 9) * 0.98);
    }

    float3 color = lerp(Border, Panel, Box(p, 1, float2(335, 341), 9));
    const bool closeHover = InBox(mouse, float2(294, 9), float2(322, 37));
    const bool titleActive = IniParams[252].w == 4 || (!closeHover && InBox(mouse, 0, float2(336, 46)));
    if (titleActive)
        color = lerp(color, Raised, Box(p, 1, float2(335, 46), 9));
    color = lerp(color, closeHover ? Border : Raised, Box(p, float2(294, 9), float2(322, 37), 6));
    color = lerp(color, Ink, max(Line(p, float2(304, 19), float2(312, 27)),
                                 Line(p, float2(312, 19), float2(304, 27))));
    color = Switch(color, p, mouse, 52, settings.x > 0.5);
    color = Switch(color, p, mouse, 92, settings.y > 0.5);
    color = Slider(color, p, mouse, 166, sliders.x, IniParams[252].w == 1);
    color = Slider(color, p, mouse, 214, sliders.y, IniParams[252].w == 2);
    color = Slider(color, p, mouse, 262, sliders.z, IniParams[252].w == 3);
    color = lerp(color, Border, Box(p, float2(18, 280), float2(318, 281), 0));
    const float2 resetLow = float2(14, 293);
    const float2 resetHigh = float2(138, 327);
    color = lerp(color, InBox(mouse, resetLow, resetHigh) ? Border : Raised, Box(p, resetLow, resetHigh, 7));
    color = lerp(color, Ink, TextMask(p));
    return float4(color, Box(p, 0, float2(336, 342), 10) * 0.98);
}
