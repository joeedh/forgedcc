#pragma once

/** \file
 * The sun's shadow view for a frame (C2 step 5, docs/plans/2026-12-01-c2-offscreen-pbr.md, "The
 * frame", 1), on the CPU.
 *
 * - **Receivers** are the objects whose world bounds touch the camera's view.
 * - **The map** looks along the sun's direction, orthographic and square, over the receivers' bounds
 *   seen from the sun, with a margin of a few texels for the filter's reach.
 * - **Depth** runs from the receivers' far side to the nearest point, towards the sun, of every
 *   object whose bounds overlap the map's square. So a caster outside the view still casts.
 * - Reversed, like the camera's: depth 1 is nearest the sun, 0 farthest. Like the camera's matrices,
 *   the map's takes positions relative to the camera's origin.
 *
 * Where that map is too coarse for ground that reaches far, the sun gets four in the same texture, its quarters
 * (lights/sun_maps.h).
 */

#include "forgedcc/render/view.h"

namespace forgedcc::render {

struct FitBoxes;

/** Whether the sun's shadow map is split into quarters: where its texels are coarse, always, or never. */
enum class SunShadowSplit : int32_t { Auto, Always, Never };

/** The quarters of a split map, and how many are beside each other: quarter i has column i % 2 and row i / 2. */
constexpr uint32_t kSunQuarters = 4, kSunQuarterSide = 2;

/** One of the sun's maps in a quarter of the shadow map. */
struct SunQuarter {
  /** False when nothing in its part of the view can receive a shadow. */
  bool valid = false;
  /** Relative world to the quarter's own clip space. */
  Mat4d viewProjection;
  /** The world's units per texel, across the quarter and up. */
  double texelWorld[2] = {0.0, 0.0};
  double depthSpan = 0.0;
};

struct ShadowView {
  /** False when nothing in view can receive a shadow, or the sun casts none. */
  bool valid = false;
  /** Relative world (world minus the camera's origin) to the map's clip space. */
  Mat4d viewProjection;
  /** The world's units per texel, across the map. */
  double texelWorld = 0.0;
  /** The world's units from depth 1 to depth 0, along the sun. */
  double depthSpan = 0.0;
  /** The world's units by which a receiver's position can be off along the light, as the GPU interpolates it in floats. */
  double rounding = 0.0;
  /** The world bounds of the receivers. */
  Bounds3d receivers;
  /** The least distance of the receivers' boxes along the view direction; below 0 for one that reaches behind the camera. */
  double nearestBox = 0.0;
  /** True when the sun's map is split. The shadow is then in `quarters`, and the members above only describe
   * what a single map would have been. */
  bool split = false;
  SunQuarter quarters[kSunQuarters];
};

/** The texels of margin around the receivers: the 3×3 filter with bilinear taps reaches 2. */
constexpr double kShadowMarginTexels = 4.0;

/** ShadowView::rounding for each unit between the camera's origin and the farthest receiver: 16 steps of a float. */
constexpr double kPositionRounding = 1.0 / (1 << 19);

/** Moves the two ends of a map's depth apart a little, so that what lies on them is inside. */
void padDepths(double *nearest, double *farthest);

/**
 * Whether @p bounds (world) may be inside the view @p v: false only when its eight corners are all
 * outside one plane of the view's frustum, so it errs towards "inside".
 */
bool boundsInView(const ViewMatrices &v, const Bounds3d &bounds);

/** Whether @p world's sun is on and casts shadows. */
bool castsSunShadow(const RenderWorld &world);

/** The shadow view of @p world's sun for the camera's view @p v, into a map @p mapSize texels square. */
ShadowView fitShadow(const RenderWorld &world, const ViewMatrices &v, uint32_t mapSize);

/** The same map for any light travelling along @p direction, whatever the world's sun is: a point of the sun's disc (stage 6c)
 * or of the environment (stage 7). @p boxes are those of the world and the view (lights/fit_boxes.h). */
ShadowView fitShadowAlong(const FitBoxes &boxes, uint32_t mapSize, const float3 &direction);

} // namespace forgedcc::render
