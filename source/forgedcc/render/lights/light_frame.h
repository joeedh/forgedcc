#pragma once

/** \file
 * The axes that a shadow map of parallel light is fitted on (shadow.h, lights/sun_maps.h).
 */

#include "forgedcc/render/world.h"

namespace forgedcc::render {

/** The eight corners of @p b, relative to @p origin. */
void boxCorners(const Bounds3d &b, const double3 &origin, double3 out[8]);

/** z towards the light, x and y across it: unit, right-handed. */
struct LightFrame {
  double3 x, y, z;

  /** For light travelling along @p direction, of any length but 0. */
  explicit LightFrame(const float3 &direction);

  double3 of(const double3 &p) const
  {
    return double3(p.dot(x), p.dot(y), p.dot(z));
  }
  /** The box around @p world, less @p origin, on these axes. */
  Bounds3d of(const Bounds3d &world, const double3 &origin) const;
  /** The same without an origin, quicker, and off by a rounding of the last bits. */
  Bounds3d around(const Bounds3d &box) const;
};

} // namespace forgedcc::render
