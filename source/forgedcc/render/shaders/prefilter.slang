// One level of the GGX-prefiltered cube (C2 step 6): for each texel's direction n, with the view and
// the reflection both along n (the split sum's assumption), the mean of the environment over GGX
// samples weighted by n.l. Each sample reads the source cube at the mip whose texel covers the sample's
// share of the lobe (filtered importance sampling, Křivánek and Colbert), so a fixed count stays smooth.
import brdf;
import sampling;

[[vk::binding(0, 0)]] TextureCube<float4> source;
[[vk::binding(1, 0)]] SamplerState sourceSampler; // linear, between mips too
[[vk::binding(2, 0)]] [format("rgba16f")] WTexture2DArray<float4> prefilteredOut;
[[vk::binding(3, 0)]] ConstantBuffer<IblParams> params;

[shader("compute")]
[numthreads(8, 8, 1)]
void prefilterCube(uint3 id : SV_DispatchThreadID)
{
    uint size = uint(params.settings.x);
    if (id.x >= size || id.y >= size)
    {
        return;
    }
    float3 n = normalize(cubeDirection(id.z, (float2(id.xy) + 0.5) / float(size)));
    float3x3 frame = frameAround(n);
    float alpha = roughnessToAlpha(params.settings.y);
    float sourceSize = params.settings.z;
    uint samples = uint(params.settings.w);
    float texelSolidAngle = 4.0 * kPi / (6.0 * sourceSize * sourceSize);
    float3 sum = float3(0.0);
    float weight = 0.0;
    for (uint i = 0; i < samples; i++)
    {
        float2 xi = float2((float(i) + 0.5) / float(samples), radicalInverse(i));
        float3 h = sampleGgx(xi, alpha);
        float3 hw = mul(h, frame);
        float3 l = 2.0 * h.z * hw - n;
        float NoL = dot(n, l);
        if (NoL > 0.0)
        {
            // With v = n, the pdf of l is D (n.h) / (4 v.h) = D / 4.
            float pdf = D_GGX(h.z, h.x * h.x + h.y * h.y, alpha) * 0.25;
            float lod = max(0.5 * log2(1.0 / (float(samples) * pdf * texelSolidAngle)) + 1.0, 0.0);
            sum += source.SampleLevel(sourceSampler, l, lod).rgb * NoL;
            weight += NoL;
        }
    }
    prefilteredOut.Store(id, float4(sum / max(weight, 1e-8), 1.0));
}
