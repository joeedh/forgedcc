// Ambient occlusion's first pass (stage 3a of docs/plans/2026-12-17-renderer-pipeline-implementation.md): GTAO
// (Jimenez et al., "Practical real-time strategies for accurate indirect occlusion", 2016) at half size, from the
// prepass's linear depth and normals. Each texel looks along 2 directions on the screen, 4 steps each way (16 depth
// reads), the directions turned in a 4×4 pattern. It writes AO and the depth it belongs to.
import frame;

[[vk::binding(0, 0)]] ConstantBuffer<ViewData> view;
[[vk::binding(1, 0)]] Texture2D<float> depthTexture;   // linear view depth, full size; 0 where nothing is drawn
[[vk::binding(2, 0)]] Texture2D<float4> normalTexture; // world normals, full size

static const float kPi = 3.14159265358979;
static const int kDirections = 2;
static const int kSteps = 4;

[shader("vertex")]
float4 fullscreenVertex(uint id : SV_VertexID) : SV_Position
{
    const float2 uv = float2(float((id << 1) & 2), float(id & 2));
    return float4(uv * 2.0 - 1.0, 0.0, 1.0);
}

// The point at linear depth @p depth on the ray through @p pixel (in the full-size picture's pixels), relative to
// the camera's origin, and the ray's direction in @p ray. Two points on the ray, as the sky finds it, so both
// projections work.
float3 positionAt(float2 pixel, float depth, float2 size, out float3 ray)
{
    float2 ndc = float2(pixel.x / size.x * 2.0 - 1.0, 1.0 - pixel.y / size.y * 2.0);
    float4 a = mul(view.invViewProj, float4(ndc, 1.0, 1.0));
    float4 b = mul(view.invViewProj, float4(ndc, 0.5, 1.0));
    float3 start = a.xyz / a.w;
    ray = b.xyz / b.w - start;
    return start + ray * ((depth - dot(start, view.forward.xyz)) / dot(ray, view.forward.xyz));
}

float3 positionAt(float2 pixel, float depth, float2 size)
{
    float3 ray;
    return positionAt(pixel, depth, size, ray);
}

[shader("fragment")]
float2 aoFragment(float4 position : SV_Position) : SV_Target
{
    uint width, height;
    depthTexture.GetDimensions(width, height);
    const float2 size = float2(width, height);
    const int2 texel = int2(position.xy);
    const int2 pixel = min(texel * 2, int2(width, height) - 1);
    const float depth = depthTexture.Load(int3(pixel, 0));
    if (depth == 0.0)
        return float2(1.0, 0.0);
    const float radius = view.ao.x;
    float3 ray;
    const float3 p = positionAt(float2(pixel) + 0.5, depth, size, ray);
    const float3 v = -normalize(ray);
    const float3 n = normalize(normalTexture.Load(int3(pixel, 0)).xyz);
    // The radius in pixels at this depth, at most half the picture's height.
    const float3 right = positionAt(float2(pixel) + float2(1.5, 0.5), depth, size) - p;
    const float pixelSize = length(right);
    // Two directions across the eye's direction, which the slices turn between. The turns are even around v, not on
    // the screen: away from the picture's centre a perspective view stretches the screen's angles.
    const float3 t1 = normalize(right - v * dot(right, v));
    const float3 t2 = cross(v, t1);
    const float4 clipAtP = mul(view.viewProj, float4(p, 1.0));
    // Not left out below a pixel: the texel's value is only right on average over the pattern, so a texel that gave
    // 1 outright would weigh its neighbours' turns wrongly. Its samples then fall beyond the radius and count as open.
    const float reach = min(radius / max(pixelSize, 1e-20), 0.5 * size.y);

    const uint k = uint((texel.x & 3) * 4 + (texel.y & 3));
    const float turn = float((k * 7u) & 15u) / 16.0 + view.ao.w;
    const float offset = float((k * 11u + 3u) & 15u) / 16.0;
    float visible = 0.0;
    for (int d = 0; d < kDirections; d++)
    {
        const float phi = (float(d) + frac(turn)) * kPi / float(kDirections);
        // The slice: the plane through v and `along`, and the direction its samples take on the screen.
        const float3 along = cos(phi) * t1 + sin(phi) * t2;
        const float4 clipAlong = mul(view.viewProj, float4(p + along * (4.0 * pixelSize), 1.0));
        const float2 ndcStep = clipAlong.xy / clipAlong.w - clipAtP.xy / clipAtP.w;
        const float2 dir = normalize(float2(ndcStep.x, -ndcStep.y) * size);
        const float3 across = along;
        const float3 axis = normalize(cross(along, v));
        const float3 projected = n - axis * dot(n, axis);
        const float projectedLength = length(projected) + 1e-6;
        // A sample lands on a whole pixel, a little out of the slice. It is moved back into it along the point's
        // tangent plane, so that a flat surface's samples lie on its horizon exactly; else the largest of them
        // would darken it, the more so the more it is seen edge on.
        const float3 alongTangent = axis - n * dot(n, axis);
        const float slide = 1.0 / max(projectedLength * projectedLength, 0.05);
        const float cosN = clamp(dot(projected, v) / projectedLength, -1.0, 1.0);
        const float angleN = sign(dot(across, projected)) * acos(cosN);
        float2 horizons;
        for (int side = 0; side < 2; side++)
        {
            const float sideSign = side == 0 ? 1.0 : -1.0;
            const float lowest = cos(angleN + sideSign * kPi * 0.5);
            float h = lowest;
            for (int j = 0; j < kSteps; j++)
            {
                const float t = (float(j) + offset) / float(kSteps);
                const float2 o = dir * sideSign * max(1.0, t * t * reach);
                const int2 at = int2(floor(float2(pixel) + 0.5 + o));
                if (any(at < int2(0)) || at.x >= int(width) || at.y >= int(height))
                    continue;
                const float atDepth = depthTexture.Load(int3(at, 0));
                if (atDepth == 0.0)
                    continue;
                float3 s = positionAt(float2(at) + 0.5, atDepth, size) - p;
                s -= alongTangent * (dot(s, axis) * slide);
                const float l = length(s);
                if (l < 1e-6)
                    continue;
                const float falloff = saturate(1.0 - (l / radius) * (l / radius));
                h = max(h, lerp(lowest, dot(s / l, v), falloff));
            }
            horizons[side] = h;
        }
        const float h0 = angleN + min(acos(clamp(horizons.x, -1.0, 1.0)) - angleN, kPi * 0.5);
        const float h1 = angleN + max(-acos(clamp(horizons.y, -1.0, 1.0)) - angleN, -kPi * 0.5);
        const float arc = 0.25 * (-cos(2.0 * h0 - angleN) + cosN + 2.0 * h0 * sin(angleN)) +
                          0.25 * (-cos(2.0 * h1 - angleN) + cosN + 2.0 * h1 * sin(angleN));
        visible += projectedLength * arc;
    }
    // Not clamped yet: a texel's two directions can sum above 1 on a tilted surface, and the blur's average over the
    // 4×4 pattern's turns is what comes to 1. ao_blur.slang clamps it.
    return float2(max(visible / float(kDirections), 0.0), depth);
}
