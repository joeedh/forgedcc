// The pass `lines` (docs/renderer/readable-data.md): outlines and cavity as
// one factor a pixel, which the tone map multiplies the picture by. passes/lines.cc describes both. The prepass with
// face numbers makes every texture it reads, so they all have the picture's size.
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
[[vk::binding(5, 0)]] Texture2D<uint> faceTexture;     // the face number plus 1, 0 for none
[[vk::binding(6, 0)]] Texture2D<uint> copyTexture;     // which copy, 0 for none
[[vk::binding(7, 0)]] Texture2D<uint> planeTexture;    // the normal of the pixel's triangle, packed by mesh.slang

// Widths arrive in pixels, already scaled by the picture's height / 512 and checked in C++ (at most 8 there), so
// the largest is 8 × 16384 / 512 = 256. This only guards the loops; it never thins a valid width.
static const int kMaxWidth = 256;

// Right, lower, and the two lower diagonals, then their opposites.
static const int2 kDirs[8] = { int2(1, 0), int2(0, 1), int2(1, 1), int2(-1, 1),
                               int2(-1, 0), int2(0, -1), int2(-1, -1), int2(1, -1) };
static const float kSoftCos = 0.93937; // the cosine of 20 degrees: an edge below that angle is soft

[shader("vertex")]
float4 fullscreenVertex(uint id : SV_VertexID) : SV_Position
{
    const float2 uv = float2(float((id << 1) & 2), float(id & 2));
    return float4(uv * 2.0 - 1.0, 0.0, 1.0);
}

// What the prepass drew at one pixel.
struct Surface
{
    bool hit;
    float depth;
    float3 position; // from the eye, or in an orthographic view from a point that is the same for all pixels
    float3 normal; // the shading normal
    float3 plane;  // the normal of its triangle
    float2 slope;  // how much its plane's nearness() changes from a pixel to the next, along x and along y
    uint id;
    uint face;
    uint copy;
};

bool orthographic()
{
    return all(view.viewProj[3].xyz == float3(0.0, 0.0, 0.0));
}

// What changes evenly across the picture on a plane, and falls with the depth: 1 / depth, or -depth in an
// orthographic view.
float nearness(float depth)
{
    return orthographic() ? -depth : 1.0 / depth;
}

// The point at depth 1 on the ray through the picture's upper left corner, and how far it moves from a pixel to the next,
// along x and along y. An orthographic view has the same steps at every depth.
static float3 cornerRay;
static float3 stepX;
static float3 stepY;

// From the matrix's rows, not from two points: those of a far orthographic camera are too large to subtract in float.
// An accumulated frame's matrix is shifted by less than a pixel, which adds some of the view's direction to the rows.
void findSteps(float2 size)
{
    const float3 f = view.forward.xyz;
    const float2 shift = float2(dot(view.viewProj[0].xyz, f), dot(view.viewProj[1].xyz, f));
    float3 x = view.viewProj[0].xyz - f * shift.x;
    float3 y = view.viewProj[1].xyz - f * shift.y;
    x /= dot(x, x);
    y /= dot(y, y);
    stepX = x * (2.0 / size.x);
    stepY = y * (-2.0 / size.y);
    cornerRay = f + x * (-1.0 - shift.x) + y * (1.0 - shift.y);
}

float3 positionAt(float2 pixel, float depth)
{
    const float3 across = stepX * pixel.x + stepY * pixel.y;
    return orthographic() ? view.forward.xyz * depth + across : (cornerRay + across) * depth;
}

// Surface.slope of the plane with the normal @p plane through @p position.
float2 slopeOf(float3 plane, float3 position)
{
    // A plane seen exactly edge-on would divide by zero.
    float facing = dot(plane, orthographic() ? view.forward.xyz : position);
    const float least = 1e-7 * (orthographic() ? 1.0 : length(position));
    facing = abs(facing) < least ? least : facing;
    return float2(dot(plane, stepX), dot(plane, stepY)) / facing;
}

// The reverse of mesh.slang's packPlane.
float3 unpackPlane(uint p)
{
    const float2 e = (float2(float(p & 0xffff), float(p >> 16)) - 32768.0) / 32767.0;
    float3 n = float3(e, 1.0 - abs(e.x) - abs(e.y));
    if (n.z < 0.0)
        n.xy = (1.0 - abs(n.yx)) * float2(n.x >= 0.0 ? 1.0 : -1.0, n.y >= 0.0 ? 1.0 : -1.0);
    return normalize(n);
}

// Outside the picture counts as no surface.
Surface surfaceAt(int2 p, int2 size)
{
    Surface s;
    s.hit = false;
    s.depth = 0.0;
    s.position = float3(0.0, 0.0, 0.0);
    s.normal = float3(0.0, 0.0, 1.0);
    s.plane = s.normal;
    s.slope = float2(0.0, 0.0);
    s.id = 0;
    s.face = 0;
    s.copy = 0;
    if (any(p < int2(0, 0)) || any(p >= size))
        return s;
    s.depth = depthTexture.Load(int3(p, 0));
    s.hit = s.depth > 0.0;
    if (!s.hit)
        return s;
    s.position = positionAt(float2(p) + 0.5, s.depth);
    s.normal = normalize(normalTexture.Load(int3(p, 0)).xyz);
    s.id = idTexture.Load(int3(p, 0));
    s.plane = unpackPlane(planeTexture.Load(int3(p, 0)));
    s.slope = slopeOf(s.plane, s.position);
    s.face = faceTexture.Load(int3(p, 0));
    s.copy = copyTexture.Load(int3(p, 0));
    return s;
}

// Two copies of a mesh in one object are as much apart as two objects.
bool sameObject(Surface a, Surface b)
{
    return a.id == b.id && a.copy == b.copy;
}

// Whether the edge between two surfaces is a soft one, by their planes or by their shading normals.
bool softly(Surface a, Surface b)
{
    return max(dot(a.plane, b.plane), dot(a.normal, b.normal)) > kSoftCos;
}

// The sine of the angle between their planes.
float tiltBetween(Surface a, Surface b)
{
    return length(cross(a.plane, b.plane));
}

// Those of the pixel's 8 neighbours that belong to the same bent surface, and the largest tilt of one. Most pixels never
// need them, so planesReach() looks for them the first time it does.
static bool aroundFound;
static Surface around[8];
static int aroundCount;
static float aroundTilt;

void findAround(Surface p, int2 pixel, int2 size)
{
    aroundFound = true;
    aroundCount = 0;
    aroundTilt = 0.0;
    for (int i = 0; i < 8; i++)
    {
        const Surface r = surfaceAt(pixel + kDirs[i], size);
        if (!r.hit || !sameObject(r, p) || !softly(r, p))
            continue;
        aroundTilt = max(aroundTilt, tiltBetween(r, p));
        around[aroundCount++] = r;
    }
}

// A pixel's height at the depth of @p p.
float pixelAt(Surface p)
{
    return length(stepY) * (orthographic() ? 1.0 : p.depth);
}

// How much nearness() changes at @p p over a depth of @p pixels of its pixels, and a millionth of its depth for rounding.
float roomAt(Surface p, float pixels)
{
    return (pixels * pixelAt(p) + 1e-6 * p.depth) / (orthographic() ? 1.0 : p.depth * p.depth);
}

// Whether nearness changes from the pixel's surface @p p to @p q, at the pixel @p at, @p way from it, by what the planes
// between them give, those of the two and of the bent surface around p. A triangle narrower than a pixel may have no
// pixel to give its plane. For it a small offset passes on one object.
bool planesReach(Surface p, Surface q, int2 at, int2 way, int2 size)
{
    const float2 w = float2(way);
    const float pixels = length(w);
    const float change = nearness(q.depth) - nearness(p.depth);
    const float pixel = pixelAt(p);
    const float room = roomAt(p, 0.05 * pixels);
    const float atP = dot(p.slope, w), atQ = dot(q.slope, w);
    float low = min(atP, atQ), high = max(atP, atQ);
    if (change >= low - room && change <= high + room)
        return true;
    if (!sameObject(p, q))
        return false;
    if (!aroundFound)
        findAround(p, at - way, size);
    for (int i = 0; i < aroundCount; i++)
    {
        if (!softly(around[i], q))
            continue;
        const float s = dot(around[i].slope, w);
        low = min(low, s);
        high = max(high, s);
    }
    if (change >= low - room && change <= high + room)
        return true;
    const float tilt = max(aroundTilt, softly(p, q) ? tiltBetween(p, q) : 0.0);
    const float3 d = q.position - p.position;
    const float off = abs(dot(d, p.plane)) + abs(dot(d, q.plane));
    return off <= min(length(d), 4.0 * pixel * pixels) * min(max(0.2, tilt), 2.0 * tilt);
}

// Whether @p q lies behind a crest of its own object that ends at @p p. Just before a crest the ground is seen nearly
// edge-on, so its plane reaches nearly any depth behind it. On one surface, that of q and what follows it would go
// about as steeply. The 3 pixels of depth keep small bends out.
bool behindCrest(Surface p, Surface q, int2 at, int2 way, int2 size)
{
    if (p.depth >= q.depth || !sameObject(p, q))
        return false;
    const float2 w = float2(way);
    const float drop = nearness(p.depth) - nearness(q.depth) - roomAt(p, 3.0 * length(w));
    if (drop <= -dot(q.slope, w))
        return false;
    for (int i = 0; i < 8; i++)
    {
        if (dot(float2(kDirs[i]), float2(sign(way))) < 0.0)
            continue;
        const Surface r = surfaceAt(at + kDirs[i], size);
        if (!r.hit || !sameObject(r, p) || drop <= -dot(r.slope, w))
            return false;
    }
    return true;
}

// Whether the pixel's surface @p p and @p q, at the pixel @p at, @p way from it, are one surface.
bool together(Surface p, Surface q, int2 at, int2 way, int2 size)
{
    return planesReach(p, q, at, way, size) && !behindCrest(p, q, at, way, size);
}

float angleBetween(float3 n, float3 m)
{
    return acos(clamp(dot(n, m), -1.0, 1.0));
}

// How much of a line @p p has, from 0 to 1.
float outlineAt(Surface p, int2 pixel, int2 size)
{
    const int width = clamp(int(round(lines.outline.y)), 1, kMaxWidth);
    const float smooth = lines.outline.z;
    float line = 0.0;
    // The first 4 directions find changes of object or face, which only one side takes. All 8 find jumps in depth,
    // which the nearer side takes.
    for (int k = 1; k <= width; k++)
    {
        for (int i = 0; i < 8; i++)
        {
            const int2 way = kDirs[i] * k;
            const int2 at = pixel + way;
            if (any(at < int2(0, 0)) || any(at >= size))
                continue;
            const Surface q = surfaceAt(at, size);
            if (!q.hit)
            {
                line = 1.0; // the silhouette, against the background
                continue;
            }
            if (!together(p, q, at, way, size))
            {
                if (p.depth < q.depth)
                    line = 1.0; // a jump in depth, or a step between parallel faces: the nearer side takes it
                continue;
            }
            const bool otherObject = !sameObject(p, q);
            const bool otherFace = q.face != p.face;
            if (i < 4 && (otherObject || otherFace))
            {
                const float angle = angleBetween(p.normal, q.normal);
                const float fade = otherObject ? 1.0 : smoothstep(0.5 * smooth, smooth, angle);
                line = max(line, smooth <= 0.0 ? 1.0 : fade);
            }
        }
    }
    return line;
}

// The cavity's factor: 1 flat, above 1 convex, below 1 concave.
float cavityAt(Surface p, int2 pixel, int2 size)
{
    const int width = clamp(int(round(lines.cavity.z)), 1, kMaxWidth);
    float bend = 0.0;
    const int2 axes[2] = { int2(1, 0), int2(0, 1) };
    for (int i = 0; i < 2; i++)
    {
        const int2 way = axes[i] * width;
        const Surface a = surfaceAt(pixel - way, size);
        const Surface b = surfaceAt(pixel + way, size);
        if (!a.hit || !b.hit || !sameObject(a, p) || !sameObject(b, p))
            continue;
        if (!together(p, a, pixel - way, -way, size) || !together(p, b, pixel + way, way, size))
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
    uint w, h;
    depthTexture.GetDimensions(w, h);
    const int2 size = int2(int(w), int(h));
    const int2 pixel = int2(position.xy);
    findSteps(float2(size));
    const Surface p = surfaceAt(pixel, size);
    if (!p.hit)
        return 1.0;
    aroundFound = false;
    float factor = 1.0;
    if (lines.outline.w != 0.0)
        factor *= 1.0 - lines.outline.x * outlineAt(p, pixel, size);
    if (lines.cavity.w != 0.0)
        factor *= cavityAt(p, pixel, size);
    return factor;
}
