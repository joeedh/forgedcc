// The equirectangular environment into level 0 of a cube (C2 step 6), one texel a thread, written
// through a 2D-array view of the cube's six faces.
import sampling;

[[vk::binding(0, 0)]] Texture2D<float4> equirect;
[[vk::binding(1, 0)]] SamplerState equirectSampler; // linear; repeats across u, clamps along v
[[vk::binding(2, 0)]] [format("rgba16f")] WTexture2DArray<float4> cubeOut;
[[vk::binding(3, 0)]] ConstantBuffer<IblParams> params;

[shader("compute")]
[numthreads(8, 8, 1)]
void equirectToCube(uint3 id : SV_DispatchThreadID)
{
    uint size = uint(params.settings.x);
    if (id.x >= size || id.y >= size)
    {
        return;
    }
    float3 d = normalize(cubeDirection(id.z, (float2(id.xy) + 0.5) / float(size)));
    cubeOut.Store(id, float4(equirect.SampleLevel(equirectSampler, equirectUv(d), 0.0).rgb, 1.0));
}
