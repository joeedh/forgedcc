// Mips made by a render pass per level (gpu/textures.h): each texel of a level is the mean of the
// 2x2 texels under it in the level above, read with Load, so formats that don't filter work too.
// On an odd edge the last texel is read twice: exact means for sizes that are powers of two only.

Texture2D<float4> source;

struct VertexOut
{
    float4 position : SV_Position;
};

// One triangle covering the target.
[shader("vertex")]
VertexOut mipVertex(uint id: SV_VertexID)
{
    const float2 uv = float2(float((id << 1) & 2), float(id & 2));
    VertexOut o;
    o.position = float4(uv * 2.0 - 1.0, 0.0, 1.0);
    return o;
}

[shader("fragment")]
float4 mipFragment(float4 position: SV_Position) : SV_Target
{
    uint width, height;
    source.GetDimensions(width, height);
    const int2 last = int2(int(width), int(height)) - 1;
    const int2 p = int2(position.xy) * 2;
    float4 sum = source.Load(int3(min(p, last), 0));
    sum += source.Load(int3(min(p + int2(1, 0), last), 0));
    sum += source.Load(int3(min(p + int2(0, 1), last), 0));
    sum += source.Load(int3(min(p + int2(1, 1), last), 0));
    return sum * 0.25;
}
