// The meshes' passes (C2, docs/plans/2026-12-01-c2-offscreen-pbr.md): the vertex shader, and the
// prepass's and the main pass's fragment shaders. Bindings by frequency: group 0 the view, group 1
// the material (none for the fixed material), group 2 the objects.
import frame;
import lighting;

[[vk::binding(0, 0)]] ConstantBuffer<ViewData> view;
[[vk::binding(1, 0)]] Texture2D<float4> brdfLut;
[[vk::binding(2, 0)]] SamplerState linearClamp;
[[vk::binding(3, 0)]] DepthTexture2D shadowMap;
[[vk::binding(4, 0)]] SamplerComparisonState shadowSampler;
[[vk::binding(0, 2)]] StructuredBuffer<ObjectData> objects;

struct VertexIn
{
    float3 position : POSITION;
    float3 normal : NORMAL;
};

struct VertexOut
{
    float4 clip : SV_Position;
    float3 position : RELATIVE_POSITION;
    float3 normal : NORMAL;
    nointerpolation uint slot : SLOT;
};

[shader("vertex")]
VertexOut meshVertex(VertexIn i, uint instance : SV_InstanceID)
{
    ObjectData o = objects[instance];
    float4 p = mul(o.model, float4(i.position, 1.0));
    VertexOut r;
    r.clip = mul(view.viewProj, p);
    r.position = p.xyz;
    r.normal = mul(o.normalMatrix, float4(i.normal, 0.0)).xyz;
    r.slot = instance;
    return r;
}

[shader("fragment")]
float4 mainFragment(VertexOut i) : SV_Target
{
    ObjectData o = objects[i.slot];
    Surface s;
    s.position = i.position;
    s.normal = normalize(i.normal);
    s.baseColor = o.baseColorMetallic.rgb;
    s.metallic = o.baseColorMetallic.a;
    s.roughness = o.emissionRoughness.a;
    s.emission = o.emissionRoughness.rgb;
    return float4(shade(view, brdfLut, linearClamp, shadowMap, shadowSampler, s), 1.0);
}

// The prepass's outputs (one sample: r32uint can't be multisampled).
struct PrepassOut
{
    float depth : SV_Target0;  // linear view depth: the distance along the view direction
    float4 normal : SV_Target1; // the world normal, unit; w is 0
    uint id : SV_Target2;      // the object's id; 0 is the background
};

[shader("fragment")]
PrepassOut prepassFragment(VertexOut i)
{
    PrepassOut r;
    r.depth = dot(i.position, view.forward.xyz);
    r.normal = float4(normalize(i.normal), 0.0);
    r.id = objects[i.slot].id.x;
    return r;
}
