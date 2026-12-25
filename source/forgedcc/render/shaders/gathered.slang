// Reading bounced light at full size (docs/renderer/bounced-light.md, "In the renderer"). It is known at every fourth
// pixel (render/bounced_light.h). A pixel takes it from the four points around it, but only from those that lie on its own
// surface and on its own side of a wall between them. Where none does, as on a railing thinner than the distance between
// points, it takes what the nearest points in space have.
module gathered;

import frame;
import lighting;

static const float kStep = 4.0;
// The links between two points (render/bounced_light.cc, packLink): two surfaces; 1 to 14 where a wall stands; linked.
static const uint kApart = 0;
static const uint kLinked = 15;

struct Point
{
    bool seen;
    float3 position; // relative to the camera's origin
    float3 normal;
    uint right;
    uint down;
};

Point pointAt(Texture2D<float4> points, int2 at)
{
    float4 t = points.Load(int3(at, 0));
    Point p;
    p.seen = t.w >= 0.0;
    uint bits = uint(max(t.w, 0.0));
    float2 o = float2(float(bits & 255), float((bits >> 8) & 255)) * (2.0 / 255.0) - 1.0;
    float3 n = float3(o, 1.0 - abs(o.x) - abs(o.y));
    float below = max(-n.z, 0.0);
    n.x += n.x >= 0.0 ? -below : below;
    n.y += n.y >= 0.0 ? -below : below;
    p.normal = normalize(n);
    p.position = t.xyz;
    p.right = (bits >> 16) & 15;
    p.down = (bits >> 20) & 15;
    return p;
}

// Whether @p p lies on the surface at @p position: a normal like its own, and in its plane, by the smooth normal or by
// the triangle's, unit @p flat. The library joins two points by the same rule (gather/blur.cc).
bool onSurface(Point p, float3 position, float3 normal, float3 flat, float slack)
{
    if (!p.seen || dot(p.normal, normal) < 0.9)
        return false;
    float3 between = p.position - position;
    float away = min(abs(dot(between, normal)), abs(dot(between, flat)));
    return away <= 0.1 * length(between) + slack;
}

// Which side of the line through @p a and @p b @p q is on, by the sign.
float side(float2 a, float2 b, float2 q)
{
    return (b.x - a.x) * (q.y - a.y) - (b.y - a.y) * (q.x - a.x);
}

// Of four points on one surface around a pixel, those on its side of what stands between them. The points are the
// corners (0, 0), (1, 0), (0, 1), (1, 1) of a square, and the pixel is at @p f in it. The @p edges are the links from
// corner 0 to 1, 2 to 3, 0 to 2 and 1 to 3.
void keepOwnSide(float2 f, uint edges[4], inout bool on[4])
{
    // Where a wall crosses each edge, or -1.
    float walls[4];
    float2 crossings[4] = {float2(0.0), float2(0.0), float2(0.0), float2(0.0)};
    int count = 0;
    int only = 0;
    for (int e = 0; e < 4; e++)
    {
        walls[e] = -1.0;
        if (edges[e] == kApart || edges[e] == kLinked)
            continue;
        walls[e] = (float(edges[e]) - 0.5) / 14.0;
        float2 at = e == 0 ? float2(walls[e], 0.0) : e == 1 ? float2(walls[e], 1.0) : e == 2 ? float2(0.0, walls[e])
                                                                                            : float2(1.0, walls[e]);
        crossings[count] = at;
        count++;
        only = e;
    }
    if (count == 0)
    {
        // Two corners across from each other, and another surface at the other two: a wall seen from its end.
        bool first = on[0] && on[3] && !on[1] && !on[2];
        bool second = on[1] && on[2] && !on[0] && !on[3];
        if (first)
            on[f.x + f.y < 1.0 ? 3 : 0] = false;
        if (second)
            on[f.x < f.y ? 1 : 2] = false;
        return;
    }
    if (count <= 2)
    {
        // One wall. With one crossing it is taken to run straight across, or to end halfway if the other side is linked.
        float2 a = crossings[0];
        float2 b = count == 2 ? crossings[1] : a + (only < 2 ? float2(0.0, 1.0) : float2(1.0, 0.0));
        if (count == 1)
        {
            float across = only < 2 ? f.y : f.x;
            bool far = (only & 1) == 0 ? across > 0.5 : across < 0.5;
            if (far && edges[only ^ 1] == kLinked)
                return;
        }
        float here = side(a, b, f);
        for (int k = 0; k < 4; k++)
            on[k] = on[k] && side(a, b, float2(float(k & 1), float(k >> 1))) * here >= 0.0;
        return;
    }
    // Several: a corner serves the pixels that are nearer to it than its walls.
    for (int k = 0; k < 4; k++)
    {
        int x = k & 1;
        int y = k >> 1;
        float row = walls[y];
        float column = walls[2 + x];
        bool past = (row >= 0.0 && abs(f.x - float(x)) > (x == 0 ? row : 1.0 - row)) ||
                    (column >= 0.0 && abs(f.y - float(y)) > (y == 0 ? column : 1.0 - column));
        on[k] = on[k] && !past;
    }
}

// Bounced light at the pixel centre @p pixel of the picture, on the surface at @p position with the unit normal
// @p normal and its triangle's plane at right angles to @p plane: the irradiance, and the share of the environment's
// light that arrives.
public float4 gatheredAt(ViewData view, Texture2D<float4> light, Texture2D<float4> points, float2 pixel,
                         float3 position, float3 normal, float3 plane)
{
    float2 size = float2(view.irradiance[0].w, view.irradiance[1].w);
    int2 last = int2(ceil(size / kStep)) - 1;
    float2 p = clamp(pixel - view.environment.zw, float2(0.5), size - 0.5);
    int2 base = clamp(int2(floor((p - 2.5) / kStep)), int2(0), max(last - 1, int2(0)));
    int2 next = min(base + 1, last);
    // The last point of a row stays in the picture (gather/points.cc).
    float2 from = min(float2(base) * kStep + 2.5, size - 0.5);
    float2 to = min(float2(next) * kStep + 2.5, size - 0.5);
    float2 f = saturate((p - from) / max(to - from, float2(1.0)));

    float slack = 2e-4 * abs(dot(position, view.forward.xyz));
    float area = length(plane);
    float3 flat = area > 0.0 ? plane / area : normal;
    Point c[4];
    int2 at[4] = {base, int2(next.x, base.y), int2(base.x, next.y), next};
    bool near[4];
    for (int k = 0; k < 4; k++)
    {
        c[k] = pointAt(points, at[k]);
        near[k] = onSurface(c[k], position, normal, flat, slack);
    }
    bool on[4] = near;
    uint edges[4];
    edges[0] = on[0] && on[1] ? c[0].right : kApart;
    edges[1] = on[2] && on[3] ? c[2].right : kApart;
    edges[2] = on[0] && on[2] ? c[0].down : kApart;
    edges[3] = on[1] && on[3] ? c[1].down : kApart;
    keepOwnSide(f, edges, on);

    float4 sum = float4(0.0);
    float weights = 0.0;
    for (int k = 0; k < 4; k++)
    {
        if (!on[k])
            continue;
        float w = ((k & 1) != 0 ? f.x : 1.0 - f.x) * ((k >> 1) != 0 ? f.y : 1.0 - f.y) + 1e-4;
        sum += w * light.Load(int3(at[k], 0));
        weights += w;
    }
    if (weights > 0.0)
        return sum / weights;

    // None: 8 by 8 points, by their distance in space and above all their normals: a slat's edge faces the room, and
    // the edge of the next slat knows its light better than the bright side of its own. A point behind this surface, or
    // one that has this surface behind its own, hardly counts, unless the two face the same way, as steps do: they are
    // lit from other sides. One across a wall doesn't count.
    for (int k = 0; k < 64; k++)
    {
        int2 there = base - 3 + int2(k & 7, k >> 3);
        if (any(there < 0) || any(there > last))
            continue;
        Point q = pointAt(points, there);
        if (!q.seen)
            continue;
        bool across = false;
        for (int j = 0; j < 4; j++)
            across = across || (near[j] && all(there == at[j]));
        if (across)
            continue;
        float3 between = q.position - position;
        float distance = length(between);
        float same = max(dot(normal, q.normal), 0.0);
        bool behind = same < 0.9 && min(dot(between, normal), -dot(between, q.normal)) < -0.1 * distance - slack;
        same *= same;
        float w = (1e-3 + same * same) * (behind ? 1e-3 : 1.0) /
                  (distance * distance + 100.0 * slack * slack);
        sum += w * light.Load(int3(there, 0));
        weights += w;
    }
    return weights > 0.0 ? sum / weights : float4(irradiance(view, normal), 1.0);
}
