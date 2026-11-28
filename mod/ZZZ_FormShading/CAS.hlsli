// Five-tap, sharpen-only FidelityFX CAS adaptation. See CAS-LICENSE.txt.
float3 CASLoad(int2 pixel, int2 low, int2 high)
{
    return SrgbToLinear(WorldColor.Load(int3(clamp(pixel, low, high), 0)).rgb);
}

float3 SharpenCAS(int2 pixel, int2 low, int2 high, float3 center, float strength)
{
    const float3 north = CASLoad(pixel + int2(0, -1), low, high);
    const float3 west = CASLoad(pixel + int2(-1, 0), low, high);
    const float3 east = CASLoad(pixel + int2(1, 0), low, high);
    const float3 south = CASLoad(pixel + int2(0, 1), low, high);
    const float3 minimum = min(center, min(min(north, south), min(west, east)));
    const float3 maximum = max(center, max(max(north, south), max(west, east)));
    const float3 amplitude = sqrt(saturate(min(minimum, 1 - maximum) / max(maximum, 1e-5)));
    // Blend from identity to AMD's lower-ringing peak.
    const float3 weight = amplitude * (-0.125 * strength);
    return saturate((center + weight * (north + south + west + east)) / (1 + 4 * weight));
}
