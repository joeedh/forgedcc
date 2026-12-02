// Storage textures, sample types and view dimensions in the reflection, and the top of a chain of
// imports served from memory (tests/gpu/test_gpu.cc, "reflection").
import chain_mid;

[format("rgba16f")]
WTexture2D<float4> written;
[format("r32f")]
RWTexture2D<float> scratch;
Texture2D<uint> ids;
TextureCube<float4> environment;
Texture2DArray<float4> layers;
SamplerState linear;

[shader("compute")]
[numthreads(8, 8, 1)]
void writeStorage(uint3 id: SV_DispatchThreadID)
{
    written.Store(id.xy, float4(midValue(), float(id.x), float(id.y), 1.0));
    scratch[id.xy] = scratch[id.xy] + 1.0;
}

[shader("fragment")]
float4 readAll(float4 position: SV_Position) : SV_Target
{
    const uint id = ids.Load(int3(int2(position.xy), 0));
    const float4 e = environment.Sample(linear, float3(0.0, 0.0, 1.0));
    const float4 l = layers.Sample(linear, float3(0.5, 0.5, 1.0));
    return e + l + float(id);
}
