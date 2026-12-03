// Image-based lighting's compute shaders (C2, docs/plans/2026-12-01-c2-offscreen-pbr.md). Step 3
// has the split-sum lookup table: for NoV and roughness at each texel's centre, the scale A and
// bias B of F0 in the specular integral, ∫ f cos = F0 A + B, by importance sampling GGX.
import brdf;
import sampling;

static const uint kLutSize = 128;
static const uint kLutSamples = 1024;

[[vk::binding(0, 0)]] [format("rgba16f")] WTexture2D<float4> lutOut;

// With pdf(l) = D (n.h) / (4 v.h), each sample adds V F (n.l) 4 (v.h) / (n.h), split into the
// parts with and without the Fresnel term Fc = (1 - v.h)^5.
float2 integrateBrdf(float NoV, float roughness)
{
    float3 v = float3(sqrt(1.0 - NoV * NoV), 0.0, NoV);
    float alpha = roughnessToAlpha(roughness);
    float a = 0.0;
    float b = 0.0;
    for (uint i = 0; i < kLutSamples; i++)
    {
        float2 xi = float2((float(i) + 0.5) / float(kLutSamples), radicalInverse(i));
        float3 h = sampleGgx(xi, alpha);
        float VoH = dot(v, h);
        float3 l = 2.0 * VoH * h - v;
        float NoL = saturate(l.z);
        if (NoL > 0.0)
        {
            VoH = saturate(VoH);
            float g = 4.0 * V_SmithGGXCorrelated(NoV, NoL, alpha) * NoL * VoH / h.z;
            float fc = pow(1.0 - VoH, 5.0);
            a += (1.0 - fc) * g;
            b += fc * g;
        }
    }
    return float2(a, b) / float(kLutSamples);
}

[shader("compute")]
[numthreads(8, 8, 1)]
void brdfLutCompute(uint3 id : SV_DispatchThreadID)
{
    if (id.x >= kLutSize || id.y >= kLutSize)
    {
        return;
    }
    float NoV = (float(id.x) + 0.5) / float(kLutSize);
    float roughness = (float(id.y) + 0.5) / float(kLutSize);
    lutOut.Store(id.xy, float4(integrateBrdf(NoV, roughness), 0.0, 1.0));
}
