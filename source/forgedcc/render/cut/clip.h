#pragma once

/** \file
 * Cutting a mesh by a plane (docs/plans/2026-12-19-cut-view.md, "Steps", 1 and 2). No GPU.
 *
 * A point within the mesh's snapping tolerance of the plane counts as on it, and a point on the plane counts as left
 * out. So a box cut exactly at its top is cut there, and a lid resting on that plane is gone.
 */

#include "forgedcc/render/world.h"

namespace forgedcc::render::cut {

/** A plane: what its normal points to is left out. */
struct CutPlane {
  /** Unit length. */
  double3 normal{0.0, -1.0, 0.0};
  /** normal · p for a point p of the plane. */
  double distance = 0.0;

  /** How far @p p is from the plane: above 0 on the kept side. */
  double depth(const double3 &p) const
  {
    return distance - normal.dot(p);
  }
};

/** The plane through @p point. An error when @p normal is zero, or something isn't finite. */
coredcc::Result<CutPlane> planeThrough(const double3 &point, const double3 &normal);

/** @p plane, in the world, in the frame that @p world takes to the world. False when the matrix flattens it away. */
bool planeInFrame(const CutPlane &plane, const Mat4d &world, CutPlane *out);

/** The larger of 1e-6 of the mesh's size and 4 float steps of its largest coordinate, in the mesh's units. */
double snapTolerance(const RenderMesh &mesh);

/** The distance from the largest coordinate of @p mesh to the next float. */
double floatStep(const RenderMesh &mesh);

/** One end of an edge that the plane crosses. */
struct CutEnd {
  float3 point;
  double depth = 0.0;
};

/**
 * Where the plane crosses the edge from @p kept to @p left: the point @p left itself when it is on the plane. The same
 * bits whichever triangle asks, since it is worked out from the ends in a fixed order. @p share, if given, gets how far
 * along it lies from @p kept, 0 to 1.
 */
float3 edgePoint(const CutEnd &kept, const CutEnd &left, double tolerance, double *share = nullptr);

enum class PlaneSide : int32_t { Kept, LeftOut, Crossing };

/** Where the mesh's bounds lie. Crossing can also mean that only the bounds cross the plane. */
PlaneSide sideOf(const RenderMesh &mesh, const CutPlane &plane, double tolerance);
/** The same for a box. An empty one is kept. */
PlaneSide sideOf(const Bounds3f &box, const CutPlane &plane, double tolerance);

/**
 * The part of @p mesh on the kept side, in @p out: positions, normals, faces, UV sets, indices, parts and bounds; its id
 * and version are the caller's. Every part stays, those that are cut away without triangles, so that they still match
 * RenderObject::partMaterials. Returns Kept when no triangle changed and LeftOut when none is left; @p out is then not to be used.
 */
PlaneSide clipMesh(const RenderMesh &mesh, const CutPlane &plane, double tolerance, RenderMesh *out);

} // namespace forgedcc::render::cut
