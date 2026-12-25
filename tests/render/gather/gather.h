#pragma once

/** \file
 * Gathered light, as docs/plans/2026-12-24-bounced-light.md, section 3, describes it: the light that arrives at the
 * surfaces a camera sees from the environment, from glowing surfaces, and from every surface that light reflects off.
 * Stage 0's program; no GPU.
 *
 * 1. A point at every `step`-th pixel in each direction.
 * 2. `rays` rays from each, more of them near the normal, and `aimed` more at glowing triangles if there are any.
 * 3. The rays' hits sorted into cells, and a cell's hits into groups that see each other. A group's light is the mean
 *    of up to `pathsPerCell` paths, each from another hit.
 * 4. A blur along rows, then columns, which goes outwards from the centre and stops at the first edge.
 *
 * Not in it: the sun's and the lamps' own light at the points, which the renderer adds.
 */

#include "scene.h"

namespace forgedcc::render::gather {

struct GatherSettings {
  /** Pixels from one point to the next. */
  int step = 4;
  int rays = 32;
  /** Rays from each point at glowing triangles, besides the others. The plan doesn't say how many. */
  int aimed = 8;
  int pathsPerCell = 128;
  /** The blur's reach, in points: 2 is 5 x 5. */
  int blur = 2;
  /** Surfaces that a path's light may have reflected off. */
  int maxBounces = 64;
  /** From the second bounce on, a path goes on with the chance of the surface's brightest channel. */
  bool endedByChance = true;
  /** A cell's size is the smallest power of two that is at least this many pixels at the hit. The plan doesn't say how
   * many; 32 gives cells of 0.25 to 0.5 m in a room at 512 pixels, the sizes that its simulation used. */
  double cellPixels = 32.0;
  int threads = 8;

  /** What the plan's first draft had by default. */
  static GatherSettings draft1();
};

/** Seconds. */
struct GatherTimes {
  double camera = 0.0, first = 0.0, sort = 0.0, walls = 0.0, paths = 0.0, sum = 0.0, blur = 0.0;
  /** All of it, from start to end. The tree isn't in it. */
  double total = 0.0;
};

struct GatherCounts {
  int64_t cameraRays = 0, firstRays = 0, wallRays = 0, pathRays = 0;
  int64_t points = 0, hits = 0, cells = 0, groups = 0, paths = 0;
  int64_t mostGroups = 0;
  int64_t rays() const
  {
    return cameraRays + firstRays + wallRays + pathRays;
  }
};

/** A surface point that the camera sees. */
struct GatherPoint {
  /** Less the scene's centre. */
  double3 position;
  /** The surface's own normal, which a coarse mesh smooths, and its triangle's; both unit, both to the camera's side. */
  float3 normal;
  float3 flat;
  float depth = 0.0f;
  /** -1 where the camera sees nothing. */
  int triangle = -1;
};

struct Gathered {
  uint32_t width = 0, height = 0;
  Vector<GatherPoint> points;
  /** Irradiance, and the share of the environment's light that arrives. Before the blur, and after it. */
  Vector<litestl::math::Vec<float, 4>> raw, light;
  GatherTimes times;
  GatherCounts counts;

  /** Of `light` and the points' depths and normals, byte by byte. */
  uint64_t hash() const;
};

/** Gathers for @p scene's camera and a picture of @p width by @p height. */
void gather(const Scene &scene, const GatherSettings &settings, uint32_t width, uint32_t height, Gathered *out);

/** What gathering stands for, by long path tracing: @p paths paths from the point, without a cache, a blur or a limit
 * on bounces, and none aimed. */
double3 referenceAt(const Scene &scene, const GatherPoint &point, int paths, uint64_t seed);
/** The sun's and the lamps' own light at the point. */
double3 directAt(const Scene &scene, const GatherPoint &point);

} // namespace forgedcc::render::gather
