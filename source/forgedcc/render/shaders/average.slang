// The passes `average` and `average_lines` (stage 5 of docs/plans/2026-12-17-renderer-pipeline-implementation.md): the
// running sum of an accumulated frame's samples, of the radiance into `rgba32float` and of the lines' factor into
// `r32float`. Blending into those formats is optional in WebGPU, so each sample reads the sum so far from one texture
// and writes the new one into the other. Sample 0 copies its own value, so nothing need be cleared.

[[vk::binding(0, 0)]] Texture2D<float4> drawn;    // this sample's radiance, or its factor in x
[[vk::binding(1, 0)]] Texture2D<float4> previous; // the sum before this sample; not read in sample 0

[shader("vertex")]
float4 fullscreenVertex(uint id : SV_VertexID) : SV_Position
{
    const float2 uv = float2(float((id << 1) & 2), float(id & 2));
    return float4(uv * 2.0 - 1.0, 0.0, 1.0);
}

[shader("fragment")]
float4 averageFirstFragment(float4 position : SV_Position) : SV_Target
{
    return drawn.Load(int3(int2(position.xy), 0));
}

[shader("fragment")]
float4 averageFragment(float4 position : SV_Position) : SV_Target
{
    const int3 p = int3(int2(position.xy), 0);
    return previous.Load(p) + drawn.Load(p);
}

// Two sums at once, for soft shadows (stage 6c): `average` adds `formula` with the radiance, and `average_ratio` adds
// `shadowed` and `unshadowed`. Four sums in one pass would pass WebGPU's 32 color bytes a sample.
[[vk::binding(2, 0)]] Texture2D<float4> drawnSecond;
[[vk::binding(3, 0)]] Texture2D<float4> previousSecond;

struct TwoSums
{
    float4 first : SV_Target0;
    float4 second : SV_Target1;
};

[shader("fragment")]
TwoSums averageTwoFirstFragment(float4 position : SV_Position)
{
    const int3 p = int3(int2(position.xy), 0);
    TwoSums s;
    s.first = drawn.Load(p);
    s.second = drawnSecond.Load(p);
    return s;
}

[shader("fragment")]
TwoSums averageTwoFragment(float4 position : SV_Position)
{
    const int3 p = int3(int2(position.xy), 0);
    TwoSums s;
    s.first = previous.Load(p) + drawn.Load(p);
    s.second = previousSecond.Load(p) + drawnSecond.Load(p);
    return s;
}
