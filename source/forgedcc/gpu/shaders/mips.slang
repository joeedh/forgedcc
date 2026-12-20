// Mips made by a render pass per level (gpu/textures.h): each texel of a level is the mean of the part
// of the level above that it covers, read with Load, so formats that don't filter work too. With an even
// size that is 2 texels along the axis; with an odd one, 2 whole ones' worth spread over 3, weighted by
// how much of each is covered. So a level's mean is its image's at every size.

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

// The weights of texels 2p, 2p + 1 and 2p + 2 along an axis of `size` texels.
float3 weightsOf(int size, int p)
{
    if ((size & 1) == 0 || size == 1)
    {
        return float3(0.5, 0.5, 0.0);
    }
    const int covered = size / 2;
    return float3(float(covered - p), float(covered), float(p + 1)) / float(size);
}

[shader("fragment")]
float4 mipFragment(float4 position: SV_Position) : SV_Target
{
    uint width, height;
    source.GetDimensions(width, height);
    const int2 last = int2(int(width), int(height)) - 1;
    const int2 p = int2(position.xy) * 2;
    if (((width & 1) != 0 && width != 1) || ((height & 1) != 0 && height != 1))
    {
        const float3 wx = weightsOf(int(width), p.x / 2);
        const float3 wy = weightsOf(int(height), p.y / 2);
        float4 mean = float4(0.0);
        for (int y = 0; y < 3; y++)
        {
            for (int x = 0; x < 3; x++)
            {
                mean += wx[x] * wy[y] * source.Load(int3(min(p + int2(x, y), last), 0));
            }
        }
        return mean;
    }
    float4 sum = source.Load(int3(min(p, last), 0));
    sum += source.Load(int3(min(p + int2(1, 0), last), 0));
    sum += source.Load(int3(min(p + int2(0, 1), last), 0));
    sum += source.Load(int3(min(p + int2(1, 1), last), 0));
    return sum * 0.25;
}
