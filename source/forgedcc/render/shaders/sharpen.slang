// The pass `sharpen` (stage 3b of docs/plans/2026-12-17-renderer-pipeline-implementation.md): the display picture,
// each pixel pushed away from the mean of its 4 neighbours by the strength, then kept within the range of those 5
// taps, so no halo and no new extreme. A flat picture comes back unchanged. On the encoded values, as people see them.

struct LinesData
{
    float4 outline;
    float4 cavity;
    float4 sharpen; // x: the strength, 0 to 1
};

[[vk::binding(0, 0)]] Texture2D<float4> soft; // the tone map's display picture
[[vk::binding(1, 0)]] ConstantBuffer<LinesData> lines;

[shader("vertex")]
float4 fullscreenVertex(uint id : SV_VertexID) : SV_Position
{
    const float2 uv = float2(float((id << 1) & 2), float(id & 2));
    return float4(uv * 2.0 - 1.0, 0.0, 1.0);
}

float4 tap(int2 p, int2 size)
{
    return soft.Load(int3(clamp(p, int2(0, 0), size - 1), 0));
}

[shader("fragment")]
float4 sharpenFragment(float4 position : SV_Position) : SV_Target
{
    uint w, h;
    soft.GetDimensions(w, h);
    const int2 size = int2(int(w), int(h));
    const int2 p = int2(position.xy);
    const float4 c = tap(p, size);
    const float4 l = tap(p + int2(-1, 0), size), r = tap(p + int2(1, 0), size);
    const float4 u = tap(p + int2(0, -1), size), d = tap(p + int2(0, 1), size);
    const float4 lo = min(c, min(min(l, r), min(u, d)));
    const float4 hi = max(c, max(max(l, r), max(u, d)));
    const float4 sharp = c + lines.sharpen.x * (c - 0.25 * (l + r + u + d));
    return float4(clamp(sharp.rgb, lo.rgb, hi.rgb), 1.0);
}
