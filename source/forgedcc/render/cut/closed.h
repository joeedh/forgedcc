#pragma once

/** \file
 * The triangles of a mesh that enclose something (docs/plans/2026-12-19-cut-view.md, "Steps", 3), for finding its
 * section; pictures keep the mesh's own triangles. Worked out once for each version of a mesh.
 *
 * - Corners at the same position are one point, and a triangle with the same three points as an earlier one is dropped.
 * - Where an edge that no other triangle shares has the end of another such edge on it, its triangle is split there. So
 *   faces that meet in T-junctions count as joined.
 * - Triangles with an edge of their own are peeled off, again and again, until none is left.
 */

#include "forgedcc/render/cut/clip.h"

#include <span>

namespace forgedcc::render::cut {

/**
 * The spaces on both sides of a wall, as twice the space's number and 1 more if nothing is known of it; -1 for a space
 * that is known to be empty, and for both when they are the same: only solid and unknown spaces can fill a cell.
 */
struct WallSpaces {
  int behind = -1, front = -1;

  WallSpaces turned() const
  {
    return {front, behind};
  }
  bool any() const
  {
    return behind >= 0 || front >= 0;
  }
  bool operator==(const WallSpaces &) const = default;
};

struct ClosedMesh {
  /** Each position once. */
  litestl::util::Vector<float3> points;
  /** Three points per triangle: what is left after peeling. */
  litestl::util::Vector<uint32_t> triangles;
  /** Whether the mesh has `spaces`. */
  bool marked = false;
  /** One for each of `triangles`, or empty when the mesh isn't marked. */
  litestl::util::Vector<WallSpaces> spaces;
  /** Those of dropped triangles, by the triangle that was kept, in ascending order, as seen from its front. */
  struct Repeated {
    uint32_t triangle = 0;
    WallSpaces spaces;
  };
  litestl::util::Vector<Repeated> repeats;
  /** Three per triangle that was peeled off. */
  litestl::util::Vector<uint32_t> open;
  /** Triangles dropped because they came before, and edges split at T-junctions. */
  uint32_t repeated = 0;
  uint32_t splits = 0;
};

/** @p tolerance: how near an end must lie to an edge, the mesh's snapTolerance(). */
ClosedMesh closedPart(const RenderMesh &mesh, double tolerance);

/**
 * For each of @p from, inside cells of the section of @p mesh by @p plane: 1 in @p out when a ray along the plane's
 * normal, one way or the other, meets nothing of the closed mesh. Such a point is outside.
 */
void openToOutside(const ClosedMesh &mesh, const CutPlane &plane, std::span<const double3> from,
                   litestl::util::Vector<uint8_t> *out);

/** Two unit directions in a plane with the unit normal @p n: u × v = n. */
void planeAxes(const double3 &n, double3 *u, double3 *v);

} // namespace forgedcc::render::cut
