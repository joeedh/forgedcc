#pragma once

/** \file
 * Copies (RenderPlacements) as rays see them. A PROTOTYPE, for measuring:
 * docs/plans/2026-12-26-copies-in-bounced-light-prototype.md.
 *
 * - Each mesh that copies use has one ray tree, in the mesh's own space.
 * - A small tree on top has a box for each copy, in the world less the scene's centre. A ray that meets a copy's box is
 *   taken into the mesh's space, without normalising its direction, and asks that mesh's tree. So a distance along the
 *   ray means the same everywhere.
 * - Nothing has to be turned for a mirrored copy: which side of a triangle a ray meets stays the same in both spaces.
 */

#include "forgedcc/render/world.h"

#include "coredcc/bvh/geometry_bvh.h"

#include <bit>
#include <memory>

namespace forgedcc::render::gather {

/** What the prototype compares. The defaults are the plan's text. */
struct CopyOptions {
  /** Copies in a leaf of the top tree. Above 1 each copy's own box is tested in the leaf. */
  int topLeaf = 1;
  /** Near copies first, or in any order. */
  bool nearFirst = true;
  /** A copy's box is put around the placed boxes of this many nodes of its mesh's tree. 1: of the mesh's box. */
  int tight = 1;
  /** Above 1: this many boxes in the top tree for each copy, on average. The largest are opened first, and stand for
   * a part of the mesh's tree. */
  double opened = 1.0;
  /** 1: the mesh's own box is tested with a few divisions before the ray is got ready for its tree. 2: and getting it
   * ready does without the C library's frexp and ldexp. */
  int quick = 0;
};

/** What rays did, summed over all threads; counted only when built with FORGEDCC_GATHER_COUNTS. */
struct RayCounts {
  /** Nodes are box tests; `met` are the copies of `copies` whose mesh's own box was met too, in the mesh's space. */
  uint64_t rays = 0, topNodes = 0, copies = 0, met = 0, meshNodes = 0, meshTriangles = 0, flatNodes = 0, flatTriangles = 0;
  void add(const RayCounts &o);
};
#ifdef FORGEDCC_GATHER_COUNTS
/** A thread's, which registers itself so that takeCounts() finds it. */
struct ThreadCounts : RayCounts {
  ThreadCounts();
};
extern thread_local ThreadCounts threadCounts;
/** Those of all threads so far, set back to 0. Not while rays are sent. */
RayCounts takeCounts();
#  define FORGEDCC_COUNT(what, n) (threadCounts.what += uint64_t(n))
#else
#  define FORGEDCC_COUNT(what, n) ((void)0)
#endif

/** One mesh's ray tree. */
struct MeshTree {
  using Tree = coredcc::GeometryBvh<coredcc::TriangleSource<float>>;
  uint64_t mesh = 0, version = 0;
  Tree tree;
  /** Of each triangle's plane, unit, in the mesh's space. */
  litestl::util::Vector<float3> normals;
  size_t bytes() const;
};

/** The bytes of a tree over triangles, with the triangles. */
size_t treeBytes(const MeshTree::Tree &tree);

struct PlacedCopy {
  /** From the world less the scene's centre into the mesh's space: three rows of four. */
  double inverse[12];
  int32_t tree = 0;
  /** The index in RenderWorld::objects, and where the materials start in partMaterials, or -1 for the object's own. */
  uint32_t object = 0;
  int32_t firstMaterial = -1;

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

/** The nearest hit so far. Without a copy it is one of the flat tree. */
struct CopyHit {
  int triangle = -1, copy = -1;
  double t = 0.0, u = 0.0, v = 0.0;
  bool back = false;
};

class CopyTrees {
public:
  bool empty() const
  {
    return copies_.size() == 0;
  }
  /** Whether it is of what @p world has now, less @p centre. */
  bool current(const RenderWorld &world, const MeshIndex &meshes, const double3 &centre, const CopyOptions &options) const;
  /** Builds the top tree, and the trees of the meshes that it doesn't have. On an error it is empty. */
  coredcc::Status build(const RenderWorld &world, const MeshIndex &meshes, const double3 &centre, int threads,
                        const CopyOptions &options);
  void clear();

  const PlacedCopy &copy(int i) const
  {
    return copies_[i];
  }
  const MeshTree &meshTree(const PlacedCopy &c) const
  {
    return *trees_[c.tree];
  }
  int copyCount() const
  {
    return int(copies_.size());
  }
  /** The id of the mesh that a tree is of. */
  uint64_t treeMesh(int tree) const
  {
    return trees_[tree]->mesh;
  }
  int treeCount() const
  {
    return int(trees_.size());
  }
  /** Copies left out because their transform is flat. */
  int flatCopies() const
  {
    return flat_;
  }
  /** Seconds of the last build that the meshes' trees took, and the rest. */
  double meshSeconds = 0.0, topSeconds = 0.0;
  size_t topBytes() const;
  size_t meshBytes() const;

  /** Makes @p best nearer if a copy that `accept(copy, back)` takes is hit nearer. A tie goes to the flat tree, then to
   * the lower copy, then to the lower triangle. */
  template <class Accept> void closest(const coredcc::Ray &ray, CopyHit *best, Accept &&accept) const;
  /** Whether the ray hits a copy that `accept(copy)` takes. */
  template <class Accept> bool any(const coredcc::Ray &ray, Accept &&accept) const;
  /** Whether no triangle of a copy that `accept(copy)` takes is in the box, widened by @p slack. True only when that is
   * certain. */
  template <class Accept> bool nothingIn(const Bounds3d &box, double slack, Accept &&accept) const;

private:
  using Top = coredcc::Bvh<float>;
  /** What a box of the top tree stands for: a copy, from a node of its mesh's tree down. */
  struct Entry {
    int32_t copy = 0;
    uint32_t node = 0;
  };
  /** What the trees were made of. */
  struct Source {
    uint32_t object = 0;
    uint64_t placements = 0, version = 0, meshVersion = 0;
    int32_t placementMaterials = -1;
    Mat4d world;
  };
  struct Boxes {
    using Scalar = float;
    litestl::util::Vector<coredcc::Box3f> boxes;
    int size() const
    {
      return int(boxes.size());
    }
    coredcc::Box3f bounds(int i) const
    {
      return boxes[i];
    }
  };

  /** Calls `enter(entry) -> bool` for the boxes that the ray meets before `limit`, which it may lower; false stops. */
  template <class Enter> void meet(const coredcc::bvh::RayQuery &q, double &limit, Enter &&enter) const;

  Top top_;
  /** In the top tree's order of leaves; the boxes only if a leaf can have more than one. */
  litestl::util::Vector<Entry> entries_;
  litestl::util::Vector<coredcc::Box3f> boxes_;
  litestl::util::Vector<PlacedCopy> copies_;
  litestl::util::Vector<std::shared_ptr<const MeshTree>> trees_;
  litestl::util::Vector<Source> sources_;
  double3 centre_{0.0, 0.0, 0.0};
  CopyOptions options_;
  int flat_ = 0;
  bool built_ = false;
};

/** Whether a ray in a mesh's space can meet a node's box before `limit`, in the ray's own distances. It says yes too
 * often, never too seldom: the box is made larger as RayQuery::nodeSlab does. */
inline bool mayMeet(const coredcc::Ray &r, const coredcc::BvhNode<float> &n, double limit)
{
  double enter = r.tMin, leave = limit, reach = 0.0;
  for (int i = 0; i < 3; i++) {
    reach = (std::max)(reach, (std::max)(std::fabs(double(n.min[i]) - r.origin[i]), std::fabs(double(n.max[i]) - r.origin[i])));
  }
  const double pad = 2.0 * reach * coredcc::bvh::kNodeSlack;
  for (int i = 0; i < 3; i++) {
    if (std::fabs(r.dir[i]) < 1e-200) {
      continue;
    }
    const double inv = 1.0 / r.dir[i];
    const double a = (double(n.min[i]) - r.origin[i] - pad) * inv, b = (double(n.max[i]) - r.origin[i] + pad) * inv;
    enter = (std::max)(enter, (std::min)(a, b));
    leave = (std::min)(leave, (std::max)(a, b));
  }
  return enter <= leave + std::fabs(leave) * coredcc::bvh::kNodeSlack;
}

/** The same RayQuery as its constructor makes, to the bit, without frexp and ldexp. Only for measuring: it knows the
 * order of RayQuery's members. The real thing would be a change of a few lines in coredcc. */
inline coredcc::bvh::RayQuery quickQuery(const coredcc::Ray &ray)
{
  using coredcc::bvh::RayQuery;
  struct Same {
    double3 origin, dir;
    double tMin, tMax;
    int kx, ky, kz;
    double shearX, shearY, shearZ;
    int exponent = 0;
    bool regular = true;
    double inv[3];
  };
  static_assert(sizeof(Same) == sizeof(RayQuery) && std::is_trivially_copyable_v<RayQuery>);
  int kz = 0;
  for (int i = 1; i < 3; i++) {
    kz = std::fabs(ray.dir[i]) > std::fabs(ray.dir[kz]) ? i : kz;
  }
  const int stored = int(std::bit_cast<uint64_t>(ray.dir[kz]) >> 52 & 0x7ff);
  if (stored < 523 || stored > 1523) {
    return RayQuery(ray);
  }
  Same q;
  q.exponent = stored - 1022;
  const double up = std::bit_cast<double>(uint64_t(1023 + q.exponent) << 52);
  const double down = std::bit_cast<double>(uint64_t(1023 - q.exponent) << 52);
  const double big = (std::numeric_limits<double>::max)();
  q.origin = ray.origin;
  q.kz = kz;
  q.kx = (kz + 1) % 3;
  q.ky = (q.kx + 1) % 3;
  for (int i = 0; i < 3; i++) {
    q.dir[i] = ray.dir[i] * down;
    q.inv[i] = q.dir[i] != 0.0 ? 1.0 / q.dir[i] : 0.0;
    q.regular = q.regular && q.dir[i] != 0.0 && coredcc::bvh::finite(q.inv[i]);
  }
  q.tMin = (std::max)((std::min)(ray.tMin * up, big), -big);
  q.tMax = (std::max)((std::min)(ray.tMax * up, big), -big);
  q.shearZ = q.inv[kz];
  q.shearX = q.dir[q.kx] / q.dir[kz];
  q.shearY = q.dir[q.ky] / q.dir[kz];
  return std::bit_cast<RayQuery>(q);
}

/** Goes through a tree of triangles from node @p root down, nearest first, as GeometryBvh's own queries do. */
template <class Hit>
inline void walkFrom(const MeshTree::Tree &tree, uint32_t root, const coredcc::bvh::RayQuery &q, double &limit, bool flat, Hit &&hit)
{
  struct Step {
    uint32_t node;
    double key;
  };
  const auto &nodes = tree.bvh().nodes();
  const auto keyOf = [&](uint32_t i) {
    if (flat) {
      FORGEDCC_COUNT(flatNodes, 1);
    }
    else {
      FORGEDCC_COUNT(meshNodes, 1);
    }
    double enter;
    return q.nodeSlab(nodes[int(i)].min, nodes[int(i)].max, limit, enter) ? enter : coredcc::bvh::kSkip;
  };
  Step stack[coredcc::bvh::kStackSize];
  int top = 0;
  stack[top++] = {root, keyOf(root)};
  while (top > 0) {
    const Step s = stack[--top];
    if (s.key == coredcc::bvh::kSkip || s.key > limit) {
      continue;
    }
    if (!flat && s.node == root) {
      FORGEDCC_COUNT(met, 1);
    }
    const auto &n = nodes[int(s.node)];
    if (n.count > 0) {
      if (flat) {
        FORGEDCC_COUNT(flatTriangles, n.count);
      }
      else {
        FORGEDCC_COUNT(meshTriangles, n.count);
      }
      if (!tree.source().rayRange(q, int(n.rightOrFirst), int(n.count), limit, hit)) {
        return;
      }
      continue;
    }
    const Step l{s.node + 1, keyOf(s.node + 1)}, r{n.rightOrFirst, keyOf(n.rightOrFirst)};
    const bool leftFirst = l.key <= r.key;
    stack[top++] = leftFirst ? r : l;
    stack[top++] = leftFirst ? l : r;
  }
}

template <class Enter> inline void CopyTrees::meet(const coredcc::bvh::RayQuery &q, double &limit, Enter &&enter) const
{
  const auto leaf = [&](int first, int count) {
    for (int i = first; i < first + count; i++) {
      double at;
      if (count > 1 && !q.nodeSlab(boxes_[i].min, boxes_[i].max, limit, at)) {
        continue;
      }
      FORGEDCC_COUNT(copies, 1);
      if (!enter(entries_[i])) {
        return false;
      }
    }
    return true;
  };
  const auto key = [&](const coredcc::BvhNode<float> &n) {
    FORGEDCC_COUNT(topNodes, 1);
    double at;
    return q.nodeSlab(n.min, n.max, limit, at) ? at : coredcc::bvh::kSkip;
  };
  if (options_.nearFirst) {
    top_.traverseOrdered(key, [&] { return limit; }, leaf);
  }
  else {
    top_.traverse([&](const coredcc::BvhNode<float> &n) { return key(n) != coredcc::bvh::kSkip; }, leaf);
  }
}

template <class Accept> inline void CopyTrees::closest(const coredcc::Ray &ray, CopyHit *best, Accept &&accept) const
{
  if (!ray.valid()) {
    return;
  }
  coredcc::Ray mine = ray;
  if (best->triangle >= 0) {
    mine.tMax = best->t;
  }
  const coredcc::bvh::RayQuery q(mine);
  /* The query's distances are the ray's times a power of two. */
  const double unit = 1.0 / q.toRayT(1.0);
  double limit = q.tMax;
  meet(q, limit, [&](const Entry &e) {
    const PlacedCopy &c = copies_[e.copy];
    coredcc::Ray inMesh;
    inMesh.origin = c.point(ray.origin);
    inMesh.dir = c.direction(ray.dir);
    inMesh.tMin = ray.tMin;
    inMesh.tMax = best->triangle >= 0 ? best->t : ray.tMax;
    const auto &tree = trees_[c.tree]->tree;
    if (!inMesh.valid()) {
      return true;
    }
    if (options_.quick > 0 && !mayMeet(inMesh, tree.bvh().nodes()[int(e.node)], inMesh.tMax)) {
      return true;
    }
    const coredcc::bvh::RayQuery local = options_.quick > 1 ? quickQuery(inMesh) : coredcc::bvh::RayQuery(inMesh);
    double near = local.tMax;
    walkFrom(tree, e.node, local, near, false, [&](int i, const coredcc::bvh::PrimHit &h) {
      const int triangle = tree.bvh().order()[i];
      const double t = local.toRayT(h.t);
      const bool nearer = best->triangle < 0 || t < best->t ||
                          (t == best->t && best->copy >= 0 &&
                           (e.copy < best->copy || (e.copy == best->copy && triangle < best->triangle)));
      if (nearer && accept(e.copy, h.backFacing)) {
        *best = {triangle, e.copy, t, h.u, h.v, h.backFacing};
        near = h.t;
        limit = t * unit;
      }
      return true;
    });
    return true;
  });
}

template <class Accept> inline bool CopyTrees::any(const coredcc::Ray &ray, Accept &&accept) const
{
  if (!ray.valid()) {
    return false;
  }
  const coredcc::bvh::RayQuery q(ray);
  double limit = q.tMax;
  bool found = false;
  meet(q, limit, [&](const Entry &e) {
    if (!accept(e.copy)) {
      return true;
    }
    const PlacedCopy &c = copies_[e.copy];
    coredcc::Ray inMesh = ray;
    inMesh.origin = c.point(ray.origin);
    inMesh.dir = c.direction(ray.dir);
    if (!inMesh.valid()) {
      return true;
    }
    if (options_.quick > 0 && !mayMeet(inMesh, trees_[c.tree]->tree.bvh().nodes()[int(e.node)], inMesh.tMax)) {
      return true;
    }
    const coredcc::bvh::RayQuery local = options_.quick > 1 ? quickQuery(inMesh) : coredcc::bvh::RayQuery(inMesh);
    double near = local.tMax;
    walkFrom(trees_[c.tree]->tree, e.node, local, near, false, [&](int, const coredcc::bvh::PrimHit &) {
      found = true;
      return false;
    });
    return !found;
  });
  return found;
}

template <class Accept> inline bool CopyTrees::nothingIn(const Bounds3d &box, double slack, Accept &&accept) const
{
  using coredcc::BvhNode;
  coredcc::Box3d wide;
  for (int k = 0; k < 3; k++) {
    wide.min[k] = box.min[k] - slack;
    wide.max[k] = box.max[k] + slack;
  }
  const auto apart = [](const coredcc::Box3d &b, const float *min, const float *max) {
    return double(min[0]) > b.max[0] || double(max[0]) < b.min[0] || double(min[1]) > b.max[1] ||
           double(max[1]) < b.min[1] || double(min[2]) > b.max[2] || double(max[2]) < b.min[2];
  };
  const double3 middle = (box.min + box.max) * 0.5;
  const double3 half = (box.max - box.min) * 0.5 + double3(slack, slack, slack);
  bool found = false;
  top_.traverse([&](const BvhNode<float> &n) { return !apart(wide, n.min, n.max); }, [&](int first, int count) {
    for (int i = first; i < first + count && !found; i++) {
      const Entry &e = entries_[i];
      if ((count > 1 && apart(wide, boxes_[i].min, boxes_[i].max)) || !accept(e.copy)) {
        continue;
      }
      /* The box in the mesh's space is a slanted one: `local` is around it, and a plane is tested against itself. */
      const PlacedCopy &c = copies_[e.copy];
      const double3 at = c.point(middle);
      double3 sides[3];
      coredcc::Box3d local;
      double3 reach(0.0, 0.0, 0.0);
      for (int k = 0; k < 3; k++) {
        double3 axis(0.0, 0.0, 0.0);
        axis[k] = half[k];
        sides[k] = c.direction(axis);
        for (int r = 0; r < 3; r++) {
          reach[r] += std::fabs(sides[k][r]);
        }
      }
      for (int r = 0; r < 3; r++) {
        const double pad = 1e-12 * (std::fabs(at[r]) + reach[r]);
        local.min[r] = at[r] - reach[r] - pad;
        local.max[r] = at[r] + reach[r] + pad;
      }
      const MeshTree &m = *trees_[c.tree];
      const auto &source = m.tree.source();
      const auto &order = m.tree.bvh().order();
      m.tree.bvh().traverse([&](const BvhNode<float> &n) { return !apart(local, n.min, n.max); }, [&](int from, int size) {
        for (int j = from; j < from + size && !found; j++) {
          const coredcc::Box3f b = source.bounds(j);
          if (apart(local, b.min, b.max)) {
            continue;
          }
          const float3 &f = m.normals[order[j]];
          const double3 n(f[0], f[1], f[2]), away = at - source.corner(j, 0);
          double most = 0.0;
          for (int k = 0; k < 3; k++) {
            most += std::fabs(n.dot(sides[k])) + 2e-7 * (std::fabs(away[k]) + reach[k]);
          }
          found = std::fabs(n.dot(away)) <= most;
        }
        return !found;
      });
    }
    return !found;
  });
  return !found;
}

} // namespace forgedcc::render::gather
