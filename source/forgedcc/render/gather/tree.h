#pragma once

/** \file
 * The drawn triangles as rays see them: coredcc's tree over all of a world's visible objects, in world space less the
 * scene's centre, without copies, which copies.h has. Only shapes and places are in it, so it is kept while just
 * materials, lights or the camera change.
 *
 * - Positions are float in the tree and double elsewhere.
 * - A mirrored object's triangles are turned round, so that a hit's side is right for every object.
 */

#include "forgedcc/render/world.h"

#include "coredcc/bvh/geometry_bvh.h"

namespace forgedcc::render::gather {

/** Whether an object is in the tree. One that has only copies isn't. */
inline bool gathered(const RenderObject &o)
{
  return o.visible && o.mesh != 0;
}

/** A triangle of the scene. */
struct TriangleRef {
  /** -1 for none. Else its number in the RayTree, or for a copy in the copy's mesh. */
  int32_t triangle = -1;
  /** Its number in the CopyTrees, or -1 for a triangle of the RayTree. */
  int32_t copy = -1;
};

struct SurfaceHit : TriangleRef {
  double t = 0.0;
  double u = 0.0, v = 0.0;
  bool back = false;
};

/**
 * What the trees' places are less the world's by: the middle of the visible objects' bounds.
 *
 * With copies it is rounded to a grid, 1/16 of the scene's diagonal after that is rounded up to a power of two, and is
 * that of the scene before a cut. So a copy that moves at the scene's edge, or a plane that moves through copies, seldom
 * changes it, and the trees stay.
 */
double3 sceneCentre(const RenderWorld &world);
/** How far a ray starts from the surface it leaves. */
double rayOffset(const RenderWorld &world);

class RayTree {
public:
  using Tree = coredcc::GeometryBvh<coredcc::TriangleSource<float>>;

  /** Whether it was built from the visible objects that @p world has now, with their meshes' versions and places, less
   * @p centre. */
  bool current(const RenderWorld &world, const MeshIndex &meshes, const double3 &centre) const;
  /** On an error it is empty. */
  coredcc::Status build(const RenderWorld &world, const MeshIndex &meshes, const double3 &centre, int threads);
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
  litestl::util::Vector<Part> parts_;
  /* By triangle. */
  litestl::util::Vector<uint32_t> rows_;
  litestl::util::Vector<float3> normals_;
};

/** A mesh's triangles at a place, turned round if that mirrors. */
class PlacedMesh {
public:
  PlacedMesh(const RenderMesh &mesh, const Mat4d &place);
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

/** The unit normal of the plane through a triangle's corners, or +z for one without an area. */
float3 planeNormal(const double3 corners[3]);

/** The triangles of @p world's visible objects, without copies. */
uint64_t visibleTriangles(const RenderWorld &world, const MeshIndex &meshes);

} // namespace forgedcc::render::gather
