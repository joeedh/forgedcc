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

/** What is clipped to the view: the box around each object, the boxes of its triangles in groups of 64 neighbours, or its
 * triangles. */
enum class ClipTo { Boxes, Groups, Triangles };

/** The most maps the sun has in one frame (the prototype of docs/plans/2026-12-26-sun-shadows-on-large-objects.md). */
constexpr uint32_t kMaxSunMaps = 4;

/**
 * How the sun's map is fitted. The prototype's switches: with none set, the fit is the one that shipped before it, to the
 * byte. tests/render/sun/ measures them.
 */
struct SunFit {
  /** Fit to the part of the receivers that the camera sees, instead of to their whole bounds. */
  bool clip = false;
  /** With clip. Finer is tighter and takes longer. */
  ClipTo clipTo = ClipTo::Boxes;
  /** The map's two sides are fitted apart, so a texel may be longer one way. */
  bool rect = false;
  /** Maps by distance from the camera, 1 to kMaxSunMaps, side by side in one texture. */
  uint32_t maps = 1;
  /** Where one map ends and the next starts: 0 at even distances, 1 at even ratios. */
  double ratio = 0.85;
  /** Keep the texels at the same places in the world while the camera moves. */
  bool steady = false;
  /** Move the point looked up along its normal, by the reach of this many texels; 0 is the old lookup. */
  float normalOffset = 0.0f;
  /** Fit as before unless a texel of that fit is wider than this many pixels at the nearest surface seen; 0: always fit
   * the new way. */
  double coarse = 0.0;
  /** With coarse: measure the texel along level ground, where a low sun draws it out by one over the sine of its height. */
  bool level = false;
  /** Several maps are the quarters of one map of the size given, instead of each having that size. */
  bool within = false;

  uint32_t mapTexels(uint32_t mapSize, uint32_t count) const { return within && count > 1 ? mapSize / 2 : mapSize; }
};

/** CLAUDENOTE: the pressure test's: FORGEDCC_SUN_FIT="maps coarse ratio" sets every frame's default. */
SunFit sunFitFromEnvironment();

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

  /* With a SunFit that changes the fit. `viewProjection` is then the first map's, the one nearest the camera. */
  /** 0 for the old fit. */
  uint32_t maps = 0;
  Mat4d matrices[kMaxSunMaps];
  /** A texel's two sides in the world, across the sun. */
  double texels[kMaxSunMaps][2] = {};
  /** The sun's axes across the map, unit. */
  double3 across, up;
  float normalOffset = 0.0f;
  /** The distance from the camera where each map ends. */
  double ends[kMaxSunMaps] = {};
};

/** The texels of margin around the receivers: the 3×3 filter with bilinear taps reaches 2. */
constexpr double kShadowMarginTexels = 4.0;

/**
 * Whether @p bounds (world) may be inside the view @p v: false only when its eight corners are all
 * outside one plane of the view's frustum, so it errs towards "inside".
 */
bool boundsInView(const ViewMatrices &v, const Bounds3d &bounds);

/** The shadow view of @p world's sun for the camera's view @p v, into a map @p mapSize texels square. */
ShadowView fitShadow(const RenderWorld &world, const ViewMatrices &v, uint32_t mapSize, const SunFit &fit = SunFit());

/** The same for light travelling along @p direction in place of the sun's own (stage 6c: a point of its disc). */
ShadowView fitShadow(const RenderWorld &world, const ViewMatrices &v, uint32_t mapSize, const float3 &direction,
                     const SunFit &fit = SunFit());

/** The same for any light travelling along @p direction, whatever the world's sun is (stage 7: the environment's). */
ShadowView fitShadowAlong(const RenderWorld &world, const ViewMatrices &v, uint32_t mapSize, const float3 &direction,
                          const SunFit &fit = SunFit());

} // namespace forgedcc::render
