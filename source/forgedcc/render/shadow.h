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
 */

#include "forgedcc/render/view.h"

namespace forgedcc::render {

struct ShadowView {
  /** False when nothing in view can receive a shadow, or the sun casts none. */
  bool valid = false;
  /** Relative world (world minus the camera's origin) to the map's clip space. */
  Mat4d viewProjection;
  /** The world's units per texel, across the map. */
  double texelWorld = 0.0;
  /** The world's units from depth 1 to depth 0, along the sun. */
  double depthSpan = 0.0;
  /** The world bounds of the receivers. */
  Bounds3d receivers;
};

/** The texels of margin around the receivers: the 3×3 filter with bilinear taps reaches 2. */
constexpr double kShadowMarginTexels = 4.0;

/**
 * Whether @p bounds (world) may be inside the view @p v: false only when its eight corners are all
 * outside one plane of the view's frustum, so it errs towards "inside".
 */
bool boundsInView(const ViewMatrices &v, const Bounds3d &bounds);

/** The shadow view of @p world's sun for the camera's view @p v, into a map @p mapSize texels square. */
ShadowView fitShadow(const RenderWorld &world, const ViewMatrices &v, uint32_t mapSize);

/** The same for light travelling along @p direction in place of the sun's own (stage 6c: a point of its disc). */
ShadowView fitShadow(const RenderWorld &world, const ViewMatrices &v, uint32_t mapSize, const float3 &direction);

/** The same for any light travelling along @p direction, whatever the world's sun is (stage 7: the environment's). */
ShadowView fitShadowAlong(const RenderWorld &world, const ViewMatrices &v, uint32_t mapSize, const float3 &direction);

} // namespace forgedcc::render
