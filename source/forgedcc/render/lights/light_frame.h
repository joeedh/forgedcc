#pragma once

/** \file
 * The axes that a shadow map of parallel light is fitted on (shadow.h, lights/sun_maps.h).
 */

#include "forgedcc/render/world.h"

namespace forgedcc::render {

/** z towards the light, x and y across it: unit, right-handed. */
struct LightFrame {
  double3 x, y, z;

  /** For light travelling along @p direction, of any length but 0. */
  explicit LightFrame(const float3 &direction);

  double3 of(const double3 &p) const
  {
    return double3(p.dot(x), p.dot(y), p.dot(z));
  }
  /**
   * The box around @p box on these axes: what `of` gives its eight corners, to the last bit. A sum of three products grows
   * with each of them, also when it is rounded, so the least products make the least sum.
   */
  Bounds3d around(const Bounds3d &box) const;
};

} // namespace forgedcc::render
