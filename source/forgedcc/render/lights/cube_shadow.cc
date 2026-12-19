#include "forgedcc/render/lights/cube_shadow.h"

#include <cmath>

namespace forgedcc::render {

namespace {

double3 unit(const double3 &v)
{
  return v / std::sqrt(v.dot(v));
}

/* @p s turned with its +Z face toward unit @p z and stretched by @p k there. */
void turn(CubeShadow *s, const double3 &z, double k)
{
  s->fitted = true;
  s->z = z;
  const double3 helper = std::fabs(z[2]) < 0.9 ? double3(0, 0, 1) : double3(1, 0, 0);
  s->x = unit(helper.cross(z));
  s->y = z.cross(s->x);
  s->k = std::fmin(k, kMaxCubeStretch);
}

} // namespace

double CubeShadow::cubeDistance(const double3 &point) const
{
  const double3 q = toCube(point - position);
  return std::fmax(std::fabs(q[0]), std::fmax(std::fabs(q[1]), std::fabs(q[2])));
}

double CubeShadow::texelWorld(const double3 &point, uint32_t size) const
{
  return 2.0 * cubeDistance(point) / (double(size) * k);
}

Mat4d CubeShadow::faceViewProjection(int face, const double3 &origin) const
{
  /* Each clip row as a combination of M's rows: x_clip = sign · q[a], y_clip = sign · q[b], w = sign · q[c]. */
  struct Face {
    int a;
    double sa;
    int b;
    double sb;
    int c;
    double sc;
  };
  static const Face kFaces[6] = {{2, -1, 1, 1, 0, 1},  {2, 1, 1, 1, 0, -1}, {0, 1, 2, -1, 1, 1},
                                 {0, 1, 2, 1, 1, -1},  {0, 1, 1, 1, 2, 1},  {0, -1, 1, 1, 2, -1}};
  const Face &f = kFaces[face];
  const double3 rows[3] = {x * k, y * k, z};
  const double3 p = position - origin;
  Mat4d m;
  auto setRow = [&](int r, const double3 &a) {
    m.at(r, 0) = a[0];
    m.at(r, 1) = a[1];
    m.at(r, 2) = a[2];
    m.at(r, 3) = -a.dot(p);
  };
  setRow(0, rows[f.a] * f.sa);
  setRow(1, rows[f.b] * f.sb);
  setRow(2, double3(0.0, 0.0, 0.0));
  m.at(2, 3) = nearDepth;
  setRow(3, rows[f.c] * f.sc);
  return m;
}

CubeShadow fitCube(const double3 &light, const Bounds3d &casters, const CubeCone &cone, bool fit)
{
  CubeShadow s;
  if (casters.empty()) {
    return s;
  }
  s.valid = true;
  s.position = light;
  const double3 c = (casters.min + casters.max) * 0.5;
  const double3 half = (casters.max - casters.min) * 0.5;
  const double r = std::sqrt(half.dot(half));
  const double3 toward = c - light;
  const double d = std::sqrt(toward.dot(toward));
  s.nearDepth = 1e-4 * (d + r);
  if (fit && d > 1.5 * r && d > 0.0) {
    turn(&s, toward / d, r > 0.0 ? 0.98 * std::sqrt(d * d - r * r) / r : kMaxCubeStretch);
  }
  /* From 90° for the half angle on, the cone fits no face. */
  const double k = cone.halfAngle > 0.0 && cone.halfAngle < 1.57 ? 0.98 / std::tan(cone.halfAngle) : 0.0;
  if (fit && k > s.k) {
    turn(&s, cone.direction, k);
  }
  if (!(s.nearDepth > 0.0)) {
    s.nearDepth = 1e-6; /* casters that are a single point at the light */
  }
  return s;
}

} // namespace forgedcc::render
