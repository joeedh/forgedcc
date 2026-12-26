#pragma once

/** \file
 * The part of an object that a camera sees between two distances, for fitting the sun's map: the prototype of
 * docs/plans/2026-12-26-sun-shadows-on-large-objects.md. No GPU. "Sees" means inside the view: what stands in front
 * isn't asked.
 */

#include "forgedcc/render/view.h"

#include "litestl/util/vector.h"

namespace forgedcc::render {

/** The part of a view between two distances, as six planes and eight corners, relative to the camera's origin. */
class ViewSlice {
public:
  ViewSlice(const ViewMatrices &v, double from, double to);
  /** Distance from the camera along its view direction. */
  double depth(const double3 &p) const
  {
    return p.dot(forward_) + back_;
  }
  /** A pixel's height in the world at @p depth, for a picture 1024 pixels high. */
  double pixelAt(double depth) const;
  /** How far inside plane @p k the point is; below 0 is outside. */
  double inside(int k, const double3 &p) const
  {
    return p.dot(normals_[k]) + offsets_[k];
  }
  const double3 &corner(int i) const
  {
    return corners_[i];
  }

private:
  double3 normals_[6];
  double offsets_[6];
  double3 corners_[8];
  double3 forward_;
  double back_ = 0.0;
  double pixelSlope_ = 0.0, pixelConstant_ = 0.0;
};

/**
 * Appends points, relative to the camera's origin @p origin, whose hull holds the part of @p p inside @p slice: nothing when none of
 * it is. With @p triangles its triangles are clipped, else the box @p bounds around it, in the world (always for copies).
 */
void regionSeen(const ViewSlice &slice, const Placed &p, const Bounds3d &bounds, const double3 &origin, bool triangles,
                litestl::util::Vector<double3> *out);

} // namespace forgedcc::render
