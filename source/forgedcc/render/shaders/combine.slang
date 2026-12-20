// The pass `combine` (stage 6c of docs/plans/2026-12-17-renderer-pipeline-implementation.md, "The passes"): the four
// sums of an accumulated frame with soft shadows as one radiance, the samples' mean, which the tone map reads. With
// shadows from the environment alone (stage 7) there is only the first sum, and the others are 1×1 stand-ins whose
// color is 0, inside and outside them.

struct PostData
{
    float4 settings; // as post.slang's; z: 1 / the samples
};

[[vk::binding(0, 0)]] Texture2D<float4> radiance;   // all light but the highlights of lights with a size that cast
[[vk::binding(1, 0)]] Texture2D<float4> formula;    // those highlights as if nothing were in the way
[[vk::binding(2, 0)]] Texture2D<float4> shadowed;   // the same from each sample's point, where it is visible;
                                                    // w: the share of the samples that are
[[vk::binding(3, 0)]] Texture2D<float4> unshadowed; // and wherever it is
[[vk::binding(4, 0)]] ConstantBuffer<PostData> post;

[shader("vertex")]
float4 fullscreenVertex(uint id : SV_VertexID) : SV_Position
{
    const float2 uv = float2(float((id << 1) & 2), float(id & 2));
    return float4(uv * 2.0 - 1.0, 0.0, 1.0);
}

[shader("fragment")]
float4 combineFragment(float4 position : SV_Position) : SV_Target
{
    const int3 p = int3(int2(position.xy), 0);
    const float4 color = radiance.Load(p);
    const float4 lit = shadowed.Load(p);
    const float3 all = unshadowed.Load(p).rgb;
    const float share = saturate(lit.w * post.settings.z);
    // Never above 1: what is visible was added to both sums.
    const float3 factor = select(all > 0.0, lit.rgb / max(all, float3(1e-30)), float3(share));
    const float3 mean = (color.rgb + formula.Load(p).rgb * factor) * post.settings.z;
    // One sample can be below 0, where the light it found blocked is more than the whole light's (litBy): a light
    // with a size's, or the environment's. The mean is cut here, once.
    return float4(clamp(mean, 0.0, 65000.0), color.a * post.settings.z);
}
