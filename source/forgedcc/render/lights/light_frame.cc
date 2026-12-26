#include "forgedcc/render/lights/light_frame.h"

#include <cmath>

namespace forgedcc::render {

namespace {

double3 normalized(const double3 &v)
{
  return v / std::sqrt(v.dot(v));
}

} // namespace

void boxCorners(const Bounds3d &b, const double3 &origin, double3 out[8])
{
  for (int i = 0; i < 8; i++) {
    out[i] = double3(i & 1 ? b.max[0] : b.min[0], i & 2 ? b.max[1] : b.min[1], i & 4 ? b.max[2] : b.min[2]) - origin;
  }
}

LightFrame::LightFrame(const float3 &direction)
{
  z = normalized(double3(-direction[0], -direction[1], -direction[2]));
  const double3 helper = std::fabs(z[2]) < 0.9 ? double3(0, 0, 1) : double3(1, 0, 0);
  x = normalized(helper.cross(z));
  y = z.cross(x);
}

Bounds3d LightFrame::of(const Bounds3d &world, const double3 &origin) const
{
  double3 c[8];
  boxCorners(world, origin, c);
  Bounds3d b;
  for (const double3 &p : c) {
    b.add(of(p));
  }
  return b;
}

} // namespace forgedcc::render
