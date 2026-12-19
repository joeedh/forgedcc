#include "area_reference.h"

#include "fit.h"

#include <cmath>

namespace rtest::area {

using namespace forgedcc::render;
using forgedcc::ltc::Vec3;

namespace {

constexpr double kPi = 3.14159265358979323846;

double3 unit(const double3 &v)
{
  return v / std::sqrt(v.dot(v));
}

double3 wide(const float3 &v)
{
  return double3(v[0], v[1], v[2]);
}

/* Whether the ray from the origin along unit @p d meets the light, whose centre is at @p c, and how far away. */
bool meets(const PointLight &l, const double3 &c, const double3 &d, double *t)
{
  if (l.shape == LightShape::Sphere) {
    const double along = d.dot(c), r2 = double(l.radius) * double(l.radius);
    const double inside = r2 - (c.dot(c) - along * along);
    *t = along - std::sqrt(std::fmax(0.0, inside));
    return along > 0.0 && inside > 0.0;
  }
  const double3 x = wide(l.right), y = wide(l.up), away = x.cross(y);
  const double down = d.dot(away);
  if (down <= 0.0) {
    return false;
  }
  *t = c.dot(away) / down;
  const double3 p = d * *t - c;
  const double u = p.dot(x) / x.dot(x), v = p.dot(y) / y.dot(y);
  return l.shape == LightShape::Disc ? u * u + v * v < 1.0 : std::fabs(u) < 1.0 && std::fabs(v) < 1.0;
}

bool anyBlocks(std::span<const Box> boxes, const double3 &point, const double3 &d)
{
  for (const Box &b : boxes) {
    if (b.blocks(point, d)) {
      return true;
    }
  }
  return false;
}

} // namespace

bool Box::blocks(const double3 &point, const double3 &d) const
{
  const double3 o = toBox.point(point), along = toBox.direction(d);
  /* From just off the point, which may lie on the box itself, or inside it by a float's rounding of its size. */
  double from = 1e-6, to = 1.0 - 1e-6;
  for (int i = 0; i < 3; i++) {
    if (along[i] == 0.0) {
      if (std::fabs(o[i]) >= half[i]) {
        return false;
      }
      continue;
    }
    const double a = (-half[i] - o[i]) / along[i], b = (half[i] - o[i]) / along[i];
    from = std::fmax(from, std::fmin(a, b));
    to = std::fmin(to, std::fmax(a, b));
  }
  return to - from > 1e-6;
}

Reflected integrate(const PointLight &light, const double3 &point, const double3 &n, const double3 &eye,
                    double roughness, int side, int samples, std::span<const Box> boxes)
{
  Reflected r;
  const double3 c = light.position - point, view = unit(eye - point);
  const double NoV = n.dot(view), alpha = forgedcc::ltc::alphaOf(roughness);
  const double3 t1 = unit(view - n * NoV), t2 = n.cross(t1);
  const Vec3 v = forgedcc::ltc::viewFor(NoV);

  /* The highlight: the lobe's samples that meet the light. */
  for (int i = 0; i < samples; i++) {
    const Vec3 l = forgedcc::ltc::sampleLight(v, (i + 0.5) / samples, forgedcc::ltc::radicalInverse(uint32_t(i)), alpha);
    if (l.z <= 0.0) {
      continue;
    }
    double fresnel;
    const double w = forgedcc::ltc::lobe(v, l, alpha, &fresnel) / forgedcc::ltc::lightDensity(v, l, alpha) / samples;
    const double3 d = t1 * l.x + t2 * l.y + n * l.z;
    double t = 0.0;
    const bool lit = meets(light, c, d, &t), seen = lit && !anyBlocks(boxes, point, d * t);
    for (int k = 0; k < 2; k++) {
      const double f0 = k == 0 ? 0.04 : 1.0, f = w * (f0 + (1.0 - f0) * fresnel);
      r.full[k] += f;
      r.highlight[k] += lit ? f : 0.0;
      r.seenHighlight[k] += seen ? f : 0.0;
    }
  }

  /* The diffuse part: points over a panel, or directions over the cone in which a sphere is seen. */
  const double d2 = c.dot(c);
  const double3 z = unit(c);
  const double3 x = unit((std::fabs(z[2]) < 0.9 ? double3(0, 0, 1) : double3(1, 0, 0)).cross(z)), y = z.cross(x);
  const double3 right = wide(light.right), up = wide(light.up), away = right.cross(up);
  for (int j = 0; j < side; j++) {
    for (int i = 0; i < side; i++) {
      const double a = (i + 0.5) / side, b = (j + 0.5) / side;
      double3 l;
      double solid; /* the solid angle this point stands for */
      double reach;
      if (light.shape == LightShape::Sphere) {
        const double least = std::sqrt(std::fmax(0.0, 1.0 - double(light.radius) * double(light.radius) / d2));
        const double cosine = 1.0 - a * (1.0 - least), sine = std::sqrt(1.0 - cosine * cosine), phi = 2.0 * kPi * b;
        l = z * cosine + x * (sine * std::cos(phi)) + y * (sine * std::sin(phi));
        solid = 2.0 * kPi * (1.0 - least) / (side * side);
        meets(light, c, l, &reach);
      }
      else {
        const bool disc = light.shape == LightShape::Disc;
        const double radius = std::sqrt(a), phi = 2.0 * kPi * b;
        const double3 p = c + (disc ? right * (radius * std::cos(phi)) + up * (radius * std::sin(phi))
                                    : right * (2.0 * a - 1.0) + up * (2.0 * b - 1.0));
        const double p2 = p.dot(p);
        reach = std::sqrt(p2);
        l = p / reach;
        solid = std::fmax(0.0, l.dot(away)) * (disc ? kPi : 4.0) / p2 / (side * side);
      }
      const double NoL = n.dot(l);
      if (NoL > 0.0) {
        const double f = std::pow(1.0 - std::fmax(0.0, view.dot(unit(view + l))), 5.0);
        r.share += NoL * solid / kPi;
        const double diffuse = NoL * solid / kPi * (1.0 - (0.04 + 0.96 * f));
        r.diffuse += diffuse;
        r.seenDiffuse += boxes.empty() || !anyBlocks(boxes, point, l * reach) ? diffuse : 0.0;
      }
    }
  }
  return r;
}

} // namespace rtest::area
