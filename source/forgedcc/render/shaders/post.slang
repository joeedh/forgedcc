// Post (C2, docs/plans/2026-12-01-c2-offscreen-pbr.md, "The frame", 4): exposure and a tone map
// into floats kept for tests, and the same encoded as sRGB for the PNG.

struct PostData
{
    float4 settings; // x: exposure; y: the tone map (0 Reinhard, 1 ACES)
};

[[vk::binding(0, 0)]] Texture2D<float4> hdr;
[[vk::binding(1, 0)]] ConstantBuffer<PostData> post;

[shader("vertex")]
float4 fullscreenVertex(uint id : SV_VertexID) : SV_Position
{
    const float2 uv = float2(float((id << 1) & 2), float(id & 2));
    return float4(uv * 2.0 - 1.0, 0.0, 1.0);
}

// Reinhard, per channel.
float3 reinhard(float3 x)
{
    return x / (1.0 + x);
}

// ACES fitted (Stephen Hill): sRGB into the RRT's space, the RRT and ODT's fitted curve, and back.
// The matrices are written row by row and applied as mul(M, v).
float3 aces(float3 x)
{
    const float3x3 toRrt = float3x3(0.59719, 0.35458, 0.04823,
                                    0.07600, 0.90834, 0.01566,
                                    0.02840, 0.13383, 0.83777);
    const float3x3 fromOdt = float3x3(1.60475, -0.53108, -0.07367,
                                      -0.10208, 1.10813, -0.00605,
                                      -0.00327, -0.07276, 1.07602);
    float3 v = mul(toRrt, x);
    v = (v * (v + 0.0245786) - 0.000090537) / (v * (0.983729 * v + 0.4329510) + 0.238081);
    return saturate(mul(fromOdt, v));
}

float3 encodeSrgb(float3 c)
{
    c = saturate(c);
    float3 low = c * 12.92;
    float3 high = 1.055 * pow(c, float3(1.0 / 2.4)) - 0.055;
    return select(c <= 0.0031308, low, high);
}

struct PostOut
{
    float4 toneMapped : SV_Target0;
    float4 display : SV_Target1;
};

[shader("fragment")]
PostOut toneMapFragment(float4 position : SV_Position)
{
    float3 radiance = hdr.Load(int3(int2(position.xy), 0)).rgb;
    float3 exposed = radiance * post.settings.x;
    float3 mapped = post.settings.y == 1.0 ? aces(exposed) : reinhard(exposed);
    PostOut o;
    o.toneMapped = float4(mapped, 1.0);
    o.display = float4(encodeSrgb(mapped), 1.0);
    return o;
}
