// Evaluates brdf.slang at given inputs, for S2's numeric check against C++.
import brdf;

public struct BrdfSample
{
    float4 nRoughness; // xyz: unit normal, w: roughness
    float4 v;          // xyz: unit view direction
    float4 l;          // xyz: unit light direction
};

StructuredBuffer<BrdfSample> samples;
RWStructuredBuffer<float4> terms; // D, V, F (f0 = 0.04), diffuse

[shader("compute")]
[numthreads(64, 1, 1)]
void brdfEval(uint3 id : SV_DispatchThreadID)
{
    uint count, stride;
    samples.GetDimensions(count, stride);
    if (id.x >= count)
        return;
    BrdfSample s = samples[id.x];
    BrdfTerms t = evalBrdf(s.nRoughness.xyz, s.v.xyz, s.l.xyz, s.nRoughness.w, float3(0.04));
    terms[id.x] = float4(t.D, t.V, t.F.x, t.diffuse);
}
