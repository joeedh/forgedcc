// Relief from heights: what a compiled network calls for a Bump node. Only networks with one import this module.
//
// The slope of the heights is found by differences: the compiler writes the nodes behind Height four more times, each
// reading places moved half a step along the surface, both ways along two directions (render/network/emit.cc). The slope
// then adds to the linked Normal's as in relief.slang, so a Normal Map and a Bump stack.
module bump;

__exported import relief;

// The directions along which Height is read again: the longer axis of the pixel on the surface, and the one at right
// angles to it. A move along them is one in pixels on the screen, so whatever changes evenly over a triangle (a
// position, a UV) moves by its own derivatives, whichever way it lies.
public struct Moves
{
    // The unit directions in the world.
    public float3 along;
    public float3 beside;
    // Pixels across and down for one unit of length along each.
    public float2 alongPixels;
    public float2 besidePixels;
    // The length of the longer axis; 0 on a face seen from its edge, which gets no relief.
    public float pixel;
};

// @p px and @p py are the derivatives of the position.
public Moves movesOf(float3 px, float3 py)
{
    Moves m;
    m.along = m.beside = float3(0.0);
    m.alongPixels = m.besidePixels = float2(0.0);
    m.pixel = 0.0;
    float most = max(largest(px), largest(py));
    if (!(most > 0.0 && most < 1e30))
        return m;
    float3 x = px / most, y = py / most;
    float xx = dot(x, x), yy = dot(y, y), xy = dot(x, y);
    float sum = xx + yy;
    float apart = length(float2(xx - yy, 2.0 * xy));
    // A pixel about as long as it is wide leans towards the screen's own axis: its longer one would be only rounding,
    // and could turn from pixel to pixel.
    float2 twice = float2(xx - yy + 0.02 * max(sum - apart, 0.0), 2.0 * xy);
    float size = length(twice);
    float2 v = float2(1.0, 0.0);
    if (size > 1e-6 * sum)
    {
        // The cosine and sine of half its angle, each from the larger of the two.
        twice /= size;
        float large = sqrt(0.5 + 0.5 * abs(twice.x));
        float small = twice.y / (2.0 * large);
        v = twice.x >= 0.0 ? float2(large, small) : float2(small, large);
    }
    float2 w = float2(-v.y, v.x);
    float3 a = x * v.x + y * v.y;
    float3 b = x * w.x + y * w.y;
    float la = length(a), lb = length(b);
    if (!(lb > 1e-5 * la))
        return m;
    m.along = a / la;
    m.beside = b / lb;
    m.alongPixels = v / (la * most);
    m.besidePixels = w / (lb * most);
    m.pixel = sqrt(0.5 * (sum + apart)) * most;
    return m;
}

// How many texels one unit of length on the surface crosses, along the direction of the image in which it is most. 0 for
// a place that doesn't change along the surface, or only by rounding: such an image asks for no step.
float texelsAt(Moves m, Texture2D<float4> t, float2 uv, float2 dx, float2 dy)
{
    float change = max(max(abs(dx.x), abs(dx.y)), max(abs(dy.x), abs(dy.y)));
    if (!(change > 1e-6 * max(max(abs(uv.x), abs(uv.y)), 1.0)))
        return 0.0;
    float width, height;
    t.GetDimensions(width, height);
    float2 along = dx * m.alongPixels.x + dy * m.alongPixels.y;
    float2 beside = dx * m.besidePixels.x + dy * m.besidePixels.y;
    return max(length(float2(along.x, beside.x)) * width, length(float2(along.y, beside.y)) * height);
}

public float texelsFlat(Moves m, Texture2D<float4> t, float2 uv, float2 dx, float2 dy, float2 flags)
{
    return flags.x < 0.5 ? 0.0 : texelsAt(m, t, uv, dx, dy);
}

public float texelsBox(Moves m, Texture2D<float4> t, float3 v, float3 n, float3 dx, float3 dy, float blend, float2 flags)
{
    if (flags.x < 0.5)
        return 0.0;
    float3 weights = boxWeights(n, blend);
    float most = 0.0;
    for (int axis = 0; axis < 3; axis++)
    {
        Side side = sideOf(axis, weights, v, n, dx, dy);
        if (side.weight > 0.0)
            most = max(most, texelsAt(m, t, side.uv, side.dx, side.dy));
    }
    return most;
}

// How far apart opposite places are: the pixel's longer axis, but at least a texel of the finest image, which crosses
// @p texels a unit. Closer than a texel a linear filter gives a flat facet for each, and its weights show as steps.
public float stepOf(Moves m, float texels)
{
    return texels > 0.0 ? clamp(1.0 / texels, m.pixel, 256.0 * m.pixel) : m.pixel;
}

// ---- Image Texture at a moved place. The place that isn't moved decides which sides count, the mipmap, and whether it
// is outside a Clip image, so none of them makes an edge in the heights. ----

float4 readBeside(Texture2D<float4> t, SamplerState s, float2 moved, float2 uv, float2 dx, float2 dy, int extension, float2 flags)
{
    if (!insideImage(uv, dx, dy, extension))
        return float4(0.0);
    return imageRead(t, s, moved, dx, dy, extension == 2 ? 1 : extension, flags); // Clip's sampler goes on at the edge
}

public float4 imageFlatBeside(Texture2D<float4> t, SamplerState s, float2 moved, float2 uv, float2 dx, float2 dy,
                              int extension, float2 flags)
{
    return readBeside(t, s, moved, uv, dx, dy, extension, flags);
}

public float4 imageBoxBeside(Texture2D<float4> t, SamplerState s, float3 moved, float3 v, float3 n, float3 dx, float3 dy,
                             float blend, int extension, float2 flags)
{
    float3 weights = boxWeights(n, blend);
    float4 sum = float4(0.0);
    for (int axis = 0; axis < 3; axis++)
    {
        Side side = sideOf(axis, weights, v, n, dx, dy);
        if (side.weight > 0.0)
        {
            float2 at = sideOf(axis, weights, moved, n, dx, dy).uv;
            sum += side.weight * readBeside(t, s, at, side.uv, side.dx, side.dy, extension, flags);
        }
    }
    return sum;
}

// ---- The normal ----

// The surface's normal leant by the slope of the heights @p h, read half of @p size along, against, beside and against
// beside. @p under is the linked Normal, of length 0 for none: its slope and the bump's are added.
public float3 bumped(Moves m, float size, float4 h, float strength, float distance, float3 normal, float3 under)
{
    float3 n = normalize(normal);
    float u2 = dot(under, under);
    float3 u = u2 > 1e-20 && u2 < 1e30 ? under * rsqrt(u2) : n;
    if (!(size > 0.0))
        return u;
    float2 rise = float2(h.x - h.y, h.z - h.w) / size * (saturate(strength) * distance);
    // The vector at right angles to n that rises so along the two directions, which lie in the triangle.
    float facing = dot(m.along, cross(m.beside, n));
    float3 slope = (cross(m.beside, n) * rise.x + cross(n, m.along) * rise.y) *
                   ((facing < 0.0 ? -1.0 : 1.0) / max(abs(facing), 0.05));
    float steep = largest(slope);
    // Heights that aren't finite give no relief.
    if (!(steep > 0.0 && steep < 1e15))
        return u;
    float z = dot(u, n);
    return normalize(n + (u - n * z) / max(z, 1.0 / 128.0) - slope);
}
