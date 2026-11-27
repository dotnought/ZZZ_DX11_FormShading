// Capture preserves device depth, including reversed depth and the clear value.
Texture2D<float> InputDepth : register(t98);

float main(float4 position : SV_Position) : SV_Target0
{
    uint width, height;
    InputDepth.GetDimensions(width, height);
    const uint2 dimensions = uint2(width, height);
    const uint2 source = min(uint2(position.xy * dimensions / float2(256, 144)), dimensions - 1);
    return InputDepth.Load(int3(source, 0));
}
