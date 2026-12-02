// A small shading-node library for S2. Generated networks import it and call one function per
// node (strategy §8, §9). Nodes are plain functions of their inputs.
//
// The rule generated code follows (S2's plan, "Shader rules"): every node is evaluated
// unconditionally, and a choice between results is a `select`, never a branch around a
// texture sample. Tint rejects implicit-derivative sampling in non-uniform control flow.
module nodes;

public struct SurfaceOut
{
    public float3 baseColor;
    public float metallic;
    public float roughness;
};

public SurfaceOut materialOutput(float3 baseColor, float metallic, float roughness)
{
    SurfaceOut s;
    s.baseColor = saturate(baseColor);
    s.metallic = saturate(metallic);
    s.roughness = clamp(roughness, 0.02, 1.0);
    return s;
}

public float3 mixColor(float3 a, float3 b, float t)
{
    return lerp(a, b, saturate(t));
}

public float mathAdd(float a, float b) { return a + b; }
public float mathMultiply(float a, float b) { return a * b; }
public float mathSine(float a) { return sin(a); }
public float mathPower(float a, float b) { return pow(max(a, 0.0), b); }
public float mathGreater(float a, float b) { return a > b ? 1.0 : 0.0; }

// Chooses between two already-evaluated results: the uniform-flow form of a condition.
public float3 switchColor(float condition, float3 ifFalse, float3 ifTrue)
{
    return select(condition > 0.5, ifTrue, ifFalse);
}

public float4 textureSample(Texture2D image, SamplerState sampler, float2 uv)
{
    return image.Sample(sampler, uv);
}

// A color ramp with four stops at increasing positions.
public struct ColorRamp
{
    public float4 colors[4];
    public float4 positions;
};

public float3 colorRamp(ColorRamp ramp, float t)
{
    float3 c = ramp.colors[0].rgb;
    [ForceUnroll]
    for (int i = 1; i < 4; i++)
    {
        float lo = ramp.positions[i - 1];
        float hi = ramp.positions[i];
        float k = saturate((t - lo) / max(hi - lo, 1e-6));
        c = select(t > lo, lerp(ramp.colors[i - 1].rgb, ramp.colors[i].rgb, k), c);
    }
    return c;
}

public float2 planarUv(float3 position, float scale)
{
    return position.xz * scale;
}

public float fresnelFactor(float3 n, float3 v, float power)
{
    return pow(1.0 - saturate(dot(n, v)), power);
}
