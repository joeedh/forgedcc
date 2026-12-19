// The light of a panel, a disc or a sphere, by linearly transformed cosines (Heitz and others, 2016; stage 6b of
// docs/plans/2026-12-17-renderer-pipeline-implementation.md). The GGX lobe is close to a clamped cosine sent through
// a matrix, so its integral over a polygon is the cosine's, which is exact, over the polygon sent back through the
// matrix's inverse. The inverse comes from a table that tools/fit_ltc makes (render/lights/area_table.h).
//
// Edges travel as a corner and the difference to the next one. The difference comes from the light's own half sizes,
// never from two rounded corners, so a light much smaller than its distance keeps its precision.
module area;

import brdf;
import frame;

static const float kTableTexels = 64.0;

// The lobe at one point: the rows of the matrix from the world into the space where the lobe is a clamped cosine.
public struct AreaLobe
{
    public float3 x;
    public float3 y;
    public float3 z;
};

// The lobe for unit normal @p n, unit view @p v and the roughness. The table holds its two widths, its skew, and its
// axis's angle past the mirror direction (tools/fit_ltc/fit.h); the rows here are the inverse's, times the first width.
public AreaLobe areaLobe(Texture2D<float4> table, SamplerState linearClamp, float3 n, float3 v, float roughness)
{
    float d = dot(n, v);
    float NoV = min(abs(d), 1.0);
    float3 t = v - n * d;
    float t2 = dot(t, t);
    // Straight ahead the lobe is round, so any tangent will do.
    float3 other = abs(n.z) < 0.9 ? float3(0.0, 0.0, 1.0) : float3(1.0, 0.0, 0.0);
    float3 t1 = t2 > 1e-10 ? t * rsqrt(t2) : normalize(cross(other, n));
    float2 texel = float2(saturate(roughness), sqrt(1.0 - NoV)) * (kTableTexels - 1.0);
    float4 p = table.SampleLevel(linearClamp, (texel + 0.5) / kTableTexels, 0.0);
    // The axis leans away from the view by acos(NoV) + p.w.
    float sinV = sqrt(saturate(1.0 - NoV * NoV));
    float cosPast = cos(p.w);
    float sinPast = sin(p.w);
    float s = sinV * cosPast + NoV * sinPast;
    float c = NoV * cosPast - sinV * sinPast;
    float3 axis = n * c - t1 * s;
    AreaLobe l;
    l.x = (t1 * c + n * s) - axis * p.z;
    l.y = cross(n, t1) * (p.x / p.y);
    l.z = axis * p.x;
    return l;
}

// The angle between @p a and @p b over its sine, over 2π and both lengths: cross(a, b) times this is the edge's part
// of the cosine's integral. A fit by Stephen Hill, off by less than 1e-4 of the angle.
float edgeWeight(float3 a, float3 b)
{
    float over = rsqrt(max(dot(a, a), 1e-30)) * rsqrt(max(dot(b, b), 1e-30));
    float x = dot(a, b) * over;
    float y = abs(x);
    float f = (0.8543985 + (0.4965155 + 0.0145206 * y) * y) / (3.4175940 + (4.1616724 + y) * y);
    return over * (x > 0.0 ? f : 0.5 * rsqrt(max(1.0 - x * x, 1e-7)) - f);
}

// Where a convex polygon's outline goes below a plane and comes back, as its edges pass one by one.
struct Horizon
{
    float3 leaves;
    float3 returns;
    bool crossed;
};

// What a light's polygon gives at a point.
public struct AreaSum
{
    // The polygon's part above the surface's horizon: dot with the normal, its share of the hemisphere's cosine (the
    // form factor); its direction, the light's mean direction.
    public float3 direction;
    // The share of the lobe that the light fills, from 0 to 1.
    public float highlight;
};

struct AreaState
{
    AreaLobe lobe;
    float3 normal;
    Horizon surface;
    Horizon cosine;
    AreaSum sum;
};

// The part of the edge from @p a along @p e that lies where the height is above 0, with heights @p h0 at its start and
// @p h1 at its end: x where it starts and y where it ends, as shares of the edge; y is below 0 for none.
float2 above(float h0, float h1)
{
    if (h0 <= 0.0 && h1 <= 0.0)
        return float2(0.0, -1.0);
    return float2(h0 <= 0.0 ? h0 / (h0 - h1) : 0.0, h1 <= 0.0 ? h0 / (h0 - h1) : 1.0);
}

// An edge above the surface's horizon, into the sums.
void addEdge(inout AreaState s, float3 a, float3 e)
{
    s.sum.direction += cross(a, e) * edgeWeight(a, a + e);
    float3 p = float3(dot(s.lobe.x, a), dot(s.lobe.y, a), dot(s.lobe.z, a));
    float3 q = float3(dot(s.lobe.x, e), dot(s.lobe.y, e), dot(s.lobe.z, e));
    float2 t = above(p.z, p.z + q.z);
    if (t.y < 0.0)
        return;
    if (t.x > 0.0)
    {
        s.cosine.returns = p + q * t.x;
        s.cosine.crossed = true;
    }
    if (t.y < 1.0)
    {
        s.cosine.leaves = p + q * t.y;
        s.cosine.crossed = true;
    }
    p += q * t.x;
    q *= t.y - t.x;
    s.sum.highlight += (p.x * q.y - p.y * q.x) * edgeWeight(p, p + q);
}

// An edge of the light's polygon, cut at the surface's horizon.
void cutEdge(inout AreaState s, float3 a, float3 e)
{
    float h = dot(s.normal, a);
    float2 t = above(h, h + dot(s.normal, e));
    if (t.y < 0.0)
        return;
    if (t.x > 0.0)
    {
        s.surface.returns = a + e * t.x;
        s.surface.crossed = true;
    }
    if (t.y < 1.0)
    {
        s.surface.leaves = a + e * t.y;
        s.surface.crossed = true;
    }
    addEdge(s, a + e * t.x, e * (t.y - t.x));
}

// The light's polygon around @p centre, relative to the point: the rectangle with half sides @p right and @p up, or
// for @p round the disc with those radii, as a polygon of the same area with 8, 16 or 24 sides by the roughness.
// cross(right, up) points away from the side that shines.
public AreaSum areaSum(AreaLobe lobe, float3 n, float roughness, float3 centre, float3 right, float3 up, bool round)
{
    AreaState s;
    s.lobe = lobe;
    s.normal = n;
    s.surface.leaves = s.surface.returns = float3(0.0);
    s.surface.crossed = false;
    s.cosine = s.surface;
    s.sum.direction = float3(0.0);
    s.sum.highlight = 0.0;
    if (!round)
    {
        cutEdge(s, centre - right - up, 2.0 * right);
        cutEdge(s, centre + right - up, 2.0 * up);
        cutEdge(s, centre + right + up, -2.0 * right);
        cutEdge(s, centre - right + up, -2.0 * up);
    }
    else
    {
        // The sides, the turn from one corner to the next, and how far a corner lies outside the disc.
        int sides = roughness >= 0.3 ? 8 : (roughness >= 0.15 ? 16 : 24);
        float3 turn = sides == 8 ? float3(0.70710678, 0.70710678, 1.0539069)
                                 : (sides == 16 ? float3(0.92387953, 0.38268343, 1.0130009)
                                                : float3(0.96592583, 0.25881905, 1.0057409));
        float2 at = float2(turn.z, 0.0);
        for (int i = 0; i < sides; i++)
        {
            float2 next = i + 1 == sides ? float2(turn.z, 0.0)
                                         : float2(at.x * turn.x - at.y * turn.y, at.x * turn.y + at.y * turn.x);
            float2 step = next - at;
            cutEdge(s, centre + right * at.x + up * at.y, right * step.x + up * step.y);
            at = next;
        }
    }
    // The cut polygons' last sides lie on the horizons.
    if (s.surface.crossed)
        addEdge(s, s.surface.leaves, s.surface.returns - s.surface.leaves);
    if (s.cosine.crossed)
    {
        float3 p = s.cosine.leaves;
        float3 q = s.cosine.returns - p;
        s.sum.highlight += (p.x * q.y - p.y * q.x) * edgeWeight(p, p + q);
    }
    s.sum.highlight = saturate(s.sum.highlight);
    return s.sum;
}

// Light @p l's polygon at @p position. A sphere is the disc of its outline: seen from a distance d, a disc across the
// view at √(d² − r²) with radius r covers the same directions. Inside it, the point counts as just outside.
public AreaSum lightSum(LightData l, AreaLobe lobe, float3 position, float3 n, float roughness)
{
    float3 centre = l.position.xyz - position;
    if (l.position.w == kLightSphere)
    {
        float r = l.up.x;
        float d2 = dot(centre, centre);
        float3 z = d2 > 0.0 ? centre * rsqrt(d2) : n;
        float3 x = normalize(cross(abs(z.z) < 0.9 ? float3(0.0, 0.0, 1.0) : float3(1.0, 0.0, 0.0), z));
        float3 y = cross(z, x);
        return areaSum(lobe, n, roughness, z * sqrt(max(d2 - r * r, 1e-4 * r * r)), x * r, y * r, true);
    }
    // Nothing behind the panel or in its plane.
    if (dot(centre, cross(l.right.xyz, l.up.xyz)) <= 0.0)
    {
        AreaSum none;
        none.direction = float3(0.0);
        none.highlight = 0.0;
        return none;
    }
    return areaSum(lobe, n, roughness, centre, l.right.xyz, l.up.xyz, l.position.w == kLightDisc);
}
