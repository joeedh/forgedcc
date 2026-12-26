#include "relief_reference.h"

#include <algorithm>
#include <cmath>

namespace relief {

namespace ref = forgedcc::render::reference;
using namespace forgedcc::render;

double3 unit(const double3 &v)
{
  const double l = std::sqrt(v.dot(v));
  return l > 0.0 ? v / l : double3(0.0, 0.0, 0.0);
}

Hit lookDown(const Mat4d &placed, double x, double y)
{
  const double *m = placed.m;
  const double3 a(m[0], m[1], m[2]), b(m[4], m[5], m[6]), c(m[8], m[9], m[10]), at(m[12], m[13], m[14]);
  const double det = a.dot(b.cross(c));
  Hit h;
  /* The rows of the inverse: how the box's own coordinates grow along the world's axes. */
  h.grows[0] = b.cross(c) / det;
  h.grows[1] = c.cross(a) / det;
  h.grows[2] = a.cross(b) / det;
  const double3 from = double3(x, y, 100.0) - at, down(0.0, 0.0, -1.0);
  double in = -1e30, out = 1e30;
  for (int k = 0; k < 3; k++) {
    const double p = h.grows[k].dot(from), d = h.grows[k].dot(down);
    if (std::fabs(d) < 1e-12) {
      if (p < 0.0 || p > 2.0) {
        return h;
      }
      continue;
    }
    const double t0 = std::min(-p / d, (2.0 - p) / d), t1 = std::max(-p / d, (2.0 - p) / d);
    if (t0 > in) {
      in = t0;
      h.objectNormal = double3(0.0, 0.0, 0.0);
      h.objectNormal[k] = d < 0.0 ? 1.0 : -1.0;
      h.normal = unit(h.grows[k]) * h.objectNormal[k];
    }
    out = std::min(out, t1);
  }
  if (in >= out) {
    return h;
  }
  h.ok = true;
  h.world = double3(x, y, 100.0 - in);
  h.edge = 1e30;
  for (int k = 0; k < 3; k++) {
    h.object[k] = h.grows[k].dot(h.world - at);
    if (h.objectNormal[k] == 0.0) {
      h.edge = std::min(h.edge, std::min(h.object[k], 2.0 - h.object[k]));
    }
  }
  return h;
}

namespace {

/* The unit direction on the surface in which what grows by @p g in space grows fastest. */
double3 along(const double3 &g, const double3 &n)
{
  const double3 flat = g - n * g.dot(n);
  return flat.dot(flat) > 1e-6 * g.dot(g) ? unit(flat) : double3(0.0, 0.0, 0.0);
}

/* x / z and y / z of the map's normal at (s, t). False where Clip leaves the surface as it is. */
bool lean(const Map &map, float s, float t, double *x, double *y, bool *edge)
{
  const nref::V4 c = nref::imageRead(map.image, s, t, map.extension, map.closest, true, edge);
  if (map.extension == 2) {
    /* The shader reads a pixel's width further, which on a steep side is more than nref::imageRead allows for. */
    const float out = std::max(std::max(-s, s - 1.0f), std::max(-t, t - 1.0f));
    *edge = *edge || (out > 0.0f && out < 0.15f);
    if (out > 0.0f) {
      return false;
    }
  }
  const double z = std::max(double(c.b) * 2.0 - 1.0, 1.0 / 128.0);
  *x = (double(c.r) * 2.0 - 1.0) / z;
  *y = (double(c.g) * 2.0 - 1.0) * (map.directx ? -1.0 : 1.0) / z;
  return true;
}

} // namespace

double3 boxNormal(const Map &map, const Hit &h, bool *edge)
{
  nref::V3 on = map.facing;
  if (on.x == 0.0f && on.y == 0.0f && on.z == 0.0f) {
    on = nref::V3{float(h.objectNormal[0]), float(h.objectNormal[1]), float(h.objectNormal[2])};
  }
  const nref::V3 w = nref::boxWeights(on, float(map.blend));
  const double3 p = h.object * map.scale;
  /* Each side's picture stands upright and isn't mirrored, seen from outside: Image Texture's guide. */
  const double sx = on.x >= 0.0f ? 1.0 : -1.0, sy = on.y >= 0.0f ? -1.0 : 1.0, sz = on.z >= 0.0f ? 1.0 : -1.0;
  struct Side {
    float weight;
    double sign;
    int u, v;
  };
  const Side sides[] = {{w.x, sx, 1, 2}, {w.y, sy, 0, 2}, {w.z, sz, 0, 1}};
  double3 sum(0.0, 0.0, 0.0);
  for (const Side &s : sides) {
    if (s.weight <= 0.0f) {
      continue;
    }
    double x, y;
    if (lean(map, float(s.sign > 0.0 ? p[s.u] : 1.0 - p[s.u]), float(p[s.v]), &x, &y, edge)) {
      sum += (along(h.grows[s.u] * s.sign, h.normal) * x + along(h.grows[s.v], h.normal) * y) * double(s.weight);
    }
  }
  return unit(h.normal + sum * map.strength);
}

double3 flatNormal(const Map &map, const Hit &h, float s, float t, const double3 &u, const double3 &v, bool *edge)
{
  double x, y;
  if (!lean(map, s, t, &x, &y, edge)) {
    return h.normal;
  }
  const double3 gu = h.grows[0] * u[0] + h.grows[1] * u[1] + h.grows[2] * u[2];
  const double3 gv = h.grows[0] * v[0] + h.grows[1] * v[1] + h.grows[2] * v[2];
  const double3 up = along(gv, h.normal);
  double3 right = up.cross(h.normal);
  right = right.dot(gu) < 0.0 ? right * -1.0 : right;
  return unit(h.normal + (right * x + up * y) * map.strength);
}

double3 usable(const double3 &normal, const Hit &h, const double3 &eye)
{
  if (normal.dot(normal) == 0.0) {
    return h.normal;
  }
  const double3 v = unit(eye - h.world);
  const double3 n = unit(normal);
  if (n.dot(v) >= 0.0) {
    return n;
  }
  const double3 across = n - v * n.dot(v);
  return across.dot(across) < 1e-12 ? h.normal : unit(across);
}

namespace {

/* Section 7's share of a light along unit @p l. */
double above(const double3 &own, const double3 &n, const double3 &l)
{
  const double a = own.dot(l), b = n.dot(l);
  if (a <= 0.0 || b <= 0.0) {
    return 0.0;
  }
  const double g = std::min(a / (b * std::max(own.dot(n), 1e-4)), 1.0);
  return g + g * g - g * g * g;
}

/* Only an environment's highlight: no light arrives for the diffuse part. */
struct Highlight : ref::EnvironmentProbe {
  double3 color;
  double3 irradiance(const double3 &) const override
  {
    return double3(0.0, 0.0, 0.0);
  }
  double3 prefiltered(const double3 &, double) const override
  {
    return color;
  }
};

} // namespace

double3 lit(const RenderLights &lights, const ref::Lut &lut, const RenderMaterial &m, const Hit &h, const double3 &normal,
            const double3 &eye)
{
  RenderMaterial dark = m;
  dark.emission = float3(0.0f, 0.0f, 0.0f);
  RenderLights one;
  one.sun.intensity = 0.0f;
  one.environment = lights.environment;
  Highlight only;
  only.color = double3(lights.environment.color[0], lights.environment.color[1], lights.environment.color[2]);
  const double3 all = ref::shade(one, lut, dark, h.world, normal, eye);
  const double3 highlight = ref::shade(one, lut, dark, h.world, normal, eye, 1.0, &only);
  const double3 v = unit(eye - h.world);
  const double below = 1.0 + std::min((normal * (2.0 * normal.dot(v)) - v).dot(h.normal), 0.0);
  double3 sum = double3(m.emission[0], m.emission[1], m.emission[2]) + (all - highlight) + highlight * (below * below);
  one.environment.intensity = 0.0f;
  one.sun = lights.sun;
  const double3 toSun = unit(double3(lights.sun.direction[0], lights.sun.direction[1], lights.sun.direction[2]) * -1.0);
  sum += ref::shade(one, lut, dark, h.world, normal, eye) * above(h.normal, normal, toSun);
  one.sun.intensity = 0.0f;
  for (const PointLight &p : lights.points) {
    one.points.clear();
    one.points.append(p);
    sum += ref::shade(one, lut, dark, h.world, normal, eye) * above(h.normal, normal, unit(p.position - h.world));
  }
  return sum;
}

} // namespace relief
