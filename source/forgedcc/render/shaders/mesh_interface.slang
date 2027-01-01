// What every mesh program shares (C4, docs/plans/2026-12-13-c4-shading-networks.md §6): the bindings of
// groups 0 to 3, the vertex shader's outputs and transform, and the lighting every material calls.
// mesh.slang and every generated material program import it, so their interfaces match. Bindings by
// frequency: group 0 the view, group 1 the document's material values, group 2 the objects.
//
// A material program defines `Lit litAt(FragmentIn i, Shading shading)`: it evaluates its surfaces, works out
// what light reaches the point once (reachingAt), and lights each surface with it (litBy). The entry points
// that call litAt are appended by the renderer (render/programs.cc), so a new one changes no program's text
// (docs/renderer/frame.md).
module mesh_interface;

__exported import frame;
__exported import lighting;
import gathered;
import soft;

[[vk::binding(0, 0)]] public ConstantBuffer<ViewData> view;
[[vk::binding(1, 0)]] public Texture2D<float4> brdfLut;
[[vk::binding(2, 0)]] public SamplerState linearClamp;
[[vk::binding(3, 0)]] public DepthTexture2D shadowMap;
[[vk::binding(4, 0)]] public SamplerComparisonState shadowSampler;
[[vk::binding(5, 0)]] public TextureCube<float4> specularCube;    // GGX-prefiltered, a level per roughness
[[vk::binding(6, 0)]] public TextureCube<float4> environmentCube; // the environment itself, for the background
// Half size: AO, and the linear depth it belongs to (render/passes/ao.cc). A 1×1 stand-in until AO is first on.
[[vk::binding(7, 0)]] public Texture2D<float2> aoTexture;
// The point lights' shadow cubes, 6 layers a casting light (stage 4b); GpuLight's radiance.w picks one.
[[vk::binding(8, 0)]] public DepthTextureCubeArray localShadows;
// The lobe's shape for lights with a size (stage 6b, area.slang).
[[vk::binding(9, 0)]] public Texture2D<float4> areaTable;
// The map along the sample's direction into the environment (stage 7).
[[vk::binding(10, 0)]] public DepthTexture2D environmentShadow;
// Bounced light at every fourth pixel, and the points it is for (render/bounced_light.h, gathered.slang).
[[vk::binding(11, 0)]] public Texture2D<float4> gatheredLight;
[[vk::binding(12, 0)]] public Texture2D<float4> gatheredPoints;
// A float4 each; an object's material starts at its ObjectData.id.y. The fixed material doesn't read it.
[[vk::binding(0, 1)]] public StructuredBuffer<float4> materialValues;
[[vk::binding(0, 2)]] public StructuredBuffer<ObjectData> objects;
// Every copy's transform; an object without copies reads none.
[[vk::binding(1, 2)]] public StructuredBuffer<CopyData> copyTransforms;
// Group 3: what Image Texture nodes read (C4b, render/image_textures.h). The samplers repeat or clamp, linear or closest
// (the nearest texel of the nearest level); each node of a network has its own texture.
[[vk::binding(0, 3)]] public SamplerState imageRepeat;
[[vk::binding(1, 3)]] public SamplerState imageRepeatClosest;
[[vk::binding(2, 3)]] public SamplerState imageClamp;
[[vk::binding(3, 3)]] public SamplerState imageClampClosest;
[[vk::binding(4, 3)]] public Texture2D<float4> image0;
[[vk::binding(5, 3)]] public Texture2D<float4> image1;
[[vk::binding(6, 3)]] public Texture2D<float4> image2;
[[vk::binding(7, 3)]] public Texture2D<float4> image3;
[[vk::binding(8, 3)]] public Texture2D<float4> image4;
[[vk::binding(9, 3)]] public Texture2D<float4> image5;
[[vk::binding(10, 3)]] public Texture2D<float4> image6;
[[vk::binding(11, 3)]] public Texture2D<float4> image7;

public struct VertexIn
{
    public float3 position : POSITION;
    public float3 normal : NORMAL;
};

public struct VertexOut
{
    public float4 clip : SV_Position;
    public float3 position : RELATIVE_POSITION; // relative to the camera's origin
    public float3 normal : NORMAL;
    public float3 local : LOCAL_POSITION;       // in the object's own space, or for a copy in its mesh's (copiesInObjectSpace)
    public nointerpolation uint instance : SLOT; // the slot times kCopiesPerSlot, plus the copy
};

// VertexOut's fields as litAt gets them, with the instance taken apart. As a parameter of a function that isn't an entry
// point, VertexOut's nointerpolation instance makes WGSL that Dawn refuses ("'@interpolate' can only be used with
// '@location'"), so each entry point copies the fields into this, in its own body (a function to copy them would take a
// VertexOut).
public struct FragmentIn
{
    public float4 clip;
    public float3 position;
    public float3 normal;
    public float3 local;
    public uint slot;
    public uint copy; // 0 for an object that isn't a clump of copies
};

// A vertex drawn. A material program's own vertex shader (render/programs.cc) calls this one: VertexIn and VertexOut in
// a module whose entry points don't take them make WGSL in which every field has location 0.
public FragmentIn placeVertex(float3 position, float3 normal, uint instance)
{
    FragmentIn r;
    r.slot = instance / kCopiesPerSlot;
    r.copy = instance % kCopiesPerSlot;
    ObjectData o = objects[r.slot];
    float3 at = position;
    float3 n = normal;
    if (o.id.w != 0)
    {
        CopyData c = copyTransforms[copyTransformAt(o, r.copy)];
        at = placeCopy(c, position);
        n = turnCopyNormal(c, normal);
    }
    float4 p = mul(o.model, float4(at, 1.0));
    r.clip = mul(view.viewProj, p);
    r.position = p.xyz;
    r.normal = mul(o.normalMatrix, float4(n, 0.0)).xyz;
    // A copy that is flat leaves some normals without a length. The direction in their place is one that no other
    // normal of the triangle is likely to cancel.
    if (o.id.w != 0 && !(dot(r.normal, r.normal) > 1e-20))
        r.normal = float3(0.36, 0.48, 0.8);
    r.local = position;
    if (copiesInObjectSpace(o))
        r.local = at + float3(o.normalMatrix[0][3], o.normalMatrix[1][3], o.normalMatrix[2][3]);
    return r;
}

public VertexOut transformVertex(VertexIn i, uint instance)
{
    FragmentIn p = placeVertex(i.position, i.normal, instance);
    VertexOut r;
    r.clip = p.clip;
    r.position = p.position;
    r.normal = p.normal;
    r.local = p.local;
    r.instance = instance;
    return r;
}

// The program versions, each with what the ones before it draw. The plain one has no AO and no shadows but the sun's;
// the full one has both; the sized one has lights with a size or a cone too (stage 6b). The version is a
// specialization constant, set when a pipeline is made (render/pipeline/pipelines.cc), so a version's code holds
// nothing of a later one's.
public static const int kPlain = 0;
public static const int kFull = 1;
public static const int kSized = 2;
[vk::constant_id(0)] public const int kProgramVersion = 0;

// What litAt is asked for: the version, whether the soft shadows' parts are kept apart (separateFragment, then with
// the sized version), and whether this is the pass scatter_light, which wants only the light that scatters. Parts, so
// that scattering with soft shadows is one combination rather than a fifth version.
public struct Shading
{
    public int version;
    public bool separate;
    public bool scatter;
};

public Shading shadingOf(int version, bool separate, bool scatter)
{
    Shading s;
    s.version = version;
    s.separate = separate;
    s.scatter = scatter;
    return s;
}
// 1 in an accumulated frame with shadows from the environment (stage 7), whatever the version. Set the same way.
// Its id is the last that WebGPU allows, so that a material's program can have constants of its own from 1 up.
[vk::constant_id(65535)] public const int kEnvironmentShadows = 0;
// 1 in a frame with bounced light, whatever the version; kEnvironmentShadows is then 0.
[vk::constant_id(65534)] public const int kGatheredLight = 0;

// What reaches a point, worked out once a fragment for every surface there: the sun's visibility, AO, whether the
// sample's direction into the environment is open (1 without kEnvironmentShadows), each point light's visibility
// (1 for a light that casts no shadow, and in the plain version), and with kGatheredLight the irradiance of bounced
// light with, last, the share of the environment's light that arrives.
public struct Reaching
{
    public float sun;
    public float ao;
    public float environment;
    public float lights[kMaxPointLights];
    public float4 gathered;
};

// What leaves a point towards the eye: all of it in `color`, but with Shading.separate, where the other parts hold
// the highlights of the lights that cast soft shadows (soft.slang, SoftLight). The rest are the pass scatter_light's
// (Shading.scatter): the light that scatters, its distances, and the base color, each times the weight, and the weight.
public struct Lit
{
    public float3 color;
    public float3 formula;
    public float3 shadowed;
    public float3 unshadowed;
    public float2 seen;
    public float3 scatter;
    public float3 shape;
    public float3 tint;
    public float weight;
};

public Lit noLight()
{
    Lit l;
    l.color = float3(0.0);
    l.formula = float3(0.0);
    l.shadowed = float3(0.0);
    l.unshadowed = float3(0.0);
    l.seen = float2(0.0);
    l.scatter = float3(0.0);
    l.shape = float3(0.0);
    l.tint = float3(0.0);
    l.weight = 0.0;
    return l;
}

// @p sum plus @p w times @p l: a shading network that mixes several surfaces at one point (C4 §4).
public Lit addLit(Lit sum, float w, Lit l)
{
    sum.color += w * l.color;
    sum.formula += w * l.formula;
    sum.shadowed += w * l.shadowed;
    sum.unshadowed += w * l.unshadowed;
    sum.seen += w * l.seen;
    sum.scatter += w * l.scatter;
    sum.shape += w * l.shape;
    sum.tint += w * l.tint;
    sum.weight += w * l.weight;
    return sum;
}

// The main pass's color. Clamped below the half float's largest value (65504): a mirror-like metal's specular
// peak under a sun overflows it, and an infinity becomes NaN in the tone map (C3 §3.2). With shadows from the
// environment a sample can be below 0; the pass `combine` cuts the mean there.
public float4 oneTarget(Lit l)
{
    if (kEnvironmentShadows != 0)
        return float4(clamp(l.color, -65000.0, 65000.0), 1.0);
    return float4(min(l.color, 65000.0), 1.0);
}

// The main pass's four targets in an accumulated frame with soft shadows (stage 6c); the pass `combine` makes one of
// their sums. Only the first can be below 0.
public struct SeparateOut
{
    public float4 radiance : SV_Target0;
    public float4 formula : SV_Target1;
    public float4 shadowed : SV_Target2; // w: how much of the soft lights is visible in this sample
    public float4 unshadowed : SV_Target3;
};

// Kept inside half floats. Where `unshadowed` would pass them, it and `shadowed` shrink alike, so their ratio stays.
public SeparateOut fourTargets(Lit l)
{
    float3 shrink = min(float3(1.0), 65000.0 / max(l.unshadowed, float3(1.0)));
    SeparateOut o;
    o.radiance = float4(clamp(l.color, -65000.0, 65000.0), 1.0);
    o.formula = float4(min(l.formula, 65000.0), 0.0);
    o.shadowed = float4(l.shadowed * shrink, l.seen.y > 0.0 ? l.seen.x / l.seen.y : 1.0);
    o.unshadowed = float4(l.unshadowed * shrink, 0.0);
    return o;
}

// AO at the pixel centre @p pixel with linear depth @p depth, from the four nearest texels of the half-size
// texture, each weighted by its distance and by how well its depth matches; when none matches, the one nearest in
// depth. Then lessened by the strength.
public float aoAt(float2 pixel, float depth)
{
    float2 q = (pixel - 0.5) * 0.5;
    int2 base = int2(floor(q));
    float2 f = q - floor(q);
    int2 last = int2(view.aoSize.xy) - 1;
    float sum = 0.0;
    float weights = 0.0;
    float best = 1e30;
    float nearest = 1.0;
    for (int k = 0; k < 4; k++)
    {
        int2 o = int2(k & 1, k >> 1);
        float2 t = aoTexture.Load(int3(clamp(base + o, int2(0), last), 0));
        float e = abs(t.y - depth);
        float w = (o.x == 1 ? f.x : 1.0 - f.x) * (o.y == 1 ? f.y : 1.0 - f.y) *
                  max(0.0, 1.0 - e / (kAoDepthTolerance * depth));
        sum += w * t.x;
        weights += w;
        if (e < best)
        {
            best = e;
            nearest = t.x;
        }
    }
    float ao = weights > 1e-3 ? sum / weights : nearest;
    return 1.0 - view.ao.y * (1.0 - ao);
}

// What reaches the fragment @p i, once for all its surfaces. It uses the mesh's own position, not a surface's.
public Reaching reachingAt(FragmentIn i, Shading shading)
{
    int version = shading.version;
    Reaching r;
    r.sun = sunVisibility(view, shadowMap, i.position, ddx(i.position), ddy(i.position));
    r.ao = 1.0;
    r.environment = 1.0;
    if (kEnvironmentShadows != 0)
        r.environment = environmentVisibility(view, environmentShadow, shadowSampler, i.position);
    for (uint k = 0; k < kMaxPointLights; k++)
        r.lights[k] = 1.0;
    r.gathered = float4(0.0);
    if (kGatheredLight != 0)
    {
        // The triangle's own normal, which a coarse mesh's smooth one turns away from.
        float3 plane = cross(ddx(i.position), ddy(i.position));
        r.gathered = gatheredAt(view, gatheredLight, gatheredPoints, i.clip.xy, i.position, normalize(i.normal), plane);
    }
    if (version >= kFull && view.ao.z != 0.0)
        r.ao = aoAt(i.clip.xy, dot(i.position, view.forward.xyz));
    if (version >= kFull)
    {
        float3 n = normalize(i.normal);
        for (uint k = 0; k < view.counts.x; k++)
        {
            // An accumulated frame looks up the point that this sample's cube was drawn from.
            if (shading.separate && isSoft(view.points[k]))
            {
                r.lights[k] = sampleVisibility(view.points[k], localShadows, shadowSampler, i.position, n);
                continue;
            }
            // A surface facing away from the centre of a light with a size may still see part of it. The cube, drawn
            // from the centre, can't say which, so that light stays.
            if (version == kSized && !shading.separate && view.points[k].position.w != kLightPoint &&
                dot(n, view.points[k].position.xyz - i.position) <= 0.0)
                continue;
            r.lights[k] = pointVisibility(view.points[k], localShadows, shadowSampler, i.position, n);
        }
    }
    return r;
}

// Surface @p s lit by what reaches it. With view.scatter.x 1, the main pass leaves out the share of the diffuse light
// that scatters; at 0, or where nothing scatters, the diffuse color is baseColor times exactly 1. The pass
// scatter_light draws that share alone, without highlights or emission: with the base color in it, or without when
// the color comes after the blur (view.scatter.y).
public Lit litBy(Surface s, Reaching r, Shading shading)
{
    int version = shading.version;
    s.diffuseColor = s.baseColor * (1.0 - s.subsurface * view.scatter.x);
    s.specularShare = 1.0;
    if (shading.scatter)
    {
        s.diffuseColor = (view.scatter.y != 0.0 ? float3(1.0) : s.baseColor) * s.subsurface;
        s.specularShare = 0.0;
        s.emission = float3(0.0);
    }
    Lit l = noLight();
    l.color = shadeLit(view, brdfLut, linearClamp, specularCube, areaTable, s, r.sun, r.ao, r.lights, version >= kFull,
                       version >= kSized, shading.separate, kEnvironmentShadows != 0, kGatheredLight != 0, r.gathered);
    if (kEnvironmentShadows != 0)
        l.color -= blockedEnvironment(view, s, r.environment);
    if (shading.separate)
    {
        SoftLight soft = softLights(view, brdfLut, linearClamp, areaTable, s, r.lights);
        l.color += soft.color;
        l.formula = soft.formula;
        l.shadowed = soft.shadowed;
        l.unshadowed = soft.unshadowed;
        l.seen = soft.seen;
    }
    if (shading.scatter)
    {
        Lit t = noLight();
        t.scatter = l.color;
        t.shape = s.subsurface * s.scatterDistance;
        t.tint = s.subsurface * s.baseColor;
        t.weight = s.subsurface;
        return t;
    }
    return l;
}

// The pass scatter_light's targets (docs/plans/2026-12-21-subsurface-scattering.md): the light that scatters and the
// weight; the distances in pixels at the fragment's depth, so that half floats hold them; and, with the base color
// after the blur, its color. Resolved from 4 samples, each is also times the coverage.
public struct ScatterOut
{
    public float4 light : SV_Target0;
    public float4 shape : SV_Target1;
};

public struct ScatterTintOut
{
    public float4 light : SV_Target0;
    public float4 shape : SV_Target1;
    public float4 tint : SV_Target2;
};

public ScatterOut scatterTargets(FragmentIn i, Lit l)
{
    float depth = dot(i.position, view.forward.xyz);
    float pixel = max(view.scatterPixel.x * depth + view.scatterPixel.y, 1e-30);
    ScatterOut o;
    o.light = float4(clamp(l.scatter, -65000.0, 65000.0), l.weight);
    o.shape = float4(min(l.shape / pixel, 65000.0), 0.0);
    return o;
}

public ScatterTintOut scatterTintTargets(FragmentIn i, Lit l)
{
    ScatterOut s = scatterTargets(i, l);
    ScatterTintOut o;
    o.light = s.light;
    o.shape = s.shape;
    o.tint = float4(l.tint, 0.0);
    return o;
}
