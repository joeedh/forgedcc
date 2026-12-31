// The fixed material's shading: a shadowed sun, up to 16 other lights and the environment by the split sum
// (C2, docs/plans/2026-12-01-c2-offscreen-pbr.md). The renderer's tests evaluate the same
// formulas in C++ (tests/render/reference.cc), so a change here changes them too.
module lighting;

import area;
import brdf;
import frame;

public struct Surface
{
    public float3 position; // relative to the camera's origin
    public float3 normal;   // unit: what the light falls on
    // With `bent`, `normal` is a network's (relief.slang), and `own` is the surface's own. `bent` is a constant in each
    // program's text, so the rules for such normals cost other programs nothing. One that doesn't set it has false.
    public float3 own;
    public bool bent;
    public float3 baseColor;
    public float metallic;
    public float roughness;
    public float3 emission;
    // 0 to 1: the share of the diffuse light that scatters (docs/plans/2026-12-21-subsurface-scattering.md).
    public float subsurface;
    // Burley's d for each channel, relative to the camera's origin's units (metres), at least 1 µm.
    public float3 scatterDistance;
    // What the diffuse light is drawn with in this pass: baseColor, less the share that scatters when the main pass
    // leaves it out, or the share alone in the pass scatter_light. litBy sets it.
    public float3 diffuseColor;
    // 1, or 0 in the pass scatter_light, which draws no highlight. litBy sets it.
    public float specularShare;
};

// Burley's d from Subsurface Radius and Subsurface Scale: their product over 4π, which matches Cycles'
// Christensen-Burley in every channel and for any base color (B17), and at least 1 µm. render/world.h does the same.
public float3 scatterDistanceOf(float3 radius, float scale)
{
    return max(max(radius, float3(0.0)) * (max(scale, 0.0) * (1.0 / (4.0 * kPi))), float3(1e-6));
}

public float3 baseReflectance(Surface s)
{
    return lerp(float3(0.04), s.baseColor, s.metallic);
}

// How much of the light along unit @p l reaches relief on surface @p s, from 0 to 1: none from behind the real surface or
// the relief, and near the horizon it fades, where a hard edge would show (Chiang, Li and Burley, "Taming the Shadow
// Terminator", 2019). Exactly 1 where the two normals are the same.
public float aboveHorizon(Surface s, float3 l)
{
    float own = dot(s.own, l);
    float relief = dot(s.normal, l);
    if (!(own > 0.0 && relief > 0.0))
        return 0.0;
    float g = saturate(own / (relief * max(dot(s.own, s.normal), 1e-4)));
    return g + g * g - g * g * g;
}

// Radiance reflected towards v from light arriving along l (towards the light).
public float3 directLight(Surface s, float3 v, float3 l, float3 radiance)
{
    if (s.bent)
        radiance *= aboveHorizon(s, l);
    float NoL = saturate(dot(s.normal, l));
    BrdfTerms t = evalBrdf(s.normal, v, l, s.roughness, baseReflectance(s));
    float3 specular = t.D * t.V * (t.F * s.specularShare);
    float3 diffuse = (1.0 - t.F) * (1.0 - s.metallic) * s.diffuseColor * t.diffuse;
    return (diffuse + specular) * radiance * NoL;
}

// The irradiance on a surface facing unit n, from nine harmonics (render/environment.h's basis).
public float3 irradiance(ViewData view, float3 n)
{
    float3 e = view.irradiance[0].rgb * 0.28209479177387814;
    e += view.irradiance[1].rgb * (0.48860251190291992 * n.y);
    e += view.irradiance[2].rgb * (0.48860251190291992 * n.z);
    e += view.irradiance[3].rgb * (0.48860251190291992 * n.x);
    e += view.irradiance[4].rgb * (1.0925484305920792 * n.x * n.y);
    e += view.irradiance[5].rgb * (1.0925484305920792 * n.y * n.z);
    e += view.irradiance[6].rgb * (0.31539156525252005 * (3.0 * n.z * n.z - 1.0));
    e += view.irradiance[7].rgb * (1.0925484305920792 * n.x * n.z);
    e += view.irradiance[8].rgb * (0.54627421529603959 * (n.x * n.x - n.y * n.y));
    return max(e, float3(0.0));
}

// How much of the environment's highlight AO @p ao leaves: Lagarde and de Rousiers' estimate ("Moving Frostbite
// to physically based rendering", 2014), with α the roughness squared.
public float specularOcclusion(float NoV, float ao, float roughness)
{
    return saturate(pow(NoV + ao, exp2(-16.0 * roughness * roughness - 1.0)) - 1.0 + ao);
}

// The environment by the split sum: the prefiltered cube's level for the roughness, along the
// reflection, and the irradiance through Lambert. With @p occluded, AO @p ao darkens the highlight by
// specularOcclusion, and the diffuse part unless @p mapped: then shadow maps darken that (blockedEnvironment). With
// @p bounced, the diffuse light is @p gathered's, which has its shadows (gathered.slang), the highlight is multiplied by
// the share of the environment's light that arrives, and the rest of the light is reflected too, without an image of
// where it comes from: else metal in a room lit by a lamp is black.
public float3 environmentLight(ViewData view, Texture2D<float4> lut, SamplerState linearClamp,
                               TextureCube<float4> specularCube, Surface s, float3 v, float ao, bool occluded,
                               bool mapped, bool bounced, float4 gathered)
{
    float NoV = saturate(dot(s.normal, v));
    float2 ab = lut.SampleLevel(linearClamp, float2(NoV, s.roughness), 0.0).rg;
    float3 r = reflect(-v, s.normal);
    float3 radiance = specularCube.SampleLevel(linearClamp, r, s.roughness * view.environment.y).rgb;
    float3 reflects = (baseReflectance(s) * ab.x + ab.y) * s.specularShare;
    float3 specular = radiance * view.environment.x * reflects;
    if (s.bent)
    {
        // A reflection that points below the real surface shows less, the farther below.
        float below = 1.0 + min(dot(r, s.own), 0.0);
        specular *= below * below;
    }
    float3 arriving = irradiance(view, s.normal);
    float3 around = float3(0.0);
    if (bounced)
    {
        // What didn't come from the environment, as if the surroundings shone evenly.
        float3 found = s.bent ? irradiance(view, s.own) : arriving;
        around = max(gathered.rgb - gathered.a * found, float3(0.0)) * (1.0 / kPi) * reflects;
        // It was gathered for the own normal. On relief, the environment's part of it changes as the environment does.
        arriving = s.bent ? max(gathered.rgb + gathered.a * (arriving - found), float3(0.0)) : gathered.rgb;
        specular *= gathered.a;
    }
    float3 diffuse = arriving * (1.0 - s.metallic) * s.diffuseColor * (1.0 / kPi);
    if (occluded)
    {
        specular *= specularOcclusion(NoV, ao, s.roughness);
        if (!mapped && !bounced)
            diffuse *= ao;
    }
    return specular + around + diffuse;
}

// Whether the sample's direction into the environment reaches @p position, from 0 to 1: one comparison with the map
// drawn along it (stage 7). The samples' mean smooths it, so it needs no filter.
public float environmentVisibility(ViewData view, DepthTexture2D map, SamplerComparisonState s, float3 position)
{
    if (view.environmentToward.w == 0.0)
        return 1.0;
    float4 p = mul(view.environmentViewProj, float4(position, 1.0));
    return map.SampleCmpLevelZero(s, float2(p.x * 0.5 + 0.5, 0.5 - p.y * 0.5), p.z);
}

// The environment's diffuse light that the sample finds blocked: what environmentLight gave too much, if the whole
// environment shone from the sample's direction. Over the samples its mean is the blocked directions' light.
public float3 blockedEnvironment(ViewData view, Surface s, float visible)
{
    float cosine = saturate(dot(s.normal, view.environmentToward.xyz));
    // Light from below the real surface is blocked, also where an open mesh has nothing in the way.
    if (s.bent && dot(s.own, view.environmentToward.xyz) <= 0.0)
        visible = 0.0;
    return view.environmentLight.rgb * (cosine * (1.0 - visible)) * (1.0 - s.metallic) * s.diffuseColor *
           (1.0 / kPi);
}

// How much of the sun reaches a point, from 0 to 1: the mean of 3×3 bilinear taps a texel apart, taken from their 4×4
// texels (planeTaps). @p alongX and @p alongY are how the position changes over the picture's pixels.
public float sunVisibility(ViewData view, DepthTexture2D shadowMap, float3 position, float3 alongX, float3 alongY)
{
    if (view.shadow.x == 0.0)
        return 1.0;
    if (view.shadow.w != 0.0)
        return quartersVisibility(view, shadowMap, position, alongX, alongY);
    float4 p = mul(view.shadowViewProj, float4(position, 1.0));
    float2 slope = texelSlope(view.shadowViewProj, alongX, alongY, 2.0 * view.shadow.y);
    return planeTaps(shadowMap, float2(p.x * 0.5 + 0.5, 0.5 - p.y * 0.5), view.shadow.y, p.z, slope);
}

// How much the depth of the surface's plane changes from a texel of the map to the next, right and down. @p texelClip is
// a texel's width in the clip space of @p toMap. 0 for a plane that the light runs along.
float2 texelSlope(float4x4 toMap, float3 alongX, float3 alongY, float texelClip)
{
    float3 a = mul(toMap, float4(alongX, 0.0)).xyz;
    float3 b = mul(toMap, float4(alongY, 0.0)).xyz;
    float det = a.x * b.y - a.y * b.x;
    if (abs(det) < 1e-30)
        return float2(0.0);
    float2 g = float2(a.z * b.y - b.z * a.y, b.z * a.x - a.z * b.x) / det;
    return float2(g.x, -g.y) * texelClip;
}

// A texel passes where the surface's plane, at that texel, is at least as near the sun as what the map holds (reversed
// depth). With the point's own depth instead, a surface at a flat angle to the sun is shaded by one that meets it from
// behind and has a smaller slope bias. The depth only moves towards the sun: past an edge the plane goes on behind what is
// really there. The casters' bias keeps surfaces off themselves.
float planeTaps(DepthTexture2D shadowMap, float2 uv, float texel, float depth, float2 slope)
{
    float2 at = uv / texel - 0.5;
    float2 first = floor(at);
    float2 f = at - first;
    int2 last = int2(int(round(1.0 / texel)) - 1);
    float sum = 0.0;
    for (int j = -1; j <= 2; j++)
    {
        float high = j == -1 ? 1.0 - f.y : (j == 2 ? f.y : 1.0);
        for (int i = -1; i <= 2; i++)
        {
            float wide = i == -1 ? 1.0 - f.x : (i == 2 ? f.x : 1.0);
            float held = shadowMap.Load(int3(clamp(int2(first) + int2(i, j), int2(0), last), 0));
            float there = depth + max(dot(slope, float2(i, j) - f), 0.0);
            sum += there >= held ? wide * high : 0.0;
        }
    }
    return sum / 9.0;
}

// The same with the sun's map split into quarters (render/lights/sun_maps.h): the first that holds the point answers.
// It must hold it in depth too, since what lies below a quarter's depths would pass for shaded. Across, the filter's
// reach stays inside the quarter. A point that none holds is outside the picture's surfaces, and lit.
float quartersVisibility(ViewData view, DepthTexture2D shadowMap, float3 position, float3 alongX, float3 alongY)
{
    float share = view.shadow.w;
    float inside = 1.0 - 5.0 * view.shadow.y / share;
    for (uint i = 0; i < kSunQuarters; i++)
    {
        float4 p = mul(view.sunQuarters[i], float4(position, 1.0));
        if (abs(p.x) < inside && abs(p.y) < inside && p.z >= 0.0)
        {
            float2 uv = (float2(p.x * 0.5 + 0.5, 0.5 - p.y * 0.5) + float2(i % 2, i / 2)) * share;
            float2 slope = texelSlope(view.sunQuarters[i], alongX, alongY, 2.0 * view.shadow.y / share);
            return planeTaps(shadowMap, uv, view.shadow.y, p.z, slope);
        }
    }
    return 1.0;
}

// How much of point light @p l reaches @p position, with the surface's unit normal @p normal, from 0 to 1 (stage 4b,
// lights/cube_shadow.h). The point moves along its normal by 1.5 of the cube's texels there, w = 2 m / (N k), and is
// compared at depth near / m' made nearer by 1 / (N k), in 3×3 taps a texel (2 m' / N) apart across the face it
// falls in. A tap passes where the point is at least as near the light as what the cube holds (reversed depth); the
// cube's pipeline adds a slope bias for grazing light (B7).
public float pointVisibility(LightData l, DepthTextureCubeArray cubes, SamplerComparisonState s, float3 position,
                             float3 normal)
{
    if (l.radiance.w < 0.0)
        return 1.0;
    CubeLookup c = cubeLookup(l, position, normal);
    float3 a = abs(c.direction);
    float3 t1 = a.x >= a.y && a.x >= a.z ? float3(0.0, 1.0, 0.0) : float3(1.0, 0.0, 0.0);
    float3 t2 = a.z >= a.x && a.z >= a.y ? float3(0.0, 1.0, 0.0) : float3(0.0, 0.0, 1.0);
    float sum = 0.0;
    for (int j = -1; j <= 1; j++)
    {
        for (int i = -1; i <= 1; i++)
            sum += cubes.SampleCmpLevelZero(
                s, float4(c.direction + (float(i) * t1 + float(j) * t2) * c.texel, l.radiance.w), c.depth);
    }
    return sum / 9.0;
}

// Where a point looks light @p l's cube up, as pointVisibility says.
public struct CubeLookup
{
    public float3 direction;
    public float depth;
    public float texel; // a texel's width across the direction
};

public CubeLookup cubeLookup(LightData l, float3 position, float3 normal)
{
    float3x3 M = float3x3(l.toShadow[0].xyz, l.toShadow[1].xyz, l.toShadow[2].xyz);
    float3 q = mul(M, position - l.shadowOrigin.xyz);
    float m = max(abs(q.x), max(abs(q.y), abs(q.z)));
    float3 moved = position + (1.5 * m * l.toShadow[1].w) * normal;
    float3 d = mul(M, moved - l.shadowOrigin.xyz);
    float3 a = abs(d);
    float m2 = max(a.x, max(a.y, a.z));
    CubeLookup c;
    c.direction = d;
    c.depth = l.toShadow[0].w / m2 * (1.0 + l.toShadow[2].w);
    c.texel = m2 * l.shadowOrigin.w;
    return c;
}

// Whether light @p l has a size and casts a shadow: in an accumulated frame its shadow is soft (soft.slang).
public bool isSoft(LightData l)
{
    return l.position.w != kLightPoint && l.radiance.w >= 0.0;
}

// How much of spot light @p l goes along @p toLight, the unit direction from the point to it, from 0 to 1: all inside
// its inner cone, none outside the outer one, a smooth step between the two cosines. 1 for a light that isn't a spot.
public float spotShare(LightData l, float3 toLight)
{
    if (l.right.w <= -1.0)
        return 1.0;
    float t = saturate((-dot(l.right.xyz, toLight) - l.up.w) / (l.right.w - l.up.w));
    return t * t * (3.0 - 2.0 * t);
}

// The radiance reflected towards unit @p v from a light with a size, whose radiance is @p radiance (stage 6b). The
// highlight is the lobe's share that the light fills times the split sum's strength, @p strength; the diffuse light
// is exact but for Fresnel, taken once at the light's mean direction.
float3 sizedLight(Surface s, float3 v, LightData l, AreaLobe lobe, float3 strength, float3 radiance)
{
    AreaSum sum = lightSum(l, lobe, s.position, s.normal, s.roughness);
    float share = dot(sum.direction, s.normal);
    if (share <= 0.0)
        return float3(0.0);
    float3 h = normalize(v + normalize(sum.direction));
    float3 F = F_Schlick(saturate(dot(v, h)), baseReflectance(s));
    float3 diffuse = (1.0 - F) * (1.0 - s.metallic) * s.diffuseColor * min(share, 1.0);
    return (diffuse + strength * sum.highlight) * radiance;
}

// The radiance leaving the surface towards the eye, with `sun` the sun's visibility there (sunVisibility). With
// @p full (the full program version), AO @p ao darkens the environment, and each other light is multiplied by its
// visibility in @p lights. With @p sized, lights have their size and their cone; @p areaTable is read only then. With
// @p separate, the lights that cast soft shadows are left to softLights. With
// @p mapped, AO leaves the environment's diffuse light to blockedEnvironment. @p bounced and @p gathered are for
// environmentLight.
public float3 shadeLit(ViewData view, Texture2D<float4> lut, SamplerState linearClamp,
                       TextureCube<float4> specularCube, Texture2D<float4> areaTable, Surface s, float sun, float ao,
                       float lights[kMaxPointLights], bool full, bool sized,
                       bool separate, bool mapped, bool bounced, float4 gathered)
{
    float3 v = normalize(view.eye.xyz - s.position);
    float3 color = s.emission + environmentLight(view, lut, linearClamp, specularCube, s, v, ao, full, mapped,
                                                 bounced, gathered);
    color += directLight(s, v, view.sunToward.xyz, view.sunRadiance.rgb * sun);
    AreaLobe lobe;
    float3 strength = float3(0.0);
    if (sized)
    {
        lobe = areaLobe(areaTable, linearClamp, s.normal, v, s.roughness);
        float2 ab = lut.SampleLevel(linearClamp, float2(saturate(abs(dot(s.normal, v))), s.roughness), 0.0).rg;
        strength = (baseReflectance(s) * ab.x + ab.y) * s.specularShare;
    }
    for (uint i = 0; i < view.counts.x; i++)
    {
        float3 toLight = view.points[i].position.xyz - s.position;
        float cone = 1.0;
        if (sized)
        {
            if (separate && isSoft(view.points[i]))
                continue;
            cone = spotShare(view.points[i], toLight * rsqrt(max(dot(toLight, toLight), 1e-8)));
            float share = lights[i] * cone;
            if (share <= 0.0)
                continue;
            if (view.points[i].position.w != kLightPoint)
            {
                color += sizedLight(s, v, view.points[i], lobe, strength, view.points[i].radiance.rgb * share);
                continue;
            }
        }
        float d2 = max(dot(toLight, toLight), 1e-8);
        float3 radiance = view.points[i].radiance.rgb / d2;
        if (full)
            radiance *= lights[i];
        if (sized)
            radiance *= cone;
        color += directLight(s, v, toLight * rsqrt(d2), radiance);
    }
    return color;
}
