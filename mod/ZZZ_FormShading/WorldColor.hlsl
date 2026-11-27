Texture2D<float4> WorldColor : register(t119);
Texture1D<float4> IniParams : register(t120);

float3 SrgbToLinear(float3 color)
{
    return lerp(color / 12.92, pow((color + 0.055) / 1.055, 2.4),
                step(0.04045, color));
}

float4 main(float4 position : SV_Position) : SV_Target0
{
    // Read the stored display RGB codes, regardless of the native RTV's color space.
    const float4 source = WorldColor.Load(int3(int2(position.xy), 0));
    const float3 settings = IniParams[254].xyz;
    const float saturation = clamp(settings.x, 0.0, 2.0);
    const float contrast = clamp(settings.y, 0.0, 2.0);

    const float luma = dot(source.rgb, float3(0.2126, 0.7152, 0.0722));
    const float3 color = saturate(lerp(luma, source.rgb, saturation));

    // Below neutral, flatten toward mid-gray. Above neutral, use a soft
    // S-curve so highlights and shadows retain their range.
    const float3 shadows = 1.0 - color;
    const float3 steep = color * color / (color * color + shadows * shadows);
    const float3 graded = lerp(lerp(0.5, color, min(contrast, 1.0)),
                               steep, max(contrast - 1.0, 0.0));

    // An sRGB RTV encodes linear shader output on write.
    return float4(settings.z > 0.5 ? SrgbToLinear(graded) : graded, source.a);
}
