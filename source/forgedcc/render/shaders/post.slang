// Post (C2, docs/plans/2026-12-01-c2-offscreen-pbr.md, "The frame", 4): exposure and a tone map
// into floats kept for tests, and the same encoded as sRGB for the PNG.

struct PostData
{
    float4 settings; // x: exposure, over the samples; y: the tone map (0 Reinhard, 1 ACES, 2 plain: clipped);
                     // z: 1 / the samples accumulated (stage 5), 1 for a single frame;
                     // w: 0, or with a transparent background (stage 6d) what makes hdr's alpha the pixel's coverage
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

// With a transparent background hdr holds the surfaces' light times the share of the pixel they cover, and that share
// in its alpha. The color is divided by it, so the picture has straight alpha. Where the 8-bit alpha would be 0 the
// color is 0 too, which also keeps the divisor away from 0.
PostOut toneMap(float4 position)
{
    const float4 radiance = hdr.Load(int3(int2(position.xy), 0));
    float3 exposed = radiance.rgb * post.settings.x;
    float coverage = 1.0;
    if (post.settings.w != 0.0)
    {
        coverage = saturate(radiance.a * post.settings.w);
        if (coverage < 0.5 / 255.0)
        {
            PostOut none;
            none.toneMapped = float4(0.0);
            none.display = float4(0.0);
            return none;
        }
        exposed /= coverage;
    }
    float3 mapped = post.settings.y == 1.0 ? aces(exposed) : post.settings.y == 2.0 ? saturate(exposed) : reinhard(exposed);
    PostOut o;
    o.toneMapped = float4(mapped, coverage);
    o.display = float4(encodeSrgb(mapped), coverage);
    return o;
}

[shader("fragment")]
PostOut toneMapFragment(float4 position : SV_Position)
{
    return toneMap(position);
}

// The same with back faces marked (stage 2b): pure magenta, which the tone map doesn't touch, where the back-face
// mask is set in a whole 2×2 square around the pixel. A single pixel or a line one pixel wide is a crack between
// front faces (at a T-junction, say), not a back face (experiment B1). render/output/readable.h counts the same.
[[vk::binding(2, 0)]] Texture2D<uint> backMask;

bool maskAt(int2 p, int2 size)
{
    return all(p >= 0) && all(p < size) && backMask.Load(int3(p, 0)) != 0;
}

bool inMarkedSquare(int2 p)
{
    uint w, h;
    backMask.GetDimensions(w, h);
    const int2 size = int2(int(w), int(h));
    for (int dy = -1; dy <= 0; dy++)
    {
        for (int dx = -1; dx <= 0; dx++)
        {
            const int2 c = p + int2(dx, dy);
            if (maskAt(c, size) && maskAt(c + int2(1, 0), size) && maskAt(c + int2(0, 1), size) &&
                maskAt(c + int2(1, 1), size))
            {
                return true;
            }
        }
    }
    return false;
}

[shader("fragment")]
PostOut toneMapMarkedFragment(float4 position : SV_Position)
{
    PostOut o = toneMap(position);
    if (inMarkedSquare(int2(position.xy)))
    {
        o.toneMapped = float4(1.0, 0.0, 1.0, 1.0);
        o.display = float4(1.0, 0.0, 1.0, 1.0);
    }
    return o;
}

// The same with lines (stage 3b): the tone-mapped color times the pass `lines`' factor, clipped, then encoded; and the
// back faces marked as above. Without back faces marked, a 1×1 zero mask is bound. The background's factor is 1.
[[vk::binding(3, 0)]] Texture2D<float> factorTexture;

[shader("fragment")]
PostOut toneMapLinesFragment(float4 position : SV_Position)
{
    PostOut o = toneMap(position);
    // Accumulated (stage 5): the sum of the samples' factors, times 1 / the samples. With one sample, times 1.
    float factor = factorTexture.Load(int3(int2(position.xy), 0)) * post.settings.z;
    const float coverage = o.toneMapped.a;
    // Transparent and accumulated (stage 6d): the samples that show the background had the factor 1. Without them it
    // is the surfaces' own, else lines would fade where the picture does.
    if (post.settings.w != 0.0 && post.settings.z < 1.0 && coverage > 0.0)
        factor = max(0.0, (factor - (1.0 - coverage)) / coverage);
    const float3 mapped = saturate(o.toneMapped.rgb * factor);
    o.toneMapped = float4(mapped, coverage);
    o.display = float4(encodeSrgb(mapped), coverage);
    if (inMarkedSquare(int2(position.xy)))
    {
        o.toneMapped = float4(1.0, 0.0, 1.0, 1.0);
        o.display = float4(1.0, 0.0, 1.0, 1.0);
    }
    return o;
}
