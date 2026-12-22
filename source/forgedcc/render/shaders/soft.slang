// Lights with a size in an accumulated frame (stage 6c of docs/plans/2026-12-17-renderer-pipeline-implementation.md,
// "What each sample adds"). Each sample draws such a light's cube from another point of its surface, p_s
// (render/lights/light_points.h), so a lookup says whether that point is visible. What a sample adds:
// - to the radiance, the formula's diffuse light less the light of p_s where it is blocked;
// - apart from it, the formula's highlight, and the highlight from p_s with and without what is in the way.
// The pass `combine` multiplies the mean of the formula's highlight by the ratio of the last two's sums. So the light
// without a shadow has no noise at all, and only a shadow's edge has some.
module soft;

import area;
import brdf;
import frame;
import lighting;

// The largest light a sample hands on: below the half float's largest value, 65504.
static const float kMostLight = 65000.0;

public struct SoftLight
{
    public float3 color;      // the diffuse light; below 0 where p_s is blocked
    public float3 formula;    // the highlight, as if nothing were in the way
    public float3 shadowed;   // the highlight from p_s where it is visible
    public float3 unshadowed; // and wherever it is
    public float2 seen;       // the visible share of the formula's highlight, and the whole
};

// Whether the point of the light that this sample stands on is visible, from 0 to 1: one tap of its cube.
public float sampleVisibility(LightData l, DepthTextureCubeArray cubes, SamplerComparisonState s, float3 position,
                              float3 normal)
{
    if (l.radiance.w < 0.0)
        return 1.0;
    CubeLookup c = cubeLookup(l, position, normal);
    return cubes.SampleCmpLevelZero(s, float4(c.direction, l.radiance.w), c.depth);
}

// What a surface of unit normal gets from the whole light, if all of it were at p_s, for a radiance of 1: the light's
// area as seen from the surface over the distance squared, times the cosine there. @p toward gets the unit direction.
// The distance squared is at least area / samples, the part one sample stands for. So the light is at most
// samples / π times the radiance on a surface that touches it.
float fromSample(LightData l, float3 position, float3 normal, float overSamples, out float3 toward)
{
    float3 d = l.shadowOrigin.xyz - position;
    float d2 = dot(d, d);
    toward = d * rsqrt(max(d2, 1e-30));
    float area;
    float facing; // the cosine at the light
    if (l.position.w == kLightSphere)
    {
        area = kPi * l.up.x * l.up.x;
        facing = 1.0;
        // Its centre (z = 2) counts as a disc that faces the surface, another point as a piece of the whole surface.
        if (l.up.y <= 1.0)
        {
            float across = sqrt(max(1.0 - l.up.y * l.up.y, 0.0));
            area *= 4.0;
            facing = saturate(-dot(toward, float3(across * cos(l.up.z), across * sin(l.up.z), l.up.y)));
        }
    }
    else
    {
        float3 away = cross(l.right.xyz, l.up.xyz);
        float size = length(away);
        area = (l.position.w == kLightDisc ? kPi : 4.0) * size;
        facing = saturate(dot(toward, away / max(size, 1e-30)));
    }
    return saturate(dot(normal, toward)) * facing * area / max(d2, max(area * overSamples, 1e-30));
}

// Surface @p s lit by the lights with a size that cast shadows, @p visible holding each light's p_s's visibility.
// shadeLit leaves these lights out when it is told that they come from here.
public SoftLight softLights(ViewData view, Texture2D<float4> lut, SamplerState linearClamp, Texture2D<float4> areaTable,
                            Surface s, float visible[kMaxPointLights])
{
    SoftLight r;
    r.color = float3(0.0);
    r.formula = float3(0.0);
    r.shadowed = float3(0.0);
    r.unshadowed = float3(0.0);
    r.seen = float2(0.0);
    float3 v = normalize(view.eye.xyz - s.position);
    float3 f0 = baseReflectance(s);
    float3 albedo = (1.0 - s.metallic) * s.diffuseColor;
    AreaLobe lobe = areaLobe(areaTable, linearClamp, s.normal, v, s.roughness);
    float2 ab = lut.SampleLevel(linearClamp, float2(saturate(abs(dot(s.normal, v))), s.roughness), 0.0).rg;
    float3 strength = (f0 * ab.x + ab.y) * s.specularShare;
    for (uint i = 0; i < view.counts.x; i++)
    {
        LightData l = view.points[i];
        if (!isSoft(l))
            continue;
        // A spot's cone is the centre's for both parts, as in shadeLit, so that in full shadow they cancel.
        float3 toLight = l.position.xyz - s.position;
        float cone = spotShare(l, toLight * rsqrt(max(dot(toLight, toLight), 1e-8)));
        if (cone <= 0.0)
            continue;
        AreaSum sum = lightSum(l, lobe, s.position, s.normal, s.roughness);
        float share = dot(sum.direction, s.normal);
        if (share <= 0.0)
            continue;
        float3 radiance = l.radiance.rgb * cone;
        float3 F = F_Schlick(saturate(dot(v, normalize(v + normalize(sum.direction)))), f0);
        float3 highlight = strength * sum.highlight * radiance;

        float3 toward;
        float3 light = radiance * fromSample(l, s.position, s.normal, view.shadow.z, toward);
        BrdfTerms t = evalBrdf(s.normal, v, toward, s.roughness, f0);
        float3 D = min((1.0 - t.F) * albedo * t.diffuse * light, kMostLight);
        float3 S = min(t.D * t.V * (t.F * s.specularShare) * light, kMostLight);
        r.color += (1.0 - F) * albedo * min(share, 1.0) * radiance - D * (1.0 - visible[i]);
        r.formula += highlight;
        r.shadowed += S * visible[i];
        r.unshadowed += S;
        float weight = highlight.x + highlight.y + highlight.z;
        r.seen += float2(weight * visible[i], weight);
    }
    return r;
}
