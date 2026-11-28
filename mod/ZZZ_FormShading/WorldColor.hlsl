Texture2D<float4> WorldColor : register(t119);
Texture1D<float4> IniParams : register(t120);
static const float3 LumaWeights = float3(0.2126, 0.7152, 0.0722);

float3 SrgbToLinear(float3 color)
{
    return lerp(color / 12.92, pow((color + 0.055) / 1.055, 2.4),
                step(0.04045, color));
}

float3 LinearToSrgb(float3 color)
{
    return lerp(color * 12.92, 1.055 * pow(color, 1.0 / 2.4) - 0.055,
                step(0.0031308, color));
}

#include "CAS.hlsli"

float4 main(float4 position : SV_Position, noperspective float2 uv : TEXCOORD0) : SV_Target0
{
    const int2 pixel = int2(position.xy);
    const float4 source = WorldColor.Load(int3(pixel, 0));
    const float4 grade = IniParams[254];
    const float4 colorControls = IniParams[245];
    const float4 tones = IniParams[246];
    const float2 detail = IniParams[247].xy;
    float3 color = source.rgb;

    const float2 balance = clamp(colorControls.zw, -1, 1);
    const float ev = clamp(grade.w, -3, 3);
    const float sharpness = saturate(detail.y);
    // Derivatives are taken before branching. The interpolant covers the native viewport.
    const float2 extent = rcp(float2(ddx(uv.x), ddy(uv.y)));
    [branch] if (sharpness > 0 || ev != 0 || any(balance != 0))
    {
        color = SrgbToLinear(color);
        [branch] if (sharpness > 0)
        {
            const int2 low = int2(round(position.xy - uv * extent));
            const int2 high = low + int2(round(extent)) - 1;
            color = SharpenCAS(pixel, low, high, color, sharpness);
        }
        [branch] if (ev != 0)
            color *= exp2(ev);
        [branch] if (any(balance != 0))
            color *= exp2(float3(0.36 * balance.x - 0.10 * balance.y,
                                 0.20 * balance.y,
                                -0.36 * balance.x - 0.10 * balance.y));
        color = LinearToSrgb(saturate(color));
    }

    const float gamma = clamp(colorControls.y, 0.5, 2);
    [branch] if (gamma != 1)
        color = pow(color, rcp(gamma));

    const float2 ranges = clamp(tones.xy, -1, 1);
    [branch] if (any(ranges != 0))
    {
        const float luma = dot(color, LumaWeights);
        const float shadows = 1 - smoothstep(0.04, 0.55, luma);
        const float highlights = smoothstep(0.42, 0.98, luma);
        const float adjustment = 0.60 * dot(ranges, float2(highlights, shadows));
        color = adjustment >= 0 ? lerp(color, 1, adjustment) : color * (1 + adjustment);
    }

    const float black = clamp(tones.z, 0, 0.25);
    const float white = clamp(tones.w, 0.75, 1);
    const float midtone = clamp(detail.x, -1, 1);
    [branch] if (black != 0 || white != 1 || midtone != 0)
    {
        // Levels, followed by a rational midtone transfer that fixes both endpoints.
        color = saturate((color - black) / (white - black));
        [branch] if (midtone != 0)
        {
            const float gain = exp2(2 * midtone);
            color = gain * color / (1 + (gain - 1) * color);
        }
    }

    const float saturation = clamp(grade.x, 0, 2);
    const float vibrance = clamp(colorControls.x, -1, 1);
    [branch] if (saturation != 1 || vibrance != 0)
    {
        const float luma = dot(color, LumaWeights);
        [branch] if (vibrance != 0)
        {
            const float high = max(color.r, max(color.g, color.b));
            const float low = min(color.r, min(color.g, color.b));
            const float chroma = (high - low) / max(high, 1e-5);
            const float weight = (1 - chroma) * (1 - chroma);
            color = saturate(lerp(luma, color, 1 + vibrance * weight));
        }
        [branch] if (saturation != 1)
            color = saturate(lerp(luma, color, saturation));
    }

    const float contrast = clamp(grade.y, 0, 2);
    [branch] if (contrast != 1)
    {
        const float3 shadows = 1 - color;
        const float3 steep = color * color / (color * color + shadows * shadows);
        color = lerp(lerp(0.5, color, min(contrast, 1)), steep, max(contrast - 1, 0));
    }
    return float4(grade.z > 0.5 ? SrgbToLinear(color) : color, source.a);
}
