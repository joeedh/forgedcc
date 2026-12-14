// What every mesh program shares (C4, docs/plans/2026-12-13-c4-shading-networks.md §6): the bindings of
// groups 0 to 2, the vertex shader's outputs and transform, and the fixed material's final shading.
// mesh.slang and every generated material program import it, so their interfaces match. Bindings by
// frequency: group 0 the view, group 1 the document's material values, group 2 the objects.
module mesh_interface;

__exported import frame;
__exported import lighting;

[[vk::binding(0, 0)]] public ConstantBuffer<ViewData> view;
[[vk::binding(1, 0)]] public Texture2D<float4> brdfLut;
[[vk::binding(2, 0)]] public SamplerState linearClamp;
[[vk::binding(3, 0)]] public DepthTexture2D shadowMap;
[[vk::binding(4, 0)]] public SamplerComparisonState shadowSampler;
[[vk::binding(5, 0)]] public TextureCube<float4> specularCube;    // GGX-prefiltered, a level per roughness
[[vk::binding(6, 0)]] public TextureCube<float4> environmentCube; // the environment itself, for the background
// A float4 each; an object's material starts at its ObjectData.id.y. The fixed material doesn't read it.
[[vk::binding(0, 1)]] public StructuredBuffer<float4> materialValues;
[[vk::binding(0, 2)]] public StructuredBuffer<ObjectData> objects;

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
    public float3 local : LOCAL_POSITION;       // in the object's own space
    public nointerpolation uint slot : SLOT;
};

public VertexOut transformVertex(VertexIn i, uint instance)
{
    ObjectData o = objects[instance];
    float4 p = mul(o.model, float4(i.position, 1.0));
    VertexOut r;
    r.clip = mul(view.viewProj, p);
    r.position = p.xyz;
    r.normal = mul(o.normalMatrix, float4(i.normal, 0.0)).xyz;
    r.local = i.position;
    r.slot = instance;
    return r;
}

// The main pass's color for @p s. Clamped below the half float's largest value (65504): a mirror-like
// metal's specular peak under a sun overflows it, and an infinity becomes NaN in the tone map (C3 §3.2).
public float4 shadeSurface(Surface s)
{
    return float4(min(shade(view, brdfLut, linearClamp, shadowMap, shadowSampler, specularCube, s), 65000.0), 1.0);
}

// For a shading network that mixes several surfaces at one point (C4 §4): the sun's visibility once, each
// surface's radiance with it, and the weighted sum clamped as shadeSurface clamps one.
public float sunAt(float3 position)
{
    return sunVisibility(view, shadowMap, shadowSampler, position);
}

public float3 radianceOf(Surface s, float sun)
{
    return shadeLit(view, brdfLut, linearClamp, specularCube, s, sun);
}

public float4 finishRadiance(float3 radiance)
{
    return float4(min(radiance, 65000.0), 1.0);
}

