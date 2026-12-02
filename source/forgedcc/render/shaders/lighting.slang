// The fixed material's shading: a shadowed sun, point lights and the environment by the split sum
// (C2, docs/plans/2026-12-01-c2-offscreen-pbr.md). The renderer's tests evaluate the same
// formulas in C++ (tests/render/reference.cc), so a change here changes them too.
module lighting;

import brdf;
import frame;

public struct Surface
{
    public float3 position; // relative to the camera's origin
    public float3 normal;   // unit
    public float3 baseColor;
    public float metallic;
    public float roughness;
    public float3 emission;
};

float3 baseReflectance(Surface s)
{
    return lerp(float3(0.04), s.baseColor, s.metallic);
}

// Radiance reflected towards v from light arriving along l (towards the light).
public float3 directLight(Surface s, float3 v, float3 l, float3 radiance)
{
    float NoL = saturate(dot(s.normal, l));
    BrdfTerms t = evalBrdf(s.normal, v, l, s.roughness, baseReflectance(s));
    float3 specular = t.D * t.V * t.F;
    float3 diffuse = (1.0 - t.F) * (1.0 - s.metallic) * s.baseColor * t.diffuse;
    return (diffuse + specular) * radiance * NoL;
}

// The environment by the split sum. A constant environment's prefiltered radiance and irradiance
// are both the constant (step 6 adds the cube and the harmonics).
public float3 environmentLight(ViewData view, Texture2D<float4> lut, SamplerState linearClamp, Surface s, float3 v)
{
    float NoV = saturate(dot(s.normal, v));
    float2 ab = lut.SampleLevel(linearClamp, float2(NoV, s.roughness), 0.0).rg;
    float3 radiance = view.environment.rgb;
    float3 specular = radiance * (baseReflectance(s) * ab.x + ab.y);
    float3 diffuse = radiance * (1.0 - s.metallic) * s.baseColor;
    return specular + diffuse;
}

// How much of the sun reaches a point, from 0 to 1: 3×3 taps a texel apart, each a bilinear
// comparison, so the filter reaches 2 texels. A tap passes where the point is at least as near the
// sun as what the map holds there (reversed depth); the pipeline's bias keeps surfaces off themselves.
public float sunVisibility(ViewData view, DepthTexture2D shadowMap, SamplerComparisonState shadowSampler,
                           float3 position)
{
    if (view.shadow.x == 0.0)
        return 1.0;
    float4 p = mul(view.shadowViewProj, float4(position, 1.0));
    float2 uv = float2(p.x * 0.5 + 0.5, 0.5 - p.y * 0.5);
    float texel = view.shadow.y;
    float sum = 0.0;
    for (int j = -1; j <= 1; j++)
    {
        for (int i = -1; i <= 1; i++)
            sum += shadowMap.SampleCmpLevelZero(shadowSampler, uv + float2(i, j) * texel, p.z);
    }
    return sum / 9.0;
}

// The radiance leaving the surface towards the eye.
public float3 shade(ViewData view, Texture2D<float4> lut, SamplerState linearClamp, DepthTexture2D shadowMap,
                    SamplerComparisonState shadowSampler, Surface s)
{
    float3 v = normalize(view.eye.xyz - s.position);
    float3 color = s.emission + environmentLight(view, lut, linearClamp, s, v);
    float sun = sunVisibility(view, shadowMap, shadowSampler, s.position);
    color += directLight(s, v, view.sunToward.xyz, view.sunRadiance.rgb * sun);
    for (uint i = 0; i < view.counts.x; i++)
    {
        float3 toLight = view.points[i].position.xyz - s.position;
        float d2 = max(dot(toLight, toLight), 1e-8);
        color += directLight(s, v, toLight * rsqrt(d2), view.points[i].radiance.rgb / d2);
    }
    return color;
}
