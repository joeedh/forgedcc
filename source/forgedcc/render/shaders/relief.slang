// Relief from normal maps: what a compiled network calls for a Normal Map node, and for a Principled node whose Normal is
// linked. Only such networks, and those with a Bump node (bump.slang), import this module.
//
// Relief is a slope along the surface: a vector at right angles to its own normal n. Slopes add up, so blended sides and
// Strength are sums and products, and the new normal is normalize(n - slopes) (Mikkelsen, "Surface Gradient-Based Bump
// Mapping Framework", 2020). tests/render/relief/relief_reference.cc finds the same normals in C++, with directions from the
// object's matrix instead of derivatives: change both.
module relief;

__exported import nodes;

// ---- Directions on the surface. There are no stored tangents: they come from the derivatives of the position and of the
// place in the image, so they work without UVs, and mirrored images, objects and copies need no case of their own. ----

// One pixel on the surface: a value that changes by (a, b) towards the next pixels grows along a · across + b · down.
struct Pixel
{
    float3 n; // the surface's own normal, unit
    float3 across;
    float3 down;
};

// @p px and @p py are the derivatives of the position. Their size doesn't matter, only the directions made with them.
Pixel pixelOn(float3 normal, float3 px, float3 py)
{
    Pixel p;
    p.n = normalize(normal);
    float most = max(length(px), length(py));
    float k = most > 0.0 ? 1.0 / most : 0.0;
    float3 a = cross(py * k, p.n);
    float3 b = cross(p.n, px * k);
    float turned = dot(px, a) < 0.0 ? -1.0 : 1.0;
    p.across = a * turned;
    p.down = b * turned;
    return p;
}

// The unit direction in which a value with the derivatives @p d grows fastest. 0 where there is none: d is 0, or so much
// smaller than @p most, the largest derivative beside it, that it is only rounding.
float3 growth(Pixel p, float2 d, float most)
{
    float size = max(abs(d.x), abs(d.y));
    if (!(size > 1e-3 * most))
        return float3(0.0);
    float3 g = p.across * (d.x / size) + p.down * (d.y / size);
    float g2 = dot(g, g);
    return g2 > 1e-12 ? g * rsqrt(g2) : float3(0.0);
}

public float largest(float3 v)
{
    return max(abs(v.x), max(abs(v.y), abs(v.z)));
}

// ---- Normal Map ----

// A color of a normal map as how far the normal leans along u and v: x / z and y / z. A z near 0 or below, which no
// right map has, counts as 1/128. @p down: the image's green points down (DirectX).
float2 leanOf(float3 color, bool down)
{
    float3 t = color * 2.0 - 1.0;
    return float2(t.x, down ? -t.y : t.y) / max(t.z, 1.0 / 128.0);
}

// Whether imageRead reads the image at (u, v), rather than what is outside a Clip image.
public bool insideImage(float2 uv, float2 dx, float2 dy, int extension)
{
    float2 margin = kClipMargin + max(abs(dx), abs(dy));
    return extension != 2 || !(any(uv < -margin) || any(uv > 1.0 + margin));
}

// The surface's own normal leant by @p lean. Without any, exactly the own one.
float3 leant(Pixel p, float3 lean, float strength)
{
    float3 l = lean * clamp(strength, 0.0, 10.0);
    return any(l != float3(0.0)) ? normalize(p.n + l) : p.n;
}

// ---- Relief smaller than a pixel. A mipmap averages the normals of its texels, which keeps their mean slope. What it loses
// makes the surface look rougher, and the averaged normal's length says how much that is (Toksvig, "Mipmapping Normal
// Maps", 2005). ----

// The normals of a map with 8 bits a channel aren't exactly 1 long, so this much of the loss counts as none.
static const float kLengthError = 0.004;

// The variance, along one direction, of the slopes that were averaged away in @p color, read from @p t with the derivatives
// @p dx and @p dy. It is 0 at full size, where the image is only magnified, and all of it from the first mipmap on.
float lostSlopes(Texture2D<float4> t, float3 color, float2 dx, float2 dy)
{
    float width, height;
    t.GetDimensions(width, height);
    float2 size = float2(width, height);
    float texels = max(length(dx * size), length(dy * size)); // to the next pixel, as a sampler picks its mipmap
    if (!(texels > 1.0))
        return 0.0;
    float l = length(color * 2.0 - 1.0);
    return saturate(log2(texels)) * max(1.0 - l - kLengthError, 0.0) / max(l, 1.0 / 128.0);
}

// Strength multiplies slopes, so their variance by its square.
float lostWith(float lost, float strength)
{
    float s = clamp(strength, 0.0, 10.0);
    return lost * s * s;
}

// One side of a Box projection, as imageBox reads it: the place in its image, and that place's derivatives.
public struct Side
{
    public float weight;
    public float2 uv;
    public float2 dx;
    public float2 dy;
};

public Side sideOf(int axis, float3 weights, float3 v, float3 n, float3 dx, float3 dy)
{
    Side s;
    if (axis == 0)
    {
        float f = n.x >= 0.0 ? 1.0 : -1.0;
        s.weight = weights.x;
        s.uv = float2(n.x >= 0.0 ? v.y : 1.0 - v.y, v.z);
        s.dx = float2(f * dx.y, dx.z);
        s.dy = float2(f * dy.y, dy.z);
    }
    else if (axis == 1)
    {
        float f = n.y >= 0.0 ? -1.0 : 1.0;
        s.weight = weights.y;
        s.uv = float2(n.y >= 0.0 ? 1.0 - v.x : v.x, v.z);
        s.dx = float2(f * dx.x, dx.z);
        s.dy = float2(f * dy.x, dy.z);
    }
    else
    {
        float f = n.z >= 0.0 ? 1.0 : -1.0;
        s.weight = weights.z;
        s.uv = float2(n.z >= 0.0 ? v.x : 1.0 - v.x, v.y);
        s.dx = float2(f * dx.x, dx.y);
        s.dy = float2(f * dy.x, dy.y);
    }
    return s;
}

// How a side's image leans the normal, for the color it has there. The directions are those in which u and v grow
// fastest. On a slanted face they aren't at right angles, and forcing them would turn the relief.
float3 sideLean(Pixel p, Side s, float most, float2 lean)
{
    return s.weight * (lean.x * growth(p, float2(s.dx.x, s.dy.x), most) + lean.y * growth(p, float2(s.dx.y, s.dy.y), most));
}

// Color straight from an Image Texture node that projects Box: each side that counts is read, and leans the normal along
// its own directions. @p v, @p n, @p dx, @p dy, @p blend, @p extension and @p flags are the image node's, as in imageBox.
// @p normal is the fragment's, not unit, with the position's derivatives @p px and @p py. @p lost is lostSlopes', with
// Strength, each side's by its weight.
public float3 normalMapBoxLost(Texture2D<float4> t, SamplerState s, float3 v, float3 n, float3 dx, float3 dy, float blend,
                               int extension, float2 flags, float3 normal, float3 px, float3 py, float strength, bool down,
                               out float lost)
{
    lost = 0.0;
    Pixel p = pixelOn(normal, px, py);
    if (flags.x < 0.5)
        return p.n;
    float3 weights = boxWeights(n, blend);
    float most = max(largest(dx), largest(dy));
    float3 lean = float3(0.0);
    for (int axis = 0; axis < 3; axis++)
    {
        Side side = sideOf(axis, weights, v, n, dx, dy);
        if (side.weight > 0.0 && insideImage(side.uv, side.dx, side.dy, extension))
        {
            float3 color = imageRead(t, s, side.uv, side.dx, side.dy, extension, flags).rgb;
            lean += sideLean(p, side, most, leanOf(color, down));
            lost += side.weight * lostSlopes(t, color, side.dx, side.dy);
        }
    }
    lost = lostWith(lost, strength);
    return leant(p, lean, strength);
}

// The same where nothing asks for what was lost.
public float3 normalMapBox(Texture2D<float4> t, SamplerState s, float3 v, float3 n, float3 dx, float3 dy, float blend,
                           int extension, float2 flags, float3 normal, float3 px, float3 py, float strength, bool down)
{
    float lost;
    return normalMapBoxLost(t, s, v, n, dx, dy, blend, extension, flags, normal, px, py, strength, down, lost);
}

// Color from other nodes, such as a mix of two images: @p color is what they give, and the directions are those of the
// first image's node, which projects Box. @p there is 0 where an image is missing, and then nothing leans.
public float3 normalMapBoxColor(float3 color, float there, float3 v, float3 n, float3 dx, float3 dy, float blend,
                                int extension, float3 normal, float3 px, float3 py, float strength, bool down)
{
    Pixel p = pixelOn(normal, px, py);
    if (there < 0.5)
        return p.n;
    float3 weights = boxWeights(n, blend);
    float most = max(largest(dx), largest(dy));
    float2 all = leanOf(color, down);
    float3 lean = float3(0.0);
    for (int axis = 0; axis < 3; axis++)
    {
        Side side = sideOf(axis, weights, v, n, dx, dy);
        if (side.weight > 0.0 && insideImage(side.uv, side.dx, side.dy, extension))
            lean += sideLean(p, side, most, all);
    }
    return leant(p, lean, strength);
}

// The same for an image that projects Flat, whether Color comes straight from it or not. The directions are MikkTSpace's,
// which programs that bake normal maps use: the first along u, the second at right angles to it.
public float3 normalMapFlat(float3 color, float there, float2 uv, float2 dx, float2 dy, int extension, float3 normal,
                            float3 px, float3 py, float strength, bool down)
{
    Pixel p = pixelOn(normal, px, py);
    if (there < 0.5 || !insideImage(uv, dx, dy, extension))
        return p.n;
    float most = max(max(abs(dx.x), abs(dx.y)), max(abs(dy.x), abs(dy.y)));
    float3 u = growth(p, float2(dx.x, dy.x), most);
    float3 up = growth(p, float2(dx.y, dy.y), most);
    // Along u, v doesn't change. Which of the two ways it is, is the image's sense: mirrored or not.
    float sense = dot(cross(u, up), p.n);
    if (abs(sense) < 1e-4)
        return p.n;
    float3 along = sense > 0.0 ? cross(up, p.n) : cross(p.n, up);
    float2 lean = leanOf(color, down);
    return leant(p, lean.x * along + lean.y * up, strength);
}

// What normalMapFlat's Color lost, where it comes straight from the image @p t.
public float lostFlat(Texture2D<float4> t, float3 color, float there, float2 uv, float2 dx, float2 dy, int extension,
                      float strength)
{
    if (there < 0.5 || !insideImage(uv, dx, dy, extension))
        return 0.0;
    return lostWith(lostSlopes(t, color, dx, dy), strength);
}

// ---- Principled BSDF's Normal ----

// Surface @p s with a roughness that also covers relief which was averaged away: slopes of variance @p lost along each
// direction. A GGX lobe's alpha² is twice such a variance. Without any, the roughness stays exactly what it was.
public Surface roughened(Surface s, float lost)
{
    if (lost > 0.0)
    {
        float alpha = s.roughness * s.roughness;
        s.roughness = sqrt(sqrt(min(alpha * alpha + 2.0 * lost, 1.0)));
    }
    return s;
}

// Surface @p s with the linked @p normal, in the world's directions and of any length. One without a length is the
// surface's own. One that faces away from the camera is turned back until it is as far from facing it as the own normal
// is, or at right angles to the view: a mirror image of what is behind the surface would show there otherwise.
public Surface bentTo(Surface s, float3 normal)
{
    s.own = s.normal;
    s.bent = true;
    float n2 = dot(normal, normal);
    if (!(n2 > 1e-20 && n2 < 1e30))
        return s;
    float3 n = normal * rsqrt(n2);
    float3 v = normalize(view.eye.xyz - s.position);
    float least = min(0.0, dot(s.own, v));
    float facing = dot(n, v);
    if (facing < least)
    {
        float3 across = n - v * facing;
        float a2 = dot(across, across);
        n = a2 > 1e-12 ? v * least + across * (rsqrt(a2) * sqrt(max(1.0 - least * least, 0.0))) : s.own;
    }
    s.normal = n;
    return s;
}
