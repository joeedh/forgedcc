#pragma once

/** \file
 * The drawn triangles as rays see them: coredcc's tree over all of a world's visible objects, in world space less the
 * scene's centre, without copies. Only shapes and places are in it, so it is kept while just materials, lights or the camera change.
 *
 * - Positions are float in the tree and double elsewhere.
 * - A mirrored object's triangles are turned round, so that a hit's side is right for every object.
 */

#include "forgedcc/render/world.h"

#include "coredcc/bvh/geometry_bvh.h"

namespace forgedcc::render::gather {

/** The pressure test's switches (docs/plans/2026-12-26-copies-in-bounced-light.md, section 8), read by the prototype. */
struct Pressure {
  /** 0: the exact centre. 1: the plan's rounded centre and offset. 2: the rounded centre, the exact offset. With 4 added,
   * of the scene's bounds before a cut; with 8, also without copies. */
  int centre = 0;
  /** 0: the prototype's. 1: copies' glowing triangles are listed. 2: only rays that meet them by chance find them, at full
   * weight. 3: copies don't glow. */
  int glow = 0;
  /** Mistakes made on purpose, to see what the tests would notice. */
  int mistake = 0;
};
inline Pressure pressure;

/** Whether an object is in the tree. Copies aren't yet (docs/renderer/copies.md), so one that has only copies isn't. */
inline bool gathered(const RenderObject &o)
{
  return o.visible && o.mesh != 0;
}

class RayTree {
public:
  using Tree = coredcc::GeometryBvh<coredcc::TriangleSource<float>>;

  /** Whether it was built from the visible objects that @p world has now, with their meshes' versions and places. */
  bool current(const RenderWorld &world, const MeshIndex &meshes) const;
  /** Whether its places are less the centre that @p world has now. Copies count for the centre, but aren't in this tree. */
  bool centred(const RenderWorld &world) const;
  /** On an error it is empty. */
  coredcc::Status build(const RenderWorld &world, const MeshIndex &meshes, int threads);
  void clear();

  const Tree &tree() const
  {
    return tree_;
  }
  int triangleCount() const
  {
    return int(rows_.size());
  }
  /** Which visible object a triangle is of, counted from 0. */
  int row(int triangle) const
  {
    return int(rows_[triangle]);
  }
  /** The triangle's number in its object's mesh. */
  uint32_t inMesh(int triangle) const
  {
    return uint32_t(triangle) - parts_[row(triangle)].firstTriangle;
  }
  /** Of the triangle's plane, unit, to its front. */
  const float3 &normal(int triangle) const
  {
    return normals_[triangle];
  }
  bool mirrored(int row) const
  {
    return parts_[row].mirrored;
  }
  const Mat4d &normalMatrix(int row) const
  {
    return parts_[row].normals;
  }
  const double3 &centre() const
  {
    return centre_;
  }
  size_t bytes() const;
  /** How far a ray starts from the surface it leaves. */
  double offset() const
  {
    return offset_;
  }

private:
  struct Part {
    uint64_t mesh = 0, version = 0;
    Mat4d world, normals;
    uint32_t firstTriangle = 0;
    bool mirrored = false;
  };
  Tree tree_;
  bool built_ = false;
  double3 centre_{0.0, 0.0, 0.0};
  double offset_ = 0.0;
  litestl::util::Vector<Part> parts_;
  /* By triangle. */
  litestl::util::Vector<uint32_t> rows_;
  litestl::util::Vector<float3> normals_;
};

/** An object's triangles in world space less @p centre, turned round if it is mirrored. */
class PlacedMesh {
public:
  PlacedMesh(const RenderObject &object, const RenderMesh &mesh, const double3 &centre);
  void corners(uint32_t triangle, double3 out[3]) const;
  bool mirrored() const
  {
    return mirrored_;
  }

private:
  const RenderMesh &mesh_;
  Mat4d place_;
  bool mirrored_;
};

/** The triangles of @p world's visible objects. */
uint64_t visibleTriangles(const RenderWorld &world, const MeshIndex &meshes);
/** The triangles of the meshes that its visible objects' copies use, each mesh counted once. */
uint64_t sharedTriangles(const RenderWorld &world, const MeshIndex &meshes);

} // namespace forgedcc::render::gather
