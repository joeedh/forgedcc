// Shared by image-based lighting's compute shaders (C2 step 6, docs/plans/2026-12-01-c2-offscreen-pbr.md):
// low-discrepancy samples, GGX importance sampling, and the directions of a cube's texels and of an
// equirectangular image's (render/environment.h has the conventions; z is up).
module sampling;

import brdf;

// What a compute pass of image-based lighting is told.
public struct IblParams
{
    // x: the target face's size in texels; y: the roughness of the level written; z: the source cube's
    // face size in texels; w: the number of samples.
    public float4 settings;
};

public float radicalInverse(uint bits)
{
    bits = (bits << 16u) | (bits >> 16u);
    bits = ((bits & 0x55555555u) << 1u) | ((bits & 0xAAAAAAAAu) >> 1u);
    bits = ((bits & 0x33333333u) << 2u) | ((bits & 0xCCCCCCCCu) >> 2u);
    bits = ((bits & 0x0F0F0F0Fu) << 4u) | ((bits & 0xF0F0F0F0u) >> 4u);
    bits = ((bits & 0x00FF00FFu) << 8u) | ((bits & 0xFF00FF00u) >> 8u);
    return float(bits) * 2.3283064365386963e-10;
}

// A half vector around +z, distributed as D(h) (n.h).
public float3 sampleGgx(float2 xi, float alpha)
{
    float phi = 2.0 * kPi * xi.x;
    float cosTheta = sqrt((1.0 - xi.y) / (1.0 + (alpha * alpha - 1.0) * xi.y));
    float sinTheta = sqrt(1.0 - cosTheta * cosTheta);
    return float3(sinTheta * cos(phi), sinTheta * sin(phi), cosTheta);
}

// The direction (not unit) through (u, v) in [0, 1]² of cube face `face` (+x, −x, +y, −y, +z, −z), as
// WebGPU's cube sampling reads it: u runs across the face and v down it.
public float3 cubeDirection(uint face, float2 uv)
{
    float2 p = uv * 2.0 - 1.0;
    switch (face)
    {
    case 0: return float3(1.0, -p.y, -p.x);
    case 1: return float3(-1.0, -p.y, p.x);
    case 2: return float3(p.x, 1.0, p.y);
    case 3: return float3(p.x, -1.0, -p.y);
    case 4: return float3(p.x, -p.y, 1.0);
    default: return float3(-p.x, -p.y, -1.0);
    }
}

// Where unit d falls in an equirectangular image: u across from −x through +y, v down from +z.
public float2 equirectUv(float3 d)
{
    return float2(0.5 + atan2(d.y, d.x) / (2.0 * kPi), acos(clamp(d.z, -1.0, 1.0)) / kPi);
}

// An orthonormal frame around unit n, as the C++ tests build it: x, y, then n.
public float3x3 frameAround(float3 n)
{
    float3 up = abs(n.z) < 0.999 ? float3(0.0, 0.0, 1.0) : float3(1.0, 0.0, 0.0);
    float3 x = normalize(cross(up, n));
    float3 y = cross(n, x);
    return float3x3(x, y, n);
}
