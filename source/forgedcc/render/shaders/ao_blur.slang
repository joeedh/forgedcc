// Ambient occlusion's second pass (stage 3a of docs/plans/2026-12-17-renderer-pipeline-implementation.md): a 4×4 blur
// of the first pass's AO, at half size, that leaves out texels whose depth differs by more than kAoDepthTolerance from
// the depth the centre's surface would have there, so it doesn't bleed across edges. It writes into the renderer's own
// AO texture, clamped to 1.
import frame;

[[vk::binding(0, 0)]] ConstantBuffer<ViewData> view;
[[vk::binding(1, 0)]] Texture2D<float2> rawTexture; // AO and its depth, from ao.slang

[shader("vertex")]
float4 fullscreenVertex(uint id : SV_VertexID) : SV_Position
{
    const float2 uv = float2(float((id << 1) & 2), float(id & 2));
    return float4(uv * 2.0 - 1.0, 0.0, 1.0);
}

// The depth step from texel @p p along @p axis: the smaller of the steps to either side, or 0 when both are more
// than a quarter of the depth @p depth (a texel between two edges) or off the texture.
float gentlerStep(int2 p, int2 axis, float depth)
{
    const int2 size = int2(view.aoSize.xy);
    const int2 a = p + axis, b = p - axis;
    const float after = all(a < size) ? rawTexture.Load(int3(a, 0)).y - depth : 1e30;
    const float before = all(b >= int2(0)) ? depth - rawTexture.Load(int3(b, 0)).y : 1e30;
    const float step = abs(after) < abs(before) ? after : before;
    return abs(step) < 0.25 * depth ? step : 0.0;
}

[shader("fragment")]
float2 aoBlurFragment(float4 position : SV_Position) : SV_Target
{
    const int2 p = int2(position.xy);
    const float2 centre = rawTexture.Load(int3(p, 0));
    if (centre.y == 0.0)
        return float2(1.0, 0.0);
    // The depth each texel would have on the centre's surface, from its slope: the smaller step to a neighbour on
    // each axis, so that an edge beside the centre doesn't count. A surface seen edge on changes depth by more than
    // the tolerance from texel to texel, and would otherwise keep too few of the pattern's turns.
    const float2 slope = float2(gentlerStep(p, int2(1, 0), centre.y), gentlerStep(p, int2(0, 1), centre.y));
    // The window covers the 4×4 pattern's 16 turns once. At the texture's edges it moves inside rather than
    // repeating the edge's texels, which would weigh some turns twice.
    const int2 start = clamp(p - 2, int2(0), max(int2(view.aoSize.xy) - 4, int2(0)));
    const int2 last = int2(view.aoSize.xy) - 1;
    float sum = 0.0;
    float weights = 0.0;
    for (int y = 0; y < 4; y++)
    {
        for (int x = 0; x < 4; x++)
        {
            const float2 t = rawTexture.Load(int3(min(start + int2(x, y), last), 0));
            const float expected = centre.y + dot(slope, float2(start + int2(x, y) - p));
            const float w = max(0.0, 1.0 - abs(t.y - expected) / (kAoDepthTolerance * centre.y));
            sum += w * t.x;
            weights += w;
        }
    }
    return float2(saturate(sum / max(weights, 1e-6)), centre.y);
}
