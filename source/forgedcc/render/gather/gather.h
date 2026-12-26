#pragma once

/** \file
 * Gathered light: the light that arrives at the surfaces a camera sees from the environment, from glowing surfaces, and
 * from every surface that light reflects off. Worked out on the CPU, without a GPU.
 *
 * - docs/renderer/bounced-light.md explains how it works; docs/plans/2026-12-24-bounced-light.md is the plan.
 * - It gives light at every `step`-th pixel in each direction. Not in it: the sun's and the lamps' own light at those
 *   points, which the renderer adds.
 * - The same world, settings and size give the same bytes, whatever the number of threads.
 */

#include "forgedcc/render/gather/copies.h"
#include "forgedcc/render/gather/tree.h"

#include "forgedcc/render/lights/environment_points.h"

#include "litestl/util/string.h"

namespace forgedcc::render::gather {

struct GatherSettings {
  /** Rays from each point over its hemisphere, 4 to 256. */
  int rays = 32;
  /** 1 to 12: litestl's pool has no more. */
  int threads = 8;

  /* The rest is measured, and left alone but by the tests and the timing program. */

  /** Pixels from one point to the next. */
  int step = 4;
  /** Rays from each point at glowing triangles if there are any, and as many at an environment picture. */
  int aimed = 8;
  int pathsPerCell = 256;
  /** The blur's reach, in points: 2 is 5 x 5. */
  int blur = 2;
  /** Surfaces that a path's light may have reflected off. */
  int maxBounces = 64;
  /** From the second bounce on, a path goes on with the chance of the surface's brightest channel. */
  bool endedByChance = true;
  /** At each bounce one lamp, picked by the light it could give there, or else all of them. */
  bool oneLamp = true;
  /** A cell's size is the smallest power of two that is at least this many pixels at the hit. */
  double cellPixels = 32.0;
  /** The height of the rays that look for walls inside a cell, as a share of the cell. */
  double wallHeight = 1.0 / 16.0;
};

/** Seconds. */
struct GatherTimes {
  /** Finding out whether a tree can be kept, building it if not, and reading the lights and materials. */
  double tree = 0.0, scene = 0.0;
  /** The same for the copies' trees. */
  double copies = 0.0;
  double camera = 0.0, first = 0.0, sort = 0.0, walls = 0.0, paths = 0.0, sum = 0.0, blur = 0.0;
  /** From the camera's rays to the blur, without the three above. */
  double gather = 0.0;
  /** All of it. */
  double total = 0.0;
};

struct GatherCounts {
  int64_t cameraRays = 0, firstRays = 0, wallRays = 0, pathRays = 0, blurRays = 0;
  int64_t points = 0, hits = 0, cells = 0, groups = 0, paths = 0;
  int64_t mostGroups = 0;
  int64_t rays() const
  {
    return cameraRays + firstRays + wallRays + pathRays + blurRays;
  }
};

/** A surface point that the camera sees; no triangle where it sees nothing. */
struct GatherPoint : TriangleRef {
  /** In the world, less Gathered::centre. */
  double3 position{0.0, 0.0, 0.0};
  /** The surface's own normal, which a coarse mesh smooths, and its triangle's; both unit, in the world. */
  float3 normal{0.0f, 0.0f, 0.0f};
  float3 flat{0.0f, 0.0f, 0.0f};
  /** Along the camera's axis. */
  float depth = 0.0f;
};

constexpr uint8_t kLinkRight = 1, kLinkDown = 2;

struct Gathered {
  /** Empty, unless there is no light to give although nothing is wrong: then it says why, for the user. */
  litestl::util::string warning;
  /** In points, by rows from the top. Point (x, y) is at the centre of pixel (x, y) * step + step / 2, or of the
   * picture's last pixel in that direction where there is none. */
  uint32_t width = 0, height = 0;
  int step = 0;
  double3 centre{0.0, 0.0, 0.0};
  litestl::util::Vector<GatherPoint> points;
  /** For each point the irradiance and, last, the share that arrives of the light that the environment would give with
   * nothing in the way. 0 where the camera sees nothing. */
  litestl::util::Vector<litestl::math::Vec<float, 4>> light;
  /** For each point, whether light may be shared with the next one in its row (kLinkRight) and in its column
   * (kLinkDown): both lie on one smooth surface, and nothing, such as a thin wall, is between them. */
  litestl::util::Vector<uint8_t> links;
  /** For each point, where something stands between it and the next one in its row and in its column, if both lie on one
   * surface but aren't linked: how far along in the picture, from 0 to 1, halfway through that thing. Else -1. Between
   * two such points a reader at full size needs it, to know which side a pixel is on. */
  litestl::util::Vector<litestl::math::Vec<float, 2>> walls;
  /** The light before the blur. */
  litestl::util::Vector<litestl::math::Vec<float, 4>> raw;
  /** Copies left out because their transform is flat. */
  uint32_t flatCopies = 0;
  /** Glowing triangles in copies, each copy's counted. Over kMostGlowingInCopies (scene.h) no ray is aimed at them. */
  uint64_t glowingInCopies = 0;
  GatherTimes times;
  GatherCounts counts;

  /** Of `light` and the points' depths and normals, byte by byte. */
  uint64_t hash() const;
};

/** Above this many triangles (tracedTriangles()) there is a warning in place of light. */
constexpr uint64_t kMostTriangles = 8000000;
/** The same for copies, counted for each object that draws them: kMaxCopies counts a list that several objects share
 * once. A million take 1.1 s and 290 MB. */
constexpr uint64_t kMostCopies = 1048576;
/** That warning, or nothing if @p world isn't too large. */
litestl::util::string tooLarge(const RenderWorld &world, const MeshIndex &meshes);

/**
 * Gathers light, and keeps trees between calls: the last two of the objects, and the last two of the copies with the trees
 * of their meshes. A world without copies drops none of the copies'. For one document, since a mesh is known by its id and
 * version.
 */
class LightGatherer {
public:
  /** For @p world's camera and a picture of @p width by @p height pixels. @p world must be valid. */
  coredcc::Status gather(const RenderWorld &world, const GatherSettings &settings, uint32_t width, uint32_t height,
                         Gathered *out);

  /** How many trees of the visible objects' triangles it has built. */
  int treesBuilt() const
  {
    return built_;
  }
  /** How many times it has built the tree on top of the copies. */
  int copyTreesBuilt() const
  {
    return copiesBuilt_;
  }
  /** The trees of copied meshes that it keeps. */
  int meshTreesKept() const;
  /** Lets go of what it keeps. */
  void clear();

private:
  coredcc::Status updateTree(const RenderWorld &world, const MeshIndex &meshes, const double3 &centre, int threads);
  coredcc::Status updateCopies(const RenderWorld &world, const MeshIndex &meshes, const double3 &centre, int threads);
  void updatePicture(const Environment &environment);

  /* The first is the one used last. */
  RayTree trees_[2];
  CopyTrees copies_[2];
  int built_ = 0, copiesBuilt_ = 0;
  EnvironmentPoints picture_;
  uint64_t pictureHash_ = 0;
};

} // namespace forgedcc::render::gather
