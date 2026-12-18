// The shader nodes' code (C4, docs/plans/2026-12-13-c4-shading-networks.md §5): what a compiled shading
// network (render/network/compile.h) calls. Every generated program imports this module, which brings
// mesh_interface's bindings and lighting (reachingAt, litBy) with it.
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

// ---- Converters. A code param (an operation, a blend) is a constant in the generated call, so the
// compiler folds the switch away. tests/render/node_reference.cc is the same code in C++: change both. ----

public float nodeMath(float a, float b, int op)
{
    switch (op)
    {
    case 0: return a + b;
    case 1: return a - b;
    case 2: return a * b;
    case 3: return b == 0.0 ? 0.0 : a / b;
    case 4:
        // A negative base: only a whole exponent has a real power.
        if (a >= 0.0)
            return pow(a, b);
        if (b != floor(b))
            return 0.0;
        return (fmod(abs(b), 2.0) == 1.0 ? -1.0 : 1.0) * pow(-a, b);
    case 5: return min(a, b);
    case 6: return max(a, b);
    case 7: return abs(a);
    case 8: return floor(a);
    case 9: return a - floor(a);
    case 10: return sin(a);
    default: return cos(a);
    }
}

float3 safeDivide(float3 a, float3 b)
{
    return float3(b.x == 0.0 ? 0.0 : a.x / b.x, b.y == 0.0 ? 0.0 : a.y / b.y, b.z == 0.0 ? 0.0 : a.z / b.z);
}

// Vector Math's Vector output; 0 for the operations that give a Value.
public float3 vectorMathVector(float3 a, float3 b, float scale, int op)
{
    switch (op)
    {
    case 0: return a + b;
    case 1: return a - b;
    case 2: return a * b;
    case 3: return safeDivide(a, b);
    case 4: return a * scale;
    case 6: return cross(a, b);
    case 7:
    {
        float l = length(a);
        return l == 0.0 ? float3(0.0) : a / l;
    }
    default: return float3(0.0);
    }
}

// Vector Math's Value output; 0 for the operations that give a Vector.
public float vectorMathValue(float3 a, float3 b, int op)
{
    switch (op)
    {
    case 5: return dot(a, b);
    case 8: return length(a);
    case 9: return distance(a, b);
    default: return 0.0;
    }
}

float overlay(float a, float b, float f)
{
    return a < 0.5 ? a * (1.0 - f + 2.0 * f * b) : 1.0 - (1.0 - f + 2.0 * f * (1.0 - b)) * (1.0 - a);
}

// Blender's Mix Color: Factor clamped to 0 to 1; B blended into A by `blend`.
public float3 mixColor(float factor, float3 a, float3 b, int blend, bool clampResult)
{
    float f = saturate(factor);
    float3 r;
    switch (blend)
    {
    case 0: r = lerp(a, b, f); break;
    case 1: r = a + f * b; break;
    case 2: r = lerp(a, a * b, f); break;
    case 3: r = a - f * b; break;
    case 4: r = 1.0 - (1.0 - f + f * (1.0 - b)) * (1.0 - a); break;
    case 5: r = float3(overlay(a.x, b.x, f), overlay(a.y, b.y, f), overlay(a.z, b.z, f)); break;
    case 6: r = lerp(a, min(a, b), f); break;
    default: r = lerp(a, max(a, b), f); break;
    }
    return clampResult ? saturate(r) : r;
}

// ---- Color Ramp. Its stops are values (render/network/compile.cc writes them, sorted by position): at
// `at`, the count in x; then a float4 per stop, (position, r, g, b), for 32; then their alphas, four to a
// float4. Before the first stop, its color; after the last, the last's. ----

public static const int kRampStops = 32;

float4 rampStop(uint at, int k)
{
    float4 p = materialValues[at + 1 + uint(k)];
    float alpha = materialValues[at + 1 + uint(kRampStops) + uint(k / 4)][k % 4];
    return float4(p.yzw, alpha);
}

public float4 colorRamp(uint at, float factor, int interpolation)
{
    int count = int(materialValues[at].x);
    if (factor <= materialValues[at + 1].x || count == 1)
        return rampStop(at, 0);
    for (int k = 0; k + 1 < count; k++)
    {
        float p0 = materialValues[at + 1 + uint(k)].x;
        float p1 = materialValues[at + 2 + uint(k)].x;
        if (factor < p1)
        {
            if (interpolation == 1)
                return rampStop(at, k);
            float t = p1 > p0 ? (factor - p0) / (p1 - p0) : 1.0;
            if (interpolation == 2)
                t = t * t * (3.0 - 2.0 * t);
            return lerp(rampStop(at, k), rampStop(at, k + 1), t);
        }
    }
    return rampStop(at, count - 1);
}

// ---- Noise Texture: Perlin's gradient noise, hashed by pcg3d (Jarzynski and Olano, 2020), summed over
// octaves. Detail is the octaves after the first, up to 15; its fraction blends in one more. ----

uint3 pcg3d(uint3 v)
{
    v = v * 1664525u + 1013904223u;
    v.x += v.y * v.z;
    v.y += v.z * v.x;
    v.z += v.x * v.y;
    v ^= v >> 16u;
    v.x += v.y * v.z;
    v.y += v.z * v.x;
    v.z += v.x * v.y;
    return v;
}

// One of the cube's 12 edge directions, dotted with `d`: (±x ±y), (±x ±z) or (±y ±z). A negative cell
// wraps to uint, as uint32_t(int32_t) does in C++.
float gradientDot(int3 cell, float3 d)
{
    uint h = pcg3d(uint3(cell)).x % 12u;
    float u = h < 8u ? d.x : d.y;
    float v = h < 4u ? d.y : d.z;
    return ((h & 1u) != 0u ? -u : u) + ((h & 2u) != 0u ? -v : v);
}

float fade(float t)
{
    return t * t * t * (t * (t * 6.0 - 15.0) + 10.0);
}

public float perlin(float3 p)
{
    float3 fl = floor(p);
    int3 c = int3(fl);
    float3 f = p - fl;
    float3 u = float3(fade(f.x), fade(f.y), fade(f.z));
    float x00 = lerp(gradientDot(c, f), gradientDot(c + int3(1, 0, 0), f - float3(1, 0, 0)), u.x);
    float x10 = lerp(gradientDot(c + int3(0, 1, 0), f - float3(0, 1, 0)),
                     gradientDot(c + int3(1, 1, 0), f - float3(1, 1, 0)), u.x);
    float x01 = lerp(gradientDot(c + int3(0, 0, 1), f - float3(0, 0, 1)),
                     gradientDot(c + int3(1, 0, 1), f - float3(1, 0, 1)), u.x);
    float x11 = lerp(gradientDot(c + int3(0, 1, 1), f - float3(0, 1, 1)),
                     gradientDot(c + int3(1, 1, 1), f - float3(1, 1, 1)), u.x);
    return lerp(lerp(x00, x10, u.y), lerp(x01, x11, u.y), u.z);
}

// From 0 to 1, about 0.5 on average.
public float fbm(float3 p, float detail, float roughness)
{
    float d = clamp(detail, 0.0, 15.0);
    int whole = int(floor(d));
    float r = saturate(roughness);
    float amplitude = 1.0, frequency = 1.0, sum = 0.0, norm = 0.0;
    for (int k = 0; k <= whole; k++)
    {
        sum += amplitude * perlin(p * frequency);
        norm += amplitude;
        amplitude *= r;
        frequency *= 2.0;
    }
    float n = sum / norm;
    float part = d - float(whole);
    if (part > 0.0)
    {
        float more = (sum + amplitude * perlin(p * frequency)) / (norm + amplitude);
        n = lerp(n, more, part);
    }
    return 0.5 + 0.5 * n;
}

// rgb: Color, three noises apart; w: Factor.
public float4 noiseTexture(float3 vector, float scale, float detail, float roughness)
{
    float3 p = vector * scale;
    float factor = fbm(p, detail, roughness);
    return float4(factor, fbm(p + float3(37.1, 11.3, 5.7), detail, roughness),
                  fbm(p + float3(-13.9, 29.3, 51.1), detail, roughness), factor);
}
