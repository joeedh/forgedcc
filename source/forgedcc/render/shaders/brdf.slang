// The BRDF terms (from S2's PBR shader), as plain functions of their inputs (strategy §9: kept
// differentiable later at no cost). Metallic-roughness, after Filament's formulation.
module brdf;

public static const float kPi = 3.14159265358979;

// The area lights' table (render/data/ggx_area_64.bin) is fitted to D · V · cos below. When that changes, change
// tools/fit_ltc/fit.cc too and run the tool again (docs/building.md).

// GGX normal distribution. `oneMinusNoH2` is 1 - (n.h)^2, passed as |n x h|^2 so that it
// keeps its precision near the specular peak, where 1 - NoH * NoH cancels in f32.
public float D_GGX(float NoH, float oneMinusNoH2, float alpha)
{
    float a = NoH * alpha;
    float k = alpha / (oneMinusNoH2 + a * a);
    return k * k * (1.0 / kPi);
}

// Height-correlated Smith visibility, V = G / (4 NoV NoL).
public float V_SmithGGXCorrelated(float NoV, float NoL, float alpha)
{
    float a2 = alpha * alpha;
    float ggxL = NoV * sqrt((NoL - NoL * a2) * NoL + a2);
    float ggxV = NoL * sqrt((NoV - NoV * a2) * NoV + a2);
    return 0.5 / (ggxV + ggxL);
}

public float3 F_Schlick(float VoH, float3 f0)
{
    float f = pow(1.0 - VoH, 5.0);
    return f + f0 * (1.0 - f);
}

public float Fd_Lambert()
{
    return 1.0 / kPi;
}

// Perceptual roughness to GGX alpha, clamped so the peak stays finite in f32.
public float roughnessToAlpha(float roughness)
{
    float r = max(roughness, 0.02);
    return r * r;
}

public struct BrdfTerms
{
    public float D;
    public float V;
    public float3 F;
    public float diffuse;
};

// The terms for unit normal n, view v and light l.
public BrdfTerms evalBrdf(float3 n, float3 v, float3 l, float roughness, float3 f0)
{
    float3 h = normalize(v + l);
    float NoV = abs(dot(n, v)) + 1e-5;
    float NoL = saturate(dot(n, l));
    float NoH = saturate(dot(n, h));
    float VoH = saturate(dot(v, h));
    float3 nxh = cross(n, h);
    float alpha = roughnessToAlpha(roughness);
    BrdfTerms t;
    t.D = D_GGX(NoH, dot(nxh, nxh), alpha);
    t.V = V_SmithGGXCorrelated(NoV, NoL, alpha);
    t.F = F_Schlick(VoH, f0);
    t.diffuse = Fd_Lambert();
    return t;
}
