#pragma once

/** \file
 * The sun's shadow on ground that reaches far: four maps in the quarters of the one shadow map, each for a part of the
 * view between two distances, so that near ground gets fine texels (docs/renderer/shadows.md, "The sun";
 * docs/plans/2026-12-26-sun-shadows-on-large-objects.md). No GPU.
 *
 * - **When:** SunShadowSplit::Auto takes them when a texel of the one map (shadow.h) is long on level ground: more than
 *   kSplitPixels pixels of a picture 1024 pixels high, at the nearest surface in view.
 * - **Which distances:** from the nearest to the farthest surface in view, each map ending at the same multiple of the
 *   distance where it starts.
 * - **What each covers:** the part of the receivers' boxes in its slice of the view, seen from the sun, with its two
 *   sides fitted apart. A slice without a receiver has no map.
 * - **Steady texels:** their size comes from a list and their edges lie at whole texels from the world's origin, so
 *   that a shadow's edge doesn't crawl while the camera moves.
 * - **Depth** runs as in the one map: to the nearest caster over the map, wherever that is.
 */

#include "forgedcc/render/lights/fit_boxes.h"
#include "forgedcc/render/lights/triangle_groups.h"
#include "forgedcc/render/shadow.h"
#include "forgedcc/render/view.h"

#include "litestl/util/vector.h"

namespace forgedcc::render {

/** Auto splits the map where a texel is longer than this many pixels. */
constexpr double kSplitPixels = 6.0;
/** The height of the picture that those pixels are counted in, so that a picture's size doesn't change its shadows. */
constexpr double kSplitPictureHeight = 1024.0;
/** The sine of the lowest sun that the length of a texel on the ground is worked out for. */
constexpr double kSplitLowestSun = 0.02;

/** What of a view the four maps are for. It doesn't depend on the sun, so one serves for every point of a wide sun. */
struct SunSlices {
  /** False: the one map serves. */
  bool split = false;
  /** The distance of the nearest surface in view, when it was looked for and found. */
  double nearest = 0.0;
  /** Where each map starts and the last one ends, along the view. */
  double ends[kSunQuarters + 1] = {};
  /** What each slice has of the receivers, relative to the camera's origin: the boxes that are all in it, and points around
   * its part of the others. */
  litestl::util::Vector<Bounds3d> inside[kSunQuarters];
  litestl::util::Vector<double3> seen[kSunQuarters];
};

/**
 * Whether the view @p v of @p world is to have four maps in place of @p one, the map that fitShadow made for the sun,
 * and their slices. @p boxes are those of the world and the view. @p groups makes finding the nearest surface quick; without it every triangle near enough is looked at.
 */
SunSlices sliceForSun(const RenderWorld &world, const FitBoxes &boxes, const ViewMatrices &v, uint32_t mapSize,
                      const ShadowView &one, SunShadowSplit split, TriangleGroups *groups);

/** Fits the quarters of @p s to @p slices, which are split, for light travelling along @p direction. @p boxes are those that
 * the slices were made from: what casts. */
void fitQuarters(ShadowView *s, const SunSlices &slices, const FitBoxes &boxes, const ViewMatrices &v, uint32_t mapSize,
                 const float3 &direction);

/** The sun's shadow in a frame: the one map, and its quarters if they are to be used, whose slices go to @p slices. It isn't
 * valid when the sun casts none, and @p boxes may then be empty. */
ShadowView fitSun(const RenderWorld &world, const FitBoxes &boxes, const ViewMatrices &v, uint32_t mapSize,
                  SunShadowSplit split, TriangleGroups *groups = nullptr, SunSlices *slices = nullptr);
/** The same with boxes of its own. */
ShadowView fitSun(const RenderWorld &world, const ViewMatrices &v, uint32_t mapSize, SunShadowSplit split,
                  TriangleGroups *groups = nullptr, SunSlices *slices = nullptr);

} // namespace forgedcc::render
