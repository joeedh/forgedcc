// Two pipelines that use different subsets of one fixed layout and share one bind group
// (tests/gpu/test_gpu.cc, "pipelines").
struct Colors
{
    float4 color;
};
ConstantBuffer<Colors> colors;
Texture2D<float4> image;

// One triangle covering the target.
[shader("vertex")]
float4 fullscreen(uint id: SV_VertexID) : SV_Position
{
    const float2 uv = float2(float((id << 1) & 2), float(id & 2));
    return float4(uv * 2.0 - 1.0, 0.0, 1.0);
}

[shader("fragment")]
float4 fromUniform() : SV_Target
{
    return colors.color;
}

[shader("fragment")]
float4 fromTexture(float4 position: SV_Position) : SV_Target
{
    return image.Load(int3(int2(position.xy), 0));
}
