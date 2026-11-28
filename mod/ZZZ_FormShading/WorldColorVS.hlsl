struct WorldVertex
{
    float4 position : SV_Position;
    noperspective float2 uv : TEXCOORD0;
};

WorldVertex main(uint id : SV_VertexID)
{
    WorldVertex result;
    result.uv = float2((id << 1) & 2, id & 2);
    result.position = float4(result.uv * float2(2, -2) + float2(-1, 1), 0, 1);
    return result;
}
