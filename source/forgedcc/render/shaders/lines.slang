// The pass `lines` (docs/renderer/readable-data.md): outlines and cavity as
// one factor a pixel, which the tone map multiplies the picture by. passes/lines.cc describes both.
import frame;

struct LinesData
{
    float4 outline; // x: strength; y: width in pixels; z: the smooth angle in radians; w: 1 when on
    float4 cavity;  // x: ridge; y: valley; z: width in pixels; w: 1 when on
    float4 sharpen;
};

[[vk::binding(0, 0)]] ConstantBuffer<ViewData> view;
[[vk::binding(1, 0)]] ConstantBuffer<LinesData> lines;
[[vk::binding(2, 0)]] Texture2D<float> depthTexture;   // linear view depth; 0 where nothing is drawn
[[vk::binding(3, 0)]] Texture2D<float4> normalTexture; // world normals
[[vk::binding(4, 0)]] Texture2D<uint> idTexture;
[[vk::binding(5, 0)]] Texture2D<uint> faceTexture;     // the face number plus 1; a 1×1 zero without faces
[[vk::binding(6, 0)]] Texture2D<uint> copyTexture;     // which copy, 0 for none; there when faces are

// Widths arrive in pixels, already scaled by the picture's height / 512 and checked in C++ (at most 8 there), so
// the largest is 8 × 16384 / 512 = 256. This only guards the loops; it never thins a valid width.
static const int kMaxWidth = 256;

[shader("vertex")]
float4 fullscreenVertex(uint id : SV_VertexID) : SV_Position
{
    const float2 uv = float2(float((id << 1) & 2), float(id & 2));
    return float4(uv * 2.0 - 1.0, 0.0, 1.0);
}

// What the prepass drew at one pixel, and its point relative to the camera's origin.
struct Surface
{
    bool hit;
    float depth;
    float3 position;
    float3 normal;
    uint id;
    uint face;
    uint copy;
};

// The point at linear depth @p depth on the ray through @p pixel, as ao.slang finds it.
float3 positionAt(float2 pixel, float depth, float2 size)
{
    float2 ndc = float2(pixel.x / size.x * 2.0 - 1.0, 1.0 - pixel.y / size.y * 2.0);
    float4 a = mul(view.invViewProj, float4(ndc, 1.0, 1.0));
    float4 b = mul(view.invViewProj, float4(ndc, 0.5, 1.0));
    float3 start = a.xyz / a.w;
    float3 ray = b.xyz / b.w - start;
    return start + ray * ((depth - dot(start, view.forward.xyz)) / dot(ray, view.forward.xyz));
}

// Outside the picture counts as no surface.
Surface surfaceAt(int2 p, int2 size, uint2 faceSize)
{
    Surface s;
    s.hit = false;
    s.depth = 0.0;
    s.position = float3(0.0, 0.0, 0.0);
    s.normal = float3(0.0, 0.0, 1.0);
    s.id = 0;
    s.face = 0;
    s.copy = 0;
    if (any(p < int2(0, 0)) || any(p >= size))
        return s;
    s.depth = depthTexture.Load(int3(p, 0));
    s.hit = s.depth > 0.0;
    if (!s.hit)
        return s;
    s.position = positionAt(float2(p) + 0.5, s.depth, float2(size));
    s.normal = normalize(normalTexture.Load(int3(p, 0)).xyz);
    s.id = idTexture.Load(int3(p, 0));
    const bool faces = all(uint2(p) < faceSize);
    s.face = faces ? faceTexture.Load(int3(p, 0)) : 0u;
    s.copy = faces ? copyTexture.Load(int3(p, 0)) : 0u;
    return s;
}

// Two copies of a mesh in one object are as much apart as two objects.
bool sameObject(Surface a, Surface b)
{
    return a.id == b.id && a.copy == b.copy;
}

// Whether @p a and @p b lie on one surface: each is as far from the other's plane as the angle between their normals
// explains (a crease between them), with room for the normals' half-float rounding. Parallel faces apart are not.
bool together(Surface a, Surface b, float sinAngle)
{
    const float3 d = b.position - a.position;
    const float apart = length(d);
    const float off = abs(dot(d, a.normal)) + abs(dot(d, b.normal));
    return off <= apart * (1.25 * sinAngle + 0.01) + 1e-6 * a.depth;
}

float angleBetween(float3 n, float3 m)
{
    return acos(clamp(dot(n, m), -1.0, 1.0));
}

// How much of a line @p p has, from 0 to 1.
float outlineAt(Surface p, int2 pixel, int2 size, uint2 faceSize)
{
    const int width = clamp(int(round(lines.outline.y)), 1, kMaxWidth);
    const float smooth = lines.outline.z;
    float line = 0.0;
    // Right, lower, and the two lower diagonals: these find changes of object or face, which only one side takes.
    // Their opposites too, for jumps in depth, which the nearer side takes.
    const int2 dirs[8] = { int2(1, 0), int2(0, 1), int2(1, 1), int2(-1, 1),
                           int2(-1, 0), int2(0, -1), int2(-1, -1), int2(1, -1) };
    for (int k = 1; k <= width; k++)
    {
        for (int i = 0; i < 8; i++)
        {
            const int2 at = pixel + dirs[i] * k;
            if (any(at < int2(0, 0)) || any(at >= size))
                continue;
            const Surface q = surfaceAt(at, size, faceSize);
            if (!q.hit)
            {
                line = 1.0; // the silhouette, against the background
                continue;
            }
            const float angle = angleBetween(p.normal, q.normal);
            if (!together(p, q, sin(angle)))
            {
                if (p.depth < q.depth)
                    line = 1.0; // a jump in depth, or a step between parallel faces: the nearer side takes it
                continue;
            }
            const bool otherObject = !sameObject(p, q);
            const bool otherFace = q.face != p.face;
            if (i < 4 && (otherObject || otherFace))
            {
                const float fade = otherObject ? 1.0 : smoothstep(0.5 * smooth, smooth, angle);
                line = max(line, smooth <= 0.0 ? 1.0 : fade);
            }
        }
    }
    return line;
}

// The cavity's factor: 1 flat, above 1 convex, below 1 concave.
float cavityAt(Surface p, int2 pixel, int2 size, uint2 faceSize)
{
    const int width = clamp(int(round(lines.cavity.z)), 1, kMaxWidth);
    float bend = 0.0;
    const int2 axes[2] = { int2(1, 0), int2(0, 1) };
    for (int i = 0; i < 2; i++)
    {
        const Surface a = surfaceAt(pixel - axes[i] * width, size, faceSize);
        const Surface b = surfaceAt(pixel + axes[i] * width, size, faceSize);
        if (!a.hit || !b.hit || !sameObject(a, p) || !sameObject(b, p))
            continue;
        if (!together(p, a, sin(angleBetween(p.normal, a.normal))) ||
            !together(p, b, sin(angleBetween(p.normal, b.normal))))
            continue;
        const float3 along = b.position - a.position;
        const float len = length(along);
        if (len <= 0.0)
            continue;
        // Convex: the normals turn the way the surface goes.
        bend += dot(b.normal - a.normal, along / len);
    }
    return 1.0 + lines.cavity.x * saturate(bend) - lines.cavity.y * saturate(-bend);
}

[shader("fragment")]
float linesFragment(float4 position : SV_Position) : SV_Target
{
    uint w, h, fw, fh;
    depthTexture.GetDimensions(w, h);
    faceTexture.GetDimensions(fw, fh);
    const int2 size = int2(int(w), int(h));
    const int2 pixel = int2(position.xy);
    const Surface p = surfaceAt(pixel, size, uint2(fw, fh));
    if (!p.hit)
        return 1.0;
    float factor = 1.0;
    if (lines.outline.w != 0.0)
        factor *= 1.0 - lines.outline.x * outlineAt(p, pixel, size, uint2(fw, fh));
    if (lines.cavity.w != 0.0)
        factor *= cavityAt(p, pixel, size, uint2(fw, fh));
    return factor;
}
