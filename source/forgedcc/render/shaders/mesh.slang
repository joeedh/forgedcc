// The meshes' passes (C2, docs/plans/2026-12-01-c2-offscreen-pbr.md): the vertex shader, and the
// prepass's and the fixed material's fragment shaders. The bindings are mesh_interface.slang's.
import mesh_interface;

[shader("vertex")]
VertexOut meshVertex(VertexIn i, uint instance : SV_InstanceID)
{
    return transformVertex(i, instance);
}

// The fixed material: its values are the object's own. It is lit as a material program is, and its entry point
// is the one render/programs.cc appends to a program.
Lit litAt(FragmentIn i, Shading shading)
{
    ObjectData o = objects[i.slot];
    Surface s;
    s.position = i.position;
    s.normal = normalize(i.normal);
    s.own = s.normal;
    s.bent = false;
    s.baseColor = o.baseColorMetallic.rgb;
    s.metallic = o.baseColorMetallic.a;
    s.roughness = o.emissionRoughness.a;
    s.emission = o.emissionRoughness.rgb * view.shading.x;
    // Only an object whose material scatters has a row of its own: id.z says so, and id.y where it is.
    s.subsurface = 0.0;
    s.scatterDistance = float3(1e-6);
    if (o.id.z != 0)
    {
        float4 row = materialValues[o.id.y];
        s.subsurface = row.w;
        s.scatterDistance = row.xyz;
    }
    s.diffuseColor = s.baseColor;
    return litBy(s, reachingAt(i, shading), shading);
}

[shader("fragment")]
float4 mainFragment(VertexOut i) : SV_Target
{
    FragmentIn f;
    f.clip = i.clip;
    f.position = i.position;
    f.normal = i.normal;
    f.local = i.local;
    f.slot = i.instance / kCopiesPerSlot;
    f.copy = i.instance % kCopiesPerSlot;
    return oneTarget(litAt(f, shadingOf(kProgramVersion, false, false)));
}

// The same for an accumulated frame with soft shadows (stage 6c): the light in four parts.
[shader("fragment")]
SeparateOut separateFragment(VertexOut i)
{
    FragmentIn f;
    f.clip = i.clip;
    f.position = i.position;
    f.normal = i.normal;
    f.local = i.local;
    f.slot = i.instance / kCopiesPerSlot;
    f.copy = i.instance % kCopiesPerSlot;
    return fourTargets(litAt(f, shadingOf(kSized, true, false)));
}

// The pass scatter_light (docs/plans/2026-12-21-subsurface-scattering.md): the light that scatters, as the main pass
// or separateFragment draws it, with the base color in it or (Tint) after the blur. render/programs.cc appends the
// same to a program that scatters.
FragmentIn fragmentOf(VertexOut i)
{
    FragmentIn f;
    f.clip = i.clip;
    f.position = i.position;
    f.normal = i.normal;
    f.local = i.local;
    f.slot = i.instance / kCopiesPerSlot;
    f.copy = i.instance % kCopiesPerSlot;
    return f;
}

[shader("fragment")]
ScatterOut scatterFragment(VertexOut i)
{
    FragmentIn f = fragmentOf(i);
    return scatterTargets(f, litAt(f, shadingOf(kProgramVersion, false, true)));
}

[shader("fragment")]
ScatterOut scatterSeparateFragment(VertexOut i)
{
    FragmentIn f = fragmentOf(i);
    return scatterTargets(f, litAt(f, shadingOf(kSized, true, true)));
}

[shader("fragment")]
ScatterTintOut scatterTintFragment(VertexOut i)
{
    FragmentIn f = fragmentOf(i);
    return scatterTintTargets(f, litAt(f, shadingOf(kProgramVersion, false, true)));
}

[shader("fragment")]
ScatterTintOut scatterTintSeparateFragment(VertexOut i)
{
    FragmentIn f = fragmentOf(i);
    return scatterTintTargets(f, litAt(f, shadingOf(kSized, true, true)));
}

// The background: one triangle over the image at depth 0 (the far plane, reversed), drawn after
// the meshes where nothing nearer is, showing the environment along each pixel's ray.
struct SkyOut
{
    float4 clip : SV_Position;
    float2 ndc : NDC;
};

[shader("vertex")]
SkyOut skyVertex(uint id : SV_VertexID)
{
    float2 uv = float2(float((id << 1) & 2), float(id & 2));
    SkyOut o;
    o.ndc = uv * 2.0 - 1.0;
    o.clip = float4(o.ndc, 0.0, 1.0);
    return o;
}

float4 sky(SkyOut i)
{
    // Two points on the pixel's ray, at depths 1 (the near plane) and 0.5: works for both projections.
    float4 a = mul(view.invViewProj, float4(i.ndc, 1.0, 1.0));
    float4 b = mul(view.invViewProj, float4(i.ndc, 0.5, 1.0));
    float3 d = normalize(b.xyz / b.w - a.xyz / a.w);
    return float4(environmentCube.SampleLevel(linearClamp, d, 0.0).rgb * view.environment.x, 1.0);
}

[shader("fragment")]
float4 skyFragment(SkyOut i) : SV_Target
{
    return sky(i);
}

[shader("fragment")]
SeparateOut skySeparateFragment(SkyOut i)
{
    SeparateOut o = fourTargets(noLight());
    o.radiance = sky(i);
    return o;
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
    r.id = objects[i.instance / kCopiesPerSlot].id.x;
    return r;
}

// The prepass with faces (stage 3b): the vertex's face number, -1 for none, rides along unchanged. The vertex shader
// is meshVertex's, through the same transformVertex.
struct VertexFaceIn
{
    float3 position : POSITION;
    float3 normal : NORMAL;
    float face : FACE;
};

struct VertexFaceOut
{
    float4 clip : SV_Position;
    float3 position : RELATIVE_POSITION;
    float3 normal : NORMAL;
    float3 local : LOCAL_POSITION;
    nointerpolation uint instance : SLOT;
    nointerpolation float face : FACE;
};

[shader("vertex")]
VertexFaceOut meshFaceVertex(VertexFaceIn i, uint instance : SV_InstanceID)
{
    VertexIn v;
    v.position = i.position;
    v.normal = i.normal;
    VertexOut o = transformVertex(v, instance);
    VertexFaceOut r;
    r.clip = o.clip;
    r.position = o.position;
    r.normal = o.normal;
    r.local = o.local;
    r.instance = o.instance;
    r.face = i.face;
    return r;
}

struct PrepassFacesOut
{
    float depth : SV_Target0;
    float4 normal : SV_Target1;
    uint id : SV_Target2;
    uint face : SV_Target3; // the face number plus 1; 0 for none
    uint copy : SV_Target4; // the place of the copy's transform plus 1; 0 for none
    uint plane : SV_Target5; // the triangle's own normal in the world, by packPlane
};

// A unit normal on an octahedron, unfolded, in 16 bits each way. lines.slang's unpackPlane reads it.
uint packPlane(float3 n)
{
    n /= abs(n.x) + abs(n.y) + abs(n.z);
    float2 e = n.z >= 0.0 ? n.xy : (1.0 - abs(n.yx)) * float2(n.x >= 0.0 ? 1.0 : -1.0, n.y >= 0.0 ? 1.0 : -1.0);
    const uint2 u = uint2(round(clamp(e, -1.0, 1.0) * 32767.0 + 32768.0));
    return u.x | (u.y << 16);
}

[shader("fragment")]
PrepassFacesOut prepassFacesFragment(VertexFaceOut i)
{
    PrepassFacesOut r;
    r.depth = dot(i.position, view.forward.xyz);
    r.normal = float4(normalize(i.normal), 0.0);
    ObjectData o = objects[i.instance / kCopiesPerSlot];
    r.id = o.id.x;
    r.face = i.face >= 0.0 ? uint(i.face) + 1 : 0;
    r.copy = o.id.w == 0 ? 0 : copyTransformAt(o, i.instance % kCopiesPerSlot) + 1;
    // The normals of a mesh can lean away from its triangles. The derivatives of a flat triangle's position don't.
    float3 plane = cross(ddy(i.position), ddx(i.position));
    const float size = length(plane);
    plane = size > 0.0 ? plane / size : normalize(i.normal);
    r.plane = packPlane(dot(plane, i.normal) < 0.0 ? -plane : plane);
    return r;
}

// The back-face mask (stage 2b of the renderer's pipeline): drawn with front faces culled, where a back face is
// nearer than the prepass's depth.
[shader("fragment")]
uint backFaceFragment(VertexOut i) : SV_Target
{
    return 1;
}
