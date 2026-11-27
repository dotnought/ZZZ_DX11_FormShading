#include "MenuLayout.hlsli"

MenuVertex main(uint vertex : SV_VertexID)
{
    static const float2 corners[6] = {
        float2(0, 0), float2(1, 0), float2(0, 1),
        float2(0, 1), float2(1, 0), float2(1, 1)
    };
    const bool open = IniParams[251].w > 0.5;
    MenuVertex result;
    result.local = corners[vertex] * (open ? float2(336, 342) : float2(174, 38));
    const float2 screen = (IniParams[253].xy + result.local) * IniParams[250].xy;
    result.position = float4(screen * float2(2, -2) + float2(-1, 1), 0, 1);
    return result;
}
