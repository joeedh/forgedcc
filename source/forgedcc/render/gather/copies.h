#pragma once

/** \file
 * Copies (RenderPlacements) as rays see them (docs/renderer/bounced-light.md, "Copies").
 *
 * - Each mesh that copies use has one ray tree, in the mesh's own space, however many copies there are.
 * - A tree on top has a box for each copy, in the world less the scene's centre. A ray that meets a copy's box is taken
 *   into the mesh's space, without normalising its direction, and asks that mesh's tree. So a distance along the ray
 *   means the same everywhere.
 * - Nothing is turned round for a mirrored copy: the side of a triangle that a ray meets is the same in both spaces.
 */

#include "forgedcc/render/gather/tree.h"
#include "forgedcc/render/placements.h"
#include "forgedcc/render/view.h"

#include <memory>

namespace forgedcc::render::gather {

/** One mesh's ray tree. It never changes, so that several CopyTrees can share it. */
struct MeshTree {
  uint64_t mesh = 0, version = 0;
  RayTree::Tree tree;
  /** Of each triangle's plane, unit, in the mesh's space. */
  litestl::util::Vector<float3> normals;
};
using MeshTrees = litestl::util::Vector<std::shared_ptr<const MeshTree>>;

struct PlacedCopy {
  /** From the world less the scene's centre into the mesh's space: three rows of four. */
  double inverse[12];
  /** Its mesh's tree. */
  int32_t tree = 0;
  /** Which of the visible objects with copies draws it, counted from 0, and its group's firstMaterial. */
  int32_t row = 0;
  int32_t firstMaterial = 0;

  double3 point(const double3 &p) const
  {
    return direction(p) + double3(inverse[3], inverse[7], inverse[11]);
  }
  double3 direction(const double3 &d) const
  {
    return double3(inverse[0] * d[0] + inverse[1] * d[1] + inverse[2] * d[2],
                   inverse[4] * d[0] + inverse[5] * d[1] + inverse[6] * d[2],
                   inverse[8] * d[0] + inverse[9] * d[1] + inverse[10] * d[2]);
  }
  /** A normal of the mesh in the world, not unit. Its side stays right for a mirrored copy. */
  double3 normal(const double3 &n) const
  {
    return double3(inverse[0] * n[0] + inverse[4] * n[1] + inverse[8] * n[2],
                   inverse[1] * n[0] + inverse[5] * n[1] + inverse[9] * n[2],
                   inverse[2] * n[0] + inverse[6] * n[1] + inverse[10] * n[2]);
  }
};

/** Whether an object is in the trees. */
inline bool hasGatheredCopies(const RenderObject &o)
{
  return o.visible && o.placements != 0;
}

/** Calls @p fn(place) for each copy of @p placed's clump that isn't flat (flattens()): from its mesh's space to the world
 * less @p centre. Gives the number of flat ones, which bounced light leaves out. */
template <class Fn> uint32_t forEachCopy(const Placed &placed, const double3 &centre, Fn &&fn)
{
  const RenderPlacements::Clump &c = *placed.clump;
  const Mat4d clump = relativeTo(placed.world, centre);
  uint32_t flat = 0;
  for (uint32_t i = c.first; i < c.first + c.count; i++) {
    const Mat4d place = clump * copyMatrix(&placed.placements->rows[int(i * 12)]);
    if (flattens(place)) {
      flat++;
      continue;
    }
    fn(place);
  }
  return flat;
}

/** The copies of one scene. The queries' `meets` has a byte for each of the visible objects with copies, 0 for those whose
 * copies the ray passes through; null for none. */
class CopyTrees {
public:
  /** Whether it was built from the copies that @p world has now, less @p centre. */
  bool current(const RenderWorld &world, const MeshIndex &meshes, const double3 &centre) const;
  /** Builds the tree on top, and those of the meshes that aren't in @p had. On an error it is empty. */
  coredcc::Status build(const RenderWorld &world, const MeshIndex &meshes, const double3 &centre, int threads,
                        MeshTrees had);
  void clear();

  const PlacedCopy &copy(int i) const
  {
    return copies_[i];
  }
  int copyCount() const
  {
    return int(copies_.size());
  }
  const MeshTrees &meshTrees() const
  {
    return trees_;
  }
  /** Copies left out because their transform is flat. */
  uint32_t flatCopies() const
  {
    return flat_;
  }

  /** Makes @p best nearer if a copy is hit nearer, with @p fronts by a triangle's front. A tie goes to the RayTree's hit,
   * then to the lower copy, then to the lower triangle. */
  void closest(const coredcc::Ray &ray, const uint8_t *meets, bool fronts, SurfaceHit *best) const;
  /** Whether the ray hits a copy. */
  bool any(const coredcc::Ray &ray, const uint8_t *meets) const;
  /** Whether no triangle of a copy is in @p box, widened by @p slack. True only when that is certain. */
  bool nothingIn(const Bounds3d &box, double slack, const uint8_t *meets) const;

private:
  /* What the trees were made of. */
  struct Source {
    uint64_t placements = 0, version = 0, meshVersion = 0;
    Mat4d world;
  };
  bool touches(const PlacedCopy &copy, const double3 &middle, const double3 &half) const;

  coredcc::Bvh<float> top_;
  litestl::util::Vector<PlacedCopy> copies_;
  MeshTrees trees_;
  litestl::util::Vector<Source> sources_;
  double3 centre_{0.0, 0.0, 0.0};
  uint32_t flat_ = 0;
  bool built_ = false;
};

} // namespace forgedcc::render::gather
