#pragma once

/** \file
 * Normals averaged across the edges of a mesh whose faces are flat, for shapes that were bent, twisted or smoothed
 * (docs/rendering/smooth-shading.md; docs/plans/2026-12-28-shading-bent-meshes.md, part B). Without a GPU.
 *
 * - A face is the triangles that share vertices. Only flat ones are averaged: one whose normals differ from corner to corner
 *   was given smooth ones, and keeps them.
 * - Two faces are joined across an edge when their normals are at most the limit apart, and the edge has exactly two sides at the
 *   same two positions, which run in opposite directions.
 * - A corner gets the average of the faces that such edges connect around its position, each weighted by its angle there. Faces
 *   further than the limit from the corner's own face don't count, or the tip of a cone would get its axis.
 * - A flat part, which can be many faces, keeps its normal at a corner where it is at least twice as large as every other part.
 */

#include "forgedcc/render/world.h"

namespace forgedcc::render::extract {

/**
 * Averages @p mesh's normals across edges of at most @p limit radians. A limit of 0 changes nothing, and neither does any limit a
 * corner without such an edge, to the last bit. Positions, triangles and the count of vertices stay.
 */
void smoothNormals(float limit, RenderMesh *mesh);

/** The limit that a data block's meshes are drawn with. Its objects share them, so the smallest of the objects' limits counts, and
 * an object without one has 0: then the block is flat. It doesn't depend on the objects' order. */
struct SharedLimit {
  float angle = 0.0f;
  bool any = false;
  /** Whether two objects' limits differ, which is worth a warning. */
  bool differs = false;

  void add(float of)
  {
    differs = differs || (any && of != angle);
    angle = any && angle < of ? angle : of;
    any = true;
  }
};

} // namespace forgedcc::render::extract
