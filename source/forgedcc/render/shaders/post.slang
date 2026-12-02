// Post (C2, docs/plans/2026-12-01-c2-offscreen-pbr.md, "The frame", 4): exposure and a tone map
// into floats kept for tests, and the same encoded as sRGB for the PNG.

struct PostData
{
    float4 settings; // x: exposure; y: the tone map (0 Reinhard)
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
    float3 mapped = reinhard(radiance * post.settings.x);
    PostOut o;
    o.toneMapped = float4(mapped, 1.0);
    o.display = float4(encodeSrgb(mapped), 1.0);
    return o;
}
