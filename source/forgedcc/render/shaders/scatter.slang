// The pass scatter_blur (docs/plans/2026-12-21-subsurface-scattering.md, "The two passes"): the light that
// scatter_light drew, spread over Burley's profile along each surface, added to the picture's radiance.
//
// For each pixel with weight a > 0 the light and distances are read per unit of weight (rgb / a), the taps go on a
// disc in the surface's tangent plane, a third drawn from each channel's profile, and each tap is weighted for all
// three channels by the mix of the three densities, so the estimate holds for every channel:
//     R(r) = (e^(-r/d) + e^(-r/3d)) / (8π d r),   w_c = R_c(r) / ((R_r(r) + R_g(r) + R_b(r)) / 3).
// The accepted taps' weights are normalized per channel. The result is times the centre's a (the coverage times the
// weight), or with the base color after the blur (view.scatter.y), times the centre's tint, w times the color.
// Taps are left out on another object or another copy, off the picture, where nothing scatters, on a marked back face,
// and where the depth is off the tangent plane by more than half the tap's radius. B13 and B14 measured this blur.
import frame;

// The profile's radius over d at share u of its light, at u = i / 1023 · kTopShare: r / d solves
// 1 − e^(−x) / 4 − 3 e^(−x/3) / 4 = u. Made once by the renderer (passes/scatter.cc).
struct ScatterTable
{
    float4 radii[256];
};

[[vk::binding(0, 0)]] ConstantBuffer<ViewData> view;
[[vk::binding(1, 0)]] ConstantBuffer<ScatterTable> table;
[[vk::binding(2, 0)]] Texture2D<float4> lightTexture; // rgb: the light that scatters, times a; a: the weight
[[vk::binding(3, 0)]] Texture2D<float4> shapeTexture; // rgb: d in pixels at the surface's depth, times a
[[vk::binding(4, 0)]] Texture2D<float4> tintTexture;  // rgb: the base color times a; lightTexture when not used
[[vk::binding(5, 0)]] Texture2D<float> depthTexture;  // the prepass's linear depth
[[vk::binding(6, 0)]] Texture2D<float4> normalTexture;
[[vk::binding(7, 0)]] Texture2D<uint> idTexture;
[[vk::binding(8, 0)]] Texture2D<uint> backMask;       // a 1×1 stand-in without marked back faces
[[vk::binding(9, 0)]] Texture2D<uint> copyTexture;    // which copy, 0 for none; a 1×1 stand-in without copies

static const float kTopShare = 0.9995;
static const float kPi = 3.14159265358979;
static const float kGoldenAngle = 2.39996323;

[shader("vertex")]
float4 fullscreenVertex(uint id : SV_VertexID) : SV_Position
{
    const float2 uv = float2(float((id << 1) & 2), float(id & 2));
    return float4(uv * 2.0 - 1.0, 0.0, 1.0);
}

float radiusOver(float share)
{
    float x = min(clamp(share, 0.0, 1.0) / kTopShare, 1.0) * 1023.0;
    int i = min(int(x), 1022);
    float a = table.radii[i >> 2][i & 3];
    float b = table.radii[(i + 1) >> 2][(i + 1) & 3];
    return lerp(a, b, x - float(i));
}

float burley(float r, float d)
{
    return (exp(-r / d) + exp(-r / (3.0 * d))) / (8.0 * kPi * d * max(r, 1e-4 * d));
}

// As ao.slang has it: the point at linear depth @p depth on the ray through @p pixel, and that ray.
float3 positionAt(float2 pixel, float depth, float2 size, out float3 start, out float3 ray)
{
    float2 ndc = float2(pixel.x / size.x * 2.0 - 1.0, 1.0 - pixel.y / size.y * 2.0);
    float4 a = mul(view.invViewProj, float4(ndc, 1.0, 1.0));
    float4 b = mul(view.invViewProj, float4(ndc, 0.5, 1.0));
    start = a.xyz / a.w;
    ray = b.xyz / b.w - start;
    return start + ray * ((depth - dot(start, view.forward.xyz)) / dot(ray, view.forward.xyz));
}

float2 pixelOf(float3 p, float2 size)
{
    float4 c = mul(view.viewProj, float4(p, 1.0));
    float2 ndc = c.xy / c.w;
    return float2((ndc.x * 0.5 + 0.5) * size.x, (0.5 - ndc.y * 0.5) * size.y);
}

float hashOf(uint2 p)
{
    uint h = p.x * 1973u + p.y * 9277u + 26699u;
    h = (h ^ (h >> 13u)) * 1274126177u;
    h = h ^ (h >> 16u);
    return float(h & 0xffffffu) / 16777216.0;
}

[shader("fragment")]
float4 scatterBlurFragment(float4 position : SV_Position) : SV_Target
{
    int2 p = int2(position.xy);
    float4 centre = lightTexture.Load(int3(p, 0));
    // Not discard: WARP runs a discarded pixel on through the loop (B12). The blend adds nothing.
    if (centre.a <= 0.0)
        return float4(0.0);
    uint width, height;
    depthTexture.GetDimensions(width, height);
    float2 size = float2(float(width), float(height));
    uint maskWidth, maskHeight;
    backMask.GetDimensions(maskWidth, maskHeight);
    bool masked = maskWidth == width && maskHeight == height;
    uint copyWidth, copyHeight;
    copyTexture.GetDimensions(copyWidth, copyHeight);
    bool copies = copyWidth == width && copyHeight == height;
    uint copy = copies ? copyTexture.Load(int3(p, 0)) : 0;

    float3 own = centre.rgb / centre.a;
    float depth = depthTexture.Load(int3(p, 0));
    float pixel = view.scatterPixel.x * depth + view.scatterPixel.y;
    float3 d = max(shapeTexture.Load(int3(p, 0)).rgb / centre.a, float3(1e-6)) * pixel;
    float3 n = normalize(normalTexture.Load(int3(p, 0)).xyz);
    uint id = idTexture.Load(int3(p, 0));
    float3 start, ray;
    float3 c = positionAt(position.xy, depth, size, start, ray);
    float3 other = abs(n.x) > 0.9 ? float3(0.0, 1.0, 0.0) : float3(1.0, 0.0, 0.0);
    float3 t = normalize(cross(n, other));
    float3 b = cross(n, t);
    float spin = hashOf(uint2(p)) * 2.0 * kPi + view.scatter.w;
    // In an accumulated frame each pixel moves the sample's offset by its own amount: one offset for all pixels would
    // integrate the profile's tail with as many points as samples, a smooth error near edges rather than noise.
    float offset = view.scatterPixel.w != 0.0 ? frac(view.scatter.z + hashOf(uint2(p.y + 7919, p.x + 104729))) :
                                                view.scatter.z;

    // Each channel's share of the taps: tap k is channel k % 3, the j-th of its channel, at share (j + offset) / count.
    uint taps = uint(view.scatterPixel.z);
    uint counts[3] = { (taps + 2u) / 3u, (taps + 1u) / 3u, taps / 3u };
    float3 sum = float3(0.0);
    float3 weights = float3(0.0);
    for (uint k = 0; k < taps; k++)
    {
        uint channel = k % 3u;
        float share = (float(k / 3u) + offset) / float(max(counts[channel], 1u));
        float r = radiusOver(share) * d[channel];
        float angle = spin + float(k) * kGoldenAngle;
        float2 q = pixelOf(c + r * (cos(angle) * t + sin(angle) * b), size);
        int2 qi = int2(floor(q));
        if (any(qi < int2(0)) || any(qi >= int2(size)))
            continue;
        float4 tap = lightTexture.Load(int3(qi, 0));
        if (tap.a <= 0.0 || idTexture.Load(int3(qi, 0)) != id)
            continue;
        if (masked && backMask.Load(int3(qi, 0)) != 0)
            continue;
        if (copies && copyTexture.Load(int3(qi, 0)) != copy)
            continue;
        // The centre's tangent plane's depth on the ray through the tap's pixel centre.
        float3 tapStart, tapRay;
        positionAt(float2(qi) + 0.5, depth, size, tapStart, tapRay);
        float along = dot(n, tapRay);
        float expected = abs(along) > 1e-12 ?
                         dot(tapStart + tapRay * (dot(n, c - tapStart) / along), view.forward.xyz) : 1e30;
        if (abs(depthTexture.Load(int3(qi, 0)) - expected) > 0.5 * r)
            continue;
        float3 density = float3(burley(r, d.x), burley(r, d.y), burley(r, d.z));
        float3 w = density / max((density.x + density.y + density.z) / 3.0, 1e-30);
        sum += w * tap.rgb / tap.a;
        weights += w;
    }
    float3 result = float3(weights.x > 0.0 ? sum.x / weights.x : own.x, weights.y > 0.0 ? sum.y / weights.y : own.y,
                           weights.z > 0.0 ? sum.z / weights.z : own.z);
    // A channel whose d is under half a pixel isn't blurred.
    for (int k = 0; k < 3; k++)
        result[k] = d[k] < 0.5 * pixel ? own[k] : result[k];
    if (view.scatter.y != 0.0)
        return float4(result * tintTexture.Load(int3(p, 0)).rgb, 0.0);
    return float4(result * centre.a, 0.0);
}
