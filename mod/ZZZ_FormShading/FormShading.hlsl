Texture2D<float> SceneDepth : register(t0);
Texture2D<float4> SceneColor : register(t2);
Texture1D<float4> IniParams : register(t120);

float LoadDepth(int2 pixel, int2 limit)
{
    return SceneDepth.Load(int3(clamp(pixel, int2(0, 0), limit), 0));
}

float SurfaceSlope(int2 pixel, int2 axis, int2 limit, float center)
{
    const int2 low = pixel - axis;
    const int2 high = pixel + axis;
    const float backward = center - LoadDepth(low, limit);
    const float forward = LoadDepth(high, limit) - center;
    if (any(low < 0))
        return forward;
    if (any(high > limit))
        return backward;
    // A feature only one pixel wide has no reliable tangent across its edges.
    if (backward * forward < 0.0 && min(abs(backward), abs(forward)) > 0.0052 * center)
        return 0.0;
    return abs(backward) < abs(forward) ? backward : forward;
}

float2 SmoothFormSlope(int2 pixel, int2 limit, float center, float inverseCenter, float2 localSlope, float raySpacing)
{
    static const int nearRadius = 8;
    static const float scaleWeights[] = {0.22, 0.5, 0.8, 1.0, 1.0, 0.85, 0.6, 0.35};
    const int radiusLimit = clamp((limit.y + 1 + 32) / 64, nearRadius, 24);
    const int outerRings = radiusLimit - nearRadius;
    const float falloff = 0.55 / max(outerRings, 1);
    const float outerWeight = outerRings * (1.0 - 0.5 * falloff * (outerRings - 1));
    float2 correction = 0.0;
    float fullWeight = 0.32;
    float2 outerCorrection = 0.0;
    float outerCoverage = 0.0;
    float gentleSurface = 1.0;
    float4 connected = 1.0;
    float4 lastDepth = 0.0;
    float4 lastStep = float4(-1, 1, -1, 1) * localSlope.x
                    + float4(-1, -1, 1, 1) * localSlope.y;

    // Check every texel along the four diagonals. A wide sample cannot
    // contribute if a closer sample crossed an edge on the same path.
    [loop]
    for (int radius = 1; radius <= radiusLimit; ++radius)
    {
        const int2 low = pixel - radius;
        const int2 high = pixel + radius;
        const float4 valid = float4(
            all(low >= 0), high.x <= limit.x && low.y >= 0,
            low.x >= 0 && high.y <= limit.y, all(high <= limit));
        const float4 depth = float4(
            LoadDepth(low, limit), LoadDepth(int2(high.x, low.y), limit),
            LoadDepth(int2(low.x, high.y), limit), LoadDepth(high, limit));
        const float4 delta = (depth - center) * inverseCenter;
        const float4 step = delta - lastDepth;
        const float4 bend = abs(step - lastStep);
        connected = min(connected, valid * (1.0 - smoothstep(0.0017, 0.0052, bend)));
        const float4 confidence = connected * (1.0 - smoothstep(0.028, 0.085, abs(delta)));
        lastDepth = delta;
        lastStep = step;

        // Both ends must belong to the receiving surface. The local slope
        // remains available for thin geometry with no reliable wide pair.
        const float inverseSpan = 0.5 / radius;
        const float2 rowCorrection = (delta.yw - delta.xz) * inverseSpan - localSlope.x;
        const float2 columnCorrection = (delta.zw - delta.xy) * inverseSpan - localSlope.y;
        if (radius <= nearRadius)
        {
            const float weight = scaleWeights[radius - 1];
            const float2 horizontal = min(confidence.xz, confidence.yw);
            const float2 vertical = min(confidence.xy, confidence.zw);
            correction += weight * float2(dot(horizontal, rowCorrection), dot(vertical, columnCorrection));
            fullWeight += 2.0 * weight;
        }

        if (outerRings > 0)
        {
            // The wide fit needs all four paths. Scale its bend cutoff to
            // projected ray spacing so the same crease is rejected at higher resolutions.
            const float maxBend = max(max(bend.x, bend.y), max(bend.z, bend.w));
            gentleSurface = min(gentleSurface, 1.0 - smoothstep(0.35, 0.95, maxBend / raySpacing));
            if (radius >= nearRadius && (gentleSurface <= 0.0 || any(connected <= 0.0)))
                break;

            if (radius > nearRadius)
            {
                const float coverage = min(min(confidence.x, confidence.y), min(confidence.z, confidence.w));
                const float weight = (1.0 - falloff * (radius - nearRadius - 1)) * coverage * gentleSurface;
                outerCorrection += 0.5 * weight * float2(rowCorrection.x + rowCorrection.y,
                                                         columnCorrection.x + columnCorrection.y);
                outerCoverage += weight;
            }
        }
    }

    // Rejected wide rings leave the near estimate in place. Normalizing by
    // the entire window keeps one surviving ring from shifting an edge.
    const float2 nearCorrection = correction / fullWeight;
    const float outerMix = 0.83 * saturate(0.25 * outerRings);
    return localSlope + nearCorrection
        + outerMix * (outerCorrection - outerCoverage * nearCorrection) / max(outerWeight, 1.0);
}

float FormLighting(int2 pixel, int2 limit, float2 dimensions, float center, float inverseCenter, float2 slope, float3 strength)
{
    // Approximate the camera's ray spacing. Inverse depth is affine on a
    // perspective plane, so account for the pixel's distance from screen center.
    const float pixelRaySpacing = 1.16 / dimensions.y;
    const float2 derivative = SmoothFormSlope(pixel, limit, center, inverseCenter, slope, pixelRaySpacing);
    const float forward = 1.0 - dot(pixel + 0.5 - 0.5 * dimensions, derivative);
    const float3 normal = normalize(float3(-derivative / pixelRaySpacing, max(forward, 0.03)));
    // The captured TAA inputs store the scene bottom-up. Positive Y points up on screen.
    const float3 key = normalize(float3(-0.60, 0.66, 0.45));
    const float directional = dot(normal, key) - key.z;
    const float grazing = 1.0 - saturate(normal.z);
    return 1.0 + strength.x * (0.42 * strength.y * directional - 0.125 * strength.z * grazing * grazing);
}

float4 main(float4 position : SV_Position) : SV_Target0
{
    const int2 pixel = int2(position.xy);
    const float4 color = SceneColor.Load(int3(pixel, 0));
    uint depthWidth, depthHeight, colorWidth, colorHeight;
    SceneDepth.GetDimensions(depthWidth, depthHeight);
    SceneColor.GetDimensions(colorWidth, colorHeight);
    if (depthWidth != colorWidth || depthHeight != colorHeight ||
        any(pixel >= int2(depthWidth, depthHeight)))
        return color;

    const int2 limit = int2(depthWidth, depthHeight) - 1;
    const float4 settings = IniParams[249];
    const float center = LoadDepth(pixel, limit);
    if (!(center >= 0.0001 && center <= 1.0))
        return settings.w > 0.5 ? float4(0.0, 0.0, 0.0, color.a) : color;

    // Reversed device depth is affine across projected planar surfaces.
    const float inverseCenter = rcp(center);
    const float2 slope = float2(
        SurfaceSlope(pixel, int2(1, 0), limit, center),
        SurfaceSlope(pixel, int2(0, 1), limit, center)
    ) * inverseCenter;
    const float3 strength = clamp(settings.xyz, 0.0, 2.0);
    const float shading = max(0.0, FormLighting(pixel, limit, float2(depthWidth, depthHeight),
                                               center, inverseCenter, slope, strength));

    if (settings.w > 0.5)
    {
        const float gray = saturate((shading - 0.22) / 1.04);
        return float4(gray.xxx, color.a);
    }
    return float4(color.rgb * shading, color.a);
}
