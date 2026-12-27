#pragma once

/** \file
 * Boxes in the plane, and the axis for a sweep that finds the ones that meet: the boxes are sorted along it, and each is
 * compared with those that begin within it.
 */

#include "litestl/math/vector.h"

#include <cmath>
#include <limits>

namespace forgedcc::render::cut {

struct Box2 {
  litestl::math::double2 low, high;

  bool meets(const Box2 &b) const
  {
    return low[0] < b.high[0] && b.low[0] < high[0] && low[1] < b.high[1] && b.low[1] < high[1];
  }
};

/**
 * The axis, 0 or 1, along which @p boxes, which are each a Box2 or more, are narrower, relative to the extent of them all.
 * Along the other one, a row of boxes would be compared each with each. 0 when both are alike.
 */
template <typename Boxes> int sweepAxis(const Boxes &boxes)
{
  constexpr double kFar = std::numeric_limits<double>::infinity();
  double share[2]; /* the boxes' widths together, as a part of the extent */
  for (int k = 0; k < 2; k++) {
    double low = kFar, high = -kFar, widths = 0.0;
    for (const Box2 &b : boxes) {
      low = std::fmin(low, b.low[k]);
      high = std::fmax(high, b.high[k]);
      widths += b.high[k] - b.low[k];
    }
    share[k] = high > low ? widths / (high - low) : kFar;
  }
  return share[1] < share[0] ? 1 : 0;
}

} // namespace forgedcc::render::cut
