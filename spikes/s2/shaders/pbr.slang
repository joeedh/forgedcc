// S2's PBR shading (strategy §8): metallic-roughness with GGX, a shadowed sun, a point light,
// image-based lighting from a prefiltered cube map and a BRDF lookup texture, and a tone map.
// The scene is analytic (a sphere resting on a plane) so that C++ can evaluate the same shading.
module pbr;

import brdf;

public struct Camera
{
    public float4x4 invViewProj; // clip to world
    public float3 position;
    public float exposure;
};

public struct Lights
{
    public float3 sunDirection; // towards the sun, unit
    public float sunIntensity;
    public float3 sunColor;
    public float envIntensity;
    public float3 pointPosition;
    public float pointIntensity;
    public float3 pointColor;
    public float envMaxMip;
    public float4x4 sunViewProj; // world to the shadow map's clip space
    public DepthTexture2D shadowMap;
    public SamplerComparisonState shadowSampler;
    public TextureCube environment;
    public Texture2D brdfLut;
    public SamplerState linearSampler;
};

public struct Material
{
    public float3 baseColor;
    public float metallic;
    public float roughness;
    public float3 padding;
};

// The scene: a unit sphere at the origin on the plane y = -1.
public static const float kPlaneY = -1.0;

public struct Hit
{
    public float t;
    public float3 position;
    public float3 normal;
    public bool found;
};

public Hit traceScene(float3 origin, float3 dir)
{
    Hit hit;
    hit.found = false;
    hit.t = 1e30;
    hit.position = float3(0.0);
    hit.normal = float3(0.0, 1.0, 0.0);
    float b = dot(origin, dir);
    float c = dot(origin, origin) - 1.0;
    float disc = b * b - c;
    if (disc >= 0.0)
    {
        float t = -b - sqrt(disc);
        if (t > 0.0)
        {
            hit.found = true;
            hit.t = t;
            hit.position = origin + t * dir;
            hit.normal = normalize(hit.position);
        }
    }
    if (abs(dir.y) > 1e-6)
    {
        float t = (kPlaneY - origin.y) / dir.y;
        if (t > 0.0 && t < hit.t)
        {
            hit.found = true;
            hit.t = t;
            hit.position = origin + t * dir;
            hit.normal = float3(0.0, 1.0, 0.0);
        }
    }
    return hit;
}

// 1 where the sun reaches `position`, 0 in shadow, from the shadow map.
public float sunVisibility(Lights lights, float3 position)
{
    float4 clip = mul(lights.sunViewProj, float4(position, 1.0));
    float3 ndc = clip.xyz / clip.w;
    float2 uv = float2(ndc.x * 0.5 + 0.5, 0.5 - ndc.y * 0.5);
    const float kBias = 0.002;
    return lights.shadowMap.SampleCmpLevelZero(lights.shadowSampler, uv, ndc.z - kBias);
}

float3 directLight(float3 n, float3 v, float3 l, float3 radiance, Material m)
{
    float NoL = saturate(dot(n, l));
    float3 f0 = lerp(float3(0.04), m.baseColor, m.metallic);
    BrdfTerms t = evalBrdf(n, v, l, m.roughness, f0);
    float3 specular = t.D * t.V * t.F;
    float3 diffuse = (1.0 - t.F) * (1.0 - m.metallic) * m.baseColor * t.diffuse;
    return (diffuse + specular) * radiance * NoL;
}

float3 ambientLight(Lights lights, float3 n, float3 v, Material m)
{
    float NoV = saturate(dot(n, v));
    float3 r = reflect(-v, n);
    float3 f0 = lerp(float3(0.04), m.baseColor, m.metallic);
    float mip = m.roughness * lights.envMaxMip;
    float3 prefiltered = lights.environment.SampleLevel(lights.linearSampler, r, mip).rgb;
    float3 irradiance = lights.environment.SampleLevel(lights.linearSampler, n, lights.envMaxMip).rgb;
    float2 ab = lights.brdfLut.SampleLevel(lights.linearSampler, float2(NoV, m.roughness), 0.0).rg;
    float3 specular = prefiltered * (f0 * ab.x + ab.y);
    float3 diffuse = irradiance * (1.0 - m.metallic) * m.baseColor;
    return (specular + diffuse) * lights.envIntensity;
}

// Linear radiance at a surface point seen from `eye`.
public float3 shade(Lights lights, Material m, float3 eye, float3 position, float3 n)
{
    float3 v = normalize(eye - position);
    float3 color = ambientLight(lights, n, v, m);
    float sun = sunVisibility(lights, position);
    color += sun * directLight(n, v, lights.sunDirection, lights.sunColor * lights.sunIntensity, m);
    float3 toPoint = lights.pointPosition - position;
    float d2 = dot(toPoint, toPoint);
    color += directLight(n, v, toPoint * rsqrt(d2), lights.pointColor * (lights.pointIntensity / d2), m);
    return color;
}

// Reinhard, per channel, after exposure.
public float3 toneMap(float3 radiance, float exposure)
{
    float3 x = radiance * exposure;
    return x / (1.0 + x);
}
