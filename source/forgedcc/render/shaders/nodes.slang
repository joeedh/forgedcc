// The shader nodes' code (C4, docs/plans/2026-12-13-c4-shading-networks.md §5): what a compiled shading
// network (render/network/compile.h) calls. Every generated program imports this module, which brings
// mesh_interface's bindings and shadeSurface with it.
module nodes;

__exported import mesh_interface;

// ---- Casts, as coredcc's conversion table makes them (graph/socket_type.cc). Numbers are floats here. ----

// A color as a number: its luminance by the document's weights, divided by their sum, so a gray stays
// that gray. view.shading.yzw holds the weights already divided.
public float castLuminance(float3 c)
{
    return c.r + view.shading.z * (c.g - c.r) + view.shading.w * (c.b - c.r);
}

// A vector as a number: the mean of its components.
public float castMean(float3 v)
{
    return (v.x + v.y + v.z) / 3.0;
}

public float castBool(float x)
{
    return x != 0.0 ? 1.0 : 0.0;
}

public float castBool3(float3 v)
{
    return any(v != float3(0.0)) ? 1.0 : 0.0;
}

// ---- Principled BSDF ----

// Its inputs clamped to the fixed material's ranges, as the extractor clamps that material's fields
// (render/extract/extract.cc), and its emission given the view's exposure, as mesh.slang gives the fixed one.
// It takes VertexOut's fields, not VertexOut: as a parameter of a function that isn't an entry point, its
// nointerpolation slot makes WGSL that Dawn refuses ("'@interpolate' can only be used with '@location'").
public Surface principled(float3 position, float3 normal, float3 baseColor, float metallic, float roughness,
                          float3 emission, float strength)
{
    Surface s;
    s.position = position;
    s.normal = normalize(normal);
    s.baseColor = saturate(baseColor);
    s.metallic = saturate(metallic);
    s.roughness = saturate(roughness);
    s.emission = (saturate(emission) * max(strength, 0.0)) * view.shading.x;
    return s;
}
