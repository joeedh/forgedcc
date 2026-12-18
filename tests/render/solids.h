#pragma once

/* Solids for the back-face pass's experiment and tests (stage 2b of
 * docs/plans/2026-12-17-renderer-pipeline-implementation.md): convex polygons made into flat-shaded meshes, each face
 * turned to face away from a point inside. */

#include "forgedcc/render/world.h"

#include <vector>

namespace rtest::solids {

struct V3 {
  double x, y, z;
};
using Polygon = std::vector<V3>;

/** Flat-shaded triangles of convex @p polys, each turned to face away from @p centre; face @p flip faces in. Each
 * polygon's vertices have its index as their face number. */
forgedcc::render::RenderMesh meshOf(uint64_t id, const std::vector<Polygon> &polys, V3 centre, int flip = -1);

/** A box from −h to h, with the top (+z) cut into n × n and each side into s strips: T-junctions where they meet.
 * @p open leaves the top out. */
std::vector<Polygon> box(V3 h, int n = 1, int s = 1, bool open = false);

/** A prism 1 long in x and y whose cross-section in x and z has an angle of @p degrees at its thin edge. */
std::vector<Polygon> wedge(double degrees);

} // namespace rtest::solids
