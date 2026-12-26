#pragma once

/** \file
 * The part of a camera's view between two distances, and what of a box or a mesh is inside it: what the sun's maps are
 * fitted to (lights/sun_maps.h). No GPU. "Inside" asks only for the view; what stands in front doesn't matter. Points are
 * relative to the camera's origin.
 */

#include "forgedcc/render/lights/triangle_groups.h"
#include "forgedcc/render/view.h"

#include "litestl/util/vector.h"

namespace forgedcc::render {

/** The slice is this much wider and higher than the picture, so that the samples of an accumulated frame, each moved by
 * less than a pixel, stay inside. */
constexpr double kSliceMargin = 1.0 / 128.0;

class ViewSlice {
public:
  /** From distance @p from to @p to along the view direction of @p v. */
  ViewSlice(const ViewMatrices &v, double from, double to);

  /** A point's distance from the camera along its view direction. */
  double depth(const double3 &p) const
  {
    return forward_.dot(p) + back_;
  }
  /** The distances of a box's nearest and farthest corner. */
  void depths(const Bounds3d &box, double *from, double *to) const;
  enum class Place { Outside, Across, Inside };
  /** Outside and Inside are certain; Across can be a box that only comes near an edge of the slice. */
  Place place(const Bounds3d &box) const;
  /** Appends points whose hull holds the part of @p box in the slice: nothing when none of it is. */
  void clip(const Bounds3d &box, litestl::util::Vector<double3> *out) const;
  /**
   * The distance of the nearest place in the slice of the triangles of @p m, which @p world puts there relative to the
   * camera's origin; or @p best when they have nothing nearer. @p groups are the mesh's, null to look at every triangle.
   */
  double nearest(const RenderMesh &m, const Mat4d &world, const litestl::util::Vector<TriangleGroup> *groups,
                 double best) const;

private:
  /* A point is inside where all six are at least 0: the picture's sides, then `from` and `to`. */
  struct Plane {
    double3 normal;
    double offset = 0.0;
    double at(const double3 &p) const
    {
      return normal.dot(p) + offset;
    }
  };
  /* A convex polygon while it is cut: a quad by six planes has at most ten corners. */
  struct Polygon;
  static void cut(Polygon *polygon, const Plane &plane);

  Plane planes_[6];
  double3 corners_[8];
  double3 forward_;
  double back_ = 0.0;
};

} // namespace forgedcc::render
