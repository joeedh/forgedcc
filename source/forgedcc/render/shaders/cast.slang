// The casters' vertex shader (docs/renderer/shadows.md): positions only,
// through a shadow map's matrix. It does what mesh_interface.slang's transformVertex does for the clip position, in
// the same order, so the sun's map holds the same bytes as when meshVertex drew it.
import frame;

// Group 0, binding 0: the map's matrix, relative world to clip, reversed depth (render/gpu_data.h, GpuCast).
public struct CastData
{
    public float4x4 viewProj;
};

[[vk::binding(0, 0)]] ConstantBuffer<CastData> cast;
[[vk::binding(0, 1)]] StructuredBuffer<ObjectData> objects;
[[vk::binding(1, 1)]] StructuredBuffer<CopyData> copyTransforms;

[shader("vertex")]
float4 castVertex(float3 position : POSITION, uint instance : SV_InstanceID) : SV_Position
{
    ObjectData o = objects[instance / kCopiesPerSlot];
    float3 at = position;
    if (o.id.w != 0)
        at = placeCopy(copyTransforms[copyTransformAt(o, instance % kCopiesPerSlot)], position);
    float4 p = mul(o.model, float4(at, 1.0));
    return mul(cast.viewProj, p);
}
