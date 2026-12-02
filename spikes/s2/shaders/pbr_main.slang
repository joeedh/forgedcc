// The passes of S2's picture: a depth-only shadow pass from the sun, and the shaded image. Both
// draw one full-screen triangle and ray-trace the analytic scene (pbr.slang).
import pbr;

ParameterBlock<Camera> camera;
ParameterBlock<Lights> lights;
ParameterBlock<Material> material;

// The sun's shadow camera, for the shadow pass (orthographic: clip to world).
struct ShadowView
{
    float4x4 invViewProj;
    float3 direction; // the sun's rays, unit
    float padding;
};
ParameterBlock<ShadowView> shadowView;

struct VertexOut
{
    float4 position : SV_Position;
    float2 ndc : NDC;
};

[shader("vertex")]
VertexOut fullscreenVertex(uint id : SV_VertexID)
{
    float2 p = float2(float((id << 1) & 2), float(id & 2)) * 2.0 - 1.0;
    VertexOut o;
    o.position = float4(p, 0.0, 1.0);
    o.ndc = p;
    return o;
}

struct ShadedOut
{
    float4 color : SV_Target0;
};

[shader("fragment")]
ShadedOut shadeFragment(VertexOut i)
{
    float4 nearW = mul(camera.invViewProj, float4(i.ndc, 0.0, 1.0));
    float4 farW = mul(camera.invViewProj, float4(i.ndc, 1.0, 1.0));
    float3 origin = nearW.xyz / nearW.w;
    float3 dir = normalize(farW.xyz / farW.w - origin);
    Hit hit = traceScene(origin, dir);
    ShadedOut o;
    if (!hit.found)
    {
        o.color = float4(0.0, 0.0, 0.0, 1.0);
        return o;
    }
    float3 radiance = shade(lights, material, camera.position, hit.position, hit.normal);
    o.color = float4(toneMap(radiance, camera.exposure), 1.0);
    return o;
}

struct DepthOut
{
    float depth : SV_Depth;
};

// The nearest hit along each shadow texel's ray, as the shadow map's depth.
[shader("fragment")]
DepthOut shadowFragment(VertexOut i)
{
    float4 nearW = mul(shadowView.invViewProj, float4(i.ndc, 0.0, 1.0));
    float4 farW = mul(shadowView.invViewProj, float4(i.ndc, 1.0, 1.0));
    float3 origin = nearW.xyz / nearW.w;
    float3 far = farW.xyz / farW.w;
    float span = length(far - origin);
    Hit hit = traceScene(origin, shadowView.direction);
    DepthOut o;
    o.depth = hit.found ? saturate(hit.t / span) : 1.0;
    return o;
}
