#pragma once

/** \file
 * A point light's shadow cube, fitted to the casters (stage 4b of
 * docs/plans/2026-12-17-renderer-pipeline-implementation.md, "The fitted cube"). No GPU: the renderer draws the faces
 * from these matrices, and the main pass looks the cube up with the same M (lighting.slang, pointVisibility).
 *
 * For a light at p and casters whose bounds have centre c and half diagonal r, with d = |c − p|:
 * - **d > 1.5 r:** Z = (c − p) / d, X = unit(helper × Z), Y = Z × X, with the world's z as the helper, or its x when Z
 *   is within about 26° of vertical (as the sun's frame in shadow.cc). k = 0.98 · √(d² − r²) / r, at most 1,000, so
 *   the casters' sphere fills 98% of the +Z face.
 * - **Otherwise** (the light among the casters): the world's axes and k = 1.
 *
 * A spot's cone can be tighter than the casters (stage 6b): with Z along the spot, X and Y as above, and
 * k = 0.98 / tan(half the cone's angle), the cone fills 98% of the +Z face. That is taken when its k is the larger.
 *
 * M has the rows k·X, k·Y, Z, and the cube is drawn from and looked up with M · (x − p). M is linear, so points on
 * one ray from the light stay on one ray, in the same order. A face's depth is near / m, where m is the largest
 * component of |M · (x − p)|, with near = 1e-4 · (d + r) and no far plane. What is nearer than that casts nothing.
 */

#include "forgedcc/render/mat4.h"
#include "forgedcc/render/world.h"

namespace forgedcc::render {

/** The largest stretch of a fitted cube. */
constexpr double kMaxCubeStretch = 1000.0;

struct CubeShadow {
  /** False without casters: the light then casts nothing. */
  bool valid = false;
  /** Whether the cube is turned and stretched toward the casters, or has the world's axes. */
  bool fitted = false;
  /** The light, in the world. */
  double3 position;
  /** M's rows without the stretch: unit, right-handed. */
  double3 x{1.0, 0.0, 0.0}, y{0.0, 1.0, 0.0}, z{0.0, 0.0, 1.0};
  double k = 1.0;
  double nearDepth = 0.0;

  /** M · @p v, for @p v a world offset from the light. */
  double3 toCube(const double3 &v) const
  {
    return double3(k * x.dot(v), k * y.dot(v), z.dot(v));
  }
  /** The largest component of |M · (@p point − p)|: the depth of @p point is nearDepth over it. */
  double cubeDistance(const double3 &point) const;
  /**
   * Face @p face's matrix (0 to 5: +X, −X, +Y, −Y, +Z, −Z, WebGPU's layer order) from positions relative to
   * @p origin to clip space, with reversed depth: (sc, −tc, near, m) in the terms of WebGPU's cube lookup, so that a
   * texel drawn there is the one the lookup in that direction reads.
   */
  Mat4d faceViewProjection(int face, const double3 &origin) const;
  /** The world's width of a texel at @p point, on faces of @p size texels: 2 m / (N k). */
  double texelWorld(const double3 &point, uint32_t size) const;
};

/** A spot's cone, for fitCube: its unit direction, and half its angle in radians; 0 for a light without one. */
struct CubeCone {
  double3 direction{0.0, 0.0, -1.0};
  double halfAngle = 0.0;
};

/** The cube of a light at @p light for casters with the union of bounds @p casters, or for its @p cone when that is
 * tighter; not valid when there are no casters. Without @p fit, the plain cube: the world's axes and k = 1. */
CubeShadow fitCube(const double3 &light, const Bounds3d &casters, const CubeCone &cone = CubeCone(), bool fit = true);

} // namespace forgedcc::render
