#include "MenuLayout.hlsli"
#include "MenuEffects.hlsli"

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

float NumberMask(float2 p, float value)
{
    const float2 local = p - float2(248, 1);
    if (!InBox(local, 0, float2(50, 17)))
        return 0;
    const uint place = (uint)(local.x / 10);
    const uint number = (uint)round(abs(value) * 100);
    const uint digits[5] = {11, number / 100, 10, (number / 10) % 10, number % 10};
    if (place == 0 && value >= 0)
        return 0;
    return TextMask(float2(local.x + 10 * (int(digits[place]) - int(place)), DigitLabel + local.y));
}

float3 Button(float3 color, float2 p, float2 mouse, float2 low, float2 high)
{
    return lerp(color, InBox(mouse, low, high) ? Border : Raised, Box(p, low, high, 5));
}

float3 Toggle(float3 color, float2 p, float2 center, bool enabled)
{
    color = lerp(color, enabled ? Accent : Border,
                 Box(p, center - float2(17, 9), center + float2(17, 9), 9));
    return lerp(color, enabled ? Panel : Ink, Circle(p, center + float2(enabled ? 8 : -8, 0), 5));
}

float3 Slider(float3 color, float2 p, float4 spec, float value)
{
    const float end = lerp(22.0, 298.0, saturate((value - spec.y) / (spec.z - spec.y)));
    color = lerp(color, Border, Box(p, float2(22, 23), float2(298, 27), 2));
    if (end > 22.0)
        color = lerp(color, Accent, Box(p, float2(22, 23), float2(end, 27), 2));
    color = lerp(color, Accent, Circle(p, float2(end, 25), 5));
    return lerp(color, Ink, NumberMask(p, value));
}

float3 EffectList(float3 color, float2 p, float2 mouse, float4 ui)
{
    if (!InBox(p, float2(14, 88), float2(310, 460)))
        return color;
    float top = 88 - ui.x;
    uint control = 0;
    [loop]
    for (uint i = 0; i < EffectCount; ++i)
    {
        const float4 module = IniParams[220 + i];
        const bool open = module.x >= 2;
        const bool enabled = ((uint)module.x & 1) != 0;
        const uint2 spec = Modules[i];
        const float2 origin = float2(0, top);
        const float2 local = p - origin;
        if (local.y >= 0 && local.y < 34)
        {
            color = Button(color, local, mouse - origin, float2(14, 1), float2(309, 32));
            color = Toggle(color, local, float2(282, 17), enabled);
            const float2 arrow = local - float2(26, 17);
            const float2 chevron = open ? arrow : float2(arrow.y, -arrow.x);
            const float mark = 1.0 - smoothstep(0.6, 1.45, abs(chevron.y + abs(chevron.x) - 2));
            color = lerp(color, enabled ? Accent : Border, mark * (abs(chevron.x) < 4));
            return lerp(color, Ink, TextMask(local + float2(0, spec.x)));
        }
        top += 34;
        if (open && enabled)
        {
            const float y = p.y - top;
            if (y >= 0 && y < 34 * (spec.y + 1))
            {
                const uint index = (uint)(y / 34);
                const float2 rowOrigin = float2(0, top + 34 * index);
                const float2 pixel = p - rowOrigin;
                if (index == spec.y)
                {
                    color = Button(color, pixel, mouse - rowOrigin, float2(20, 2), float2(100, 32));
                    return lerp(color, Ink, TextMask(pixel + float2(0, ResetLabel)));
                }
                const float4 settings = Controls[control + index];
                if (settings.w > 0)
                    color = Slider(color, pixel, settings, module[index + (i == 0 ? 0 : 1)]);
                else
                {
                    color = Button(color, pixel, mouse - rowOrigin, float2(18, 2), float2(304, 32));
                    color = Toggle(color, pixel, float2(282, 17), ui.w > 0.5);
                }
                return lerp(color, Ink, TextMask(pixel + float2(0, settings.x)));
            }
            top += 34 * (spec.y + 1);
        }
        control += spec.y;
    }
    return color;
}

float4 main(MenuVertex input) : SV_Target0
{
    const float2 p = input.local;
    const float2 mouse = IniParams[250].zw;
    const float4 ui = IniParams[251];
    float3 color = lerp(Border, Panel, Box(p, 1, float2(335, 467), 9));
    color = Button(color, p, mouse, float2(1, 1), float2(335, 44));
    if (p.y >= 6 && p.y < 40)
        color = lerp(color, Ink, TextMask(p - float2(0, 6) + float2(0, TitleLabel)));
    color = Button(color, p, mouse, float2(14, 51), float2(181, 80));
    color = Toggle(color, p, float2(158, 65), ui.z > 0.5);
    color = Button(color, p, mouse, float2(208, 51), float2(322, 80));
    if (p.y >= 51 && p.y < 80)
    {
        const float label = p.x < 208 ? GlobalLabel : ResetAllLabel;
        color = lerp(color, Ink, TextMask(p + float2(0, label - 51)));
    }
    color = EffectList(color, p, mouse, ui);
    if (ui.y > 0)
    {
        const float center = lerp(102.0, 446.0, ui.x / ui.y);
        color = lerp(color, Raised, Box(p, float2(315, 88), float2(323, 460), 4));
        color = lerp(color, Accent, Box(p, float2(315, center - 13), float2(323, center + 13), 4));
    }
    return float4(color, Box(p, 0, float2(336, 468), 10) * 0.98);
}
