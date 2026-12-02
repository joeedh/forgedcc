// Evaluates brdf.slang's terms at given scalar inputs, for S2's numeric check against C++.
// The inputs are the terms' own (not vectors), so the GPU and C++ do the same arithmetic on the
// same floats; the geometry (normalize, cross) is checked by the picture instead.
import brdf;

public struct BrdfSample
{
    float4 dots;  // NoV, NoL, NoH, VoH
    float4 extra; // 1 - NoH^2 (from double), roughness, f0, unused
};

StructuredBuffer<BrdfSample> samples;
RWStructuredBuffer<float4> terms; // D, V, F, Lambert

[shader("compute")]
[numthreads(64, 1, 1)]
void brdfEval(uint3 id : SV_DispatchThreadID)
{
    uint count, stride;
    samples.GetDimensions(count, stride);
    if (id.x >= count)
        return;
    BrdfSample s = samples[id.x];
    float alpha = roughnessToAlpha(s.extra.y);
    terms[id.x] = float4(D_GGX(s.dots.z, s.extra.x, alpha), V_SmithGGXCorrelated(s.dots.x, s.dots.y, alpha),
                         F_Schlick(s.dots.w, float3(s.extra.z)).x, Fd_Lambert());
}
