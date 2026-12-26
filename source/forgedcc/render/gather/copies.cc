#include "forgedcc/render/gather/copies.h"

#include "forgedcc/render/gather/chunks.h"
#include "forgedcc/render/gather/sampling.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace forgedcc::render::gather {

using coredcc::Box3d;
using coredcc::Box3f;
using coredcc::BvhNode;
using coredcc::Ray;
using coredcc::RayHit;
using coredcc::Status;
using litestl::util::Map;
using litestl::util::Vector;

namespace {

/* A copy's box is put around the placed boxes of this many nodes of its mesh's tree: tighter than the mesh's box when
 * the copy is turned. It saved 3 to 13% of the time to gather in forests. */
constexpr int kNodesInBox = 32;
/* Trees of smaller meshes are built side by side, each on one thread, and those of larger ones one by one. */
constexpr uint32_t kLargeMesh = 50000;

std::shared_ptr<const MeshTree> treeOf(const RenderMesh &mesh, bool parallel, Status *status)
{
  auto m = std::make_shared<MeshTree>();
  m->mesh = mesh.id;
  m->version = mesh.version;
  const uint32_t count = mesh.triangleCount();
  coredcc::TriangleSource<float> triangles;
  triangles.ensureCapacity(int(count));
  m->normals.ensure_capacity(count);
  for (uint32_t t = 0; t < count; t++) {
    double3 p[3];
    for (int k = 0; k < 3; k++) {
      p[k] = wide(mesh.position(mesh.indices[int(t) * 3 + k]));
    }
    triangles.append(p[0], p[1], p[2]);
    m->normals.append(planeNormal(p));
  }
  coredcc::BvhOptions options;
  options.parallel = parallel;
  *status = m->tree.build(std::move(triangles), options);
  return m;
}

Box3d boxOf(const BvhNode<float> &n)
{
  Box3d b;
  for (int k = 0; k < 3; k++) {
    b.min[k] = double(n.min[k]);
    b.max[k] = double(n.max[k]);
  }
  return b;
}

double areaOf(const Box3d &b)
{
  const double x = b.max[0] - b.min[0], y = b.max[1] - b.min[1], z = b.max[2] - b.min[2];
  return x * y + y * z + z * x;
}

/* The boxes of up to @p count nodes that cover the whole tree: the largest is divided first. */
Vector<Box3d> boxesOver(const RayTree::Tree &tree, int count)
{
  const auto &nodes = tree.bvh().nodes();
  Vector<Box3d> boxes;
  Vector<uint32_t> of;
  if (nodes.size() == 0) {
    return boxes;
  }
  of.append(0);
  boxes.append(boxOf(nodes[0]));
  while (int(of.size()) < count) {
    int largest = -1;
    for (int i = 0; i < int(of.size()); i++) {
      if (nodes[int(of[i])].count == 0 && (largest < 0 || areaOf(boxes[i]) > areaOf(boxes[largest]))) {
        largest = i;
      }
    }
    if (largest < 0) {
      break;
    }
    const uint32_t left = of[largest] + 1, right = nodes[int(of[largest])].rightOrFirst;
    of[largest] = left;
    boxes[largest] = boxOf(nodes[int(left)]);
    of.append(right);
    boxes.append(boxOf(nodes[int(right)]));
  }
  return boxes;
}

Box3f placedBox(const Vector<Box3d> &boxes, const Mat4d &place)
{
  Box3d all;
  for (const Box3d &b : boxes) {
    all.include(coredcc::transformBox(b, place.m));
  }
  Box3f r;
  for (int k = 0; k < 3; k++) {
    r.min[k] = coredcc::bvh::roundDown<float>(all.min[k]);
    r.max[k] = coredcc::bvh::roundUp<float>(all.max[k]);
  }
  return r;
}

/* The boxes of the tree on top. */
struct Boxes {
  using Scalar = float;
  Vector<Box3f> boxes;
  int size() const
  {
    return int(boxes.size());
  }
  Box3f bounds(int i) const
  {
    return boxes[i];
  }
};

/* Trees by their mesh and its version, of which there can be two of one mesh. */
class TreesByMesh {
public:
  explicit TreesByMesh(MeshTrees &&trees) : trees_(std::move(trees))
  {
    std::sort(trees_.data(), trees_.data() + trees_.size(),
              [](const auto &a, const auto &b) { return less(*a, b->mesh, b->version); });
  }
  /* Null if it isn't there. */
  std::shared_ptr<const MeshTree> find(const RenderMesh &mesh) const
  {
    const std::shared_ptr<const MeshTree> *end = trees_.data() + trees_.size();
    const auto *at = std::lower_bound(trees_.data(), end, mesh, [](const auto &a, const RenderMesh &m) {
      return less(*a, m.id, m.version);
    });
    return at != end && (*at)->mesh == mesh.id && (*at)->version == mesh.version ? *at : nullptr;
  }

private:
  static bool less(const MeshTree &a, uint64_t mesh, uint64_t version)
  {
    return a.mesh != mesh ? a.mesh < mesh : a.version < version;
  }
  MeshTrees trees_;
};

bool apart(const Box3d &b, const float *min, const float *max)
{
  return double(min[0]) > b.max[0] || double(max[0]) < b.min[0] || double(min[1]) > b.max[1] ||
         double(max[1]) < b.min[1] || double(min[2]) > b.max[2] || double(max[2]) < b.min[2];
}

} // namespace

void CopyTrees::clear()
{
  *this = CopyTrees();
}

bool CopyTrees::current(const RenderWorld &world, const MeshIndex &meshes, const double3 &centre) const
{
  if (!built_ || memcmp(&centre, &centre_, sizeof(centre)) != 0) {
    return false;
  }
  int row = 0;
  for (const RenderObject &o : world.objects) {
    if (!hasGatheredCopies(o)) {
      continue;
    }
    if (row == int(sources_.size())) {
      return false;
    }
    const Source &s = sources_[row++];
    const RenderPlacements &p = *meshes.placements(o.placements);
    if (s.placements != p.id || s.version != p.version || s.meshVersion != p.meshVersion ||
        memcmp(s.world.m, o.world.m, sizeof(s.world.m)) != 0)
    {
      return false;
    }
  }
  if (row != int(sources_.size())) {
    return false;
  }
  for (const auto &t : trees_) {
    const RenderMesh *mesh = meshes.find(t->mesh);
    if (mesh == nullptr || mesh->version != t->version) {
      return false;
    }
  }
  return true;
}

Status CopyTrees::build(const RenderWorld &world, const MeshIndex &meshes, const double3 &centre, int threads,
                        MeshTrees had)
{
  clear();
  centre_ = centre;
  /* Which meshes, and which of them need a tree. */
  Map<uint64_t, int> treeOfMesh;
  Vector<const RenderMesh *> used;
  size_t count = 0;
  for (const RenderObject &o : world.objects) {
    if (!hasGatheredCopies(o)) {
      continue;
    }
    const RenderPlacements &p = *meshes.placements(o.placements);
    sources_.append({p.id, p.version, p.meshVersion, o.world});
    count += p.copyCount();
    forEachPlaced(meshes, o, [&](const Placed &placed) {
      if (placed.clump != nullptr && !treeOfMesh.contains(placed.mesh->id)) {
        treeOfMesh.insert(placed.mesh->id, int(used.size()));
        used.append(placed.mesh);
      }
    });
  }
  Vector<int> small, large;
  {
    const TreesByMesh old(std::move(had));
    for (int i = 0; i < int(used.size()); i++) {
      trees_.append(old.find(*used[i]));
      if (trees_[i] == nullptr) {
        (used[i]->triangleCount() < kLargeMesh ? small : large).append(i);
      }
    }
    /* The trees that nothing uses any more go here, before new ones are made. */
  }
  litestl::task::ScopedBandCount bands(threads);
  Vector<Status> failed;
  failed.resize(used.size());
  inChunks(int(small.size()), 1, threads,
           [&](int i, int) { trees_[small[i]] = treeOf(*used[small[i]], false, &failed[small[i]]); });
  for (const int i : large) {
    trees_[i] = treeOf(*used[i], threads > 1, &failed[i]);
  }
  for (const Status &s : failed) {
    if (!s.ok()) {
      clear();
      return s;
    }
  }

  Vector<Mat4d> places;
  copies_.ensure_capacity(count);
  places.ensure_capacity(count);
  int row = 0;
  for (const RenderObject &o : world.objects) {
    if (!hasGatheredCopies(o)) {
      continue;
    }
    forEachPlaced(meshes, o, [&](const Placed &placed) {
      if (placed.clump == nullptr || placed.mesh->triangleCount() == 0) {
        return;
      }
      PlacedCopy copy;
      copy.tree = *treeOfMesh.lookup_ptr(placed.mesh->id);
      copy.row = row;
      copy.firstMaterial = int32_t(placed.group->firstMaterial);
      const uint32_t flat = forEachCopy(placed, centre, [&](const Mat4d &place) {
        Mat4d inverse;
        if (!place.inverted(&inverse)) {
          flat_++;
          return;
        }
        for (int k = 0; k < 12; k++) {
          copy.inverse[k] = inverse.at(k / 4, k % 4);
        }
        copies_.append(copy);
        places.append(place);
      });
      flat_ += flat;
    });
    row++;
  }
  Vector<Vector<Box3d>> over;
  for (const auto &t : trees_) {
    over.append(boxesOver(t->tree, kNodesInBox));
  }
  Boxes boxes;
  boxes.boxes.resize(copies_.size());
  inChunks(int(copies_.size()), 256, threads, [&](int first, int last) {
    for (int i = first; i < last; i++) {
      boxes.boxes[i] = placedBox(over[copies_[i].tree], places[i]);
    }
  });
  coredcc::BvhOptions options;
  options.leafSize = 1;
  options.parallel = threads > 1;
  const Status s = top_.build(boxes, options);
  if (!s.ok()) {
    clear();
    return s;
  }
  built_ = true;
  return s;
}

void CopyTrees::closest(const Ray &ray, const uint8_t *meets, bool fronts, SurfaceHit *best) const
{
  if (!ray.valid()) {
    return;
  }
  Ray mine = ray;
  mine.tMax = best->triangle >= 0 ? best->t : ray.tMax;
  const coredcc::bvh::RayQuery q(mine);
  /* The query's distances are the ray's times a power of two. */
  const double unit = 1.0 / q.toRayT(1.0);
  double limit = q.tMax;
  const auto key = [&](const BvhNode<float> &n) {
    double enter;
    return q.nodeSlab(n.min, n.max, limit, enter) ? enter : coredcc::bvh::kSkip;
  };
  top_.traverseOrdered(key, [&] { return limit; }, [&](int first, int count) {
    for (int i = first; i < first + count; i++) {
      const int number = top_.order()[i];
      const PlacedCopy &c = copies_[number];
      if (meets != nullptr && meets[c.row] == 0) {
        continue;
      }
      Ray inMesh = mine;
      inMesh.origin = c.point(ray.origin);
      inMesh.dir = c.direction(ray.dir);
      const RayTree::Tree &tree = trees_[c.tree]->tree;
      const RayHit h = fronts ? tree.rayClosest(inMesh, [](const RayHit &x) { return !x.backFacing; }) :
                                tree.rayClosest(inMesh);
      /* A hit as far away as the best one: that of the RayTree stays, and so does a lower copy's. */
      if (h.primitive < 0 || (best->triangle >= 0 && h.t == best->t && best->copy < number)) {
        continue;
      }
      *best = {{h.primitive, number}, h.t, h.u, h.v, h.backFacing};
      mine.tMax = h.t;
      limit = h.t * unit;
    }
    return true;
  });
}

bool CopyTrees::any(const Ray &ray, const uint8_t *meets) const
{
  if (!ray.valid()) {
    return false;
  }
  const coredcc::bvh::RayQuery q(ray);
  bool found = false;
  const auto key = [&](const BvhNode<float> &n) {
    double enter;
    return q.nodeSlab(n.min, n.max, q.tMax, enter) ? enter : coredcc::bvh::kSkip;
  };
  top_.traverseOrdered(key, [&] { return q.tMax; }, [&](int first, int count) {
    for (int i = first; i < first + count && !found; i++) {
      const PlacedCopy &c = copies_[top_.order()[i]];
      if (meets != nullptr && meets[c.row] == 0) {
        continue;
      }
      Ray inMesh = ray;
      inMesh.origin = c.point(ray.origin);
      inMesh.dir = c.direction(ray.dir);
      found = trees_[c.tree]->tree.rayAny(inMesh);
    }
    return !found;
  });
  return found;
}

/* Whether a triangle of the copy may be in the box around @p middle that reaches @p half to each side. In the mesh's
 * space that box is a slanted one: `around` is a box around it, and a triangle's plane is tested against itself. */
bool CopyTrees::touches(const PlacedCopy &c, const double3 &middle, const double3 &half) const
{
  const double3 at = c.point(middle);
  double3 sides[3];
  double3 reach(0.0, 0.0, 0.0);
  for (int k = 0; k < 3; k++) {
    double3 axis(0.0, 0.0, 0.0);
    axis[k] = half[k];
    sides[k] = c.direction(axis);
    for (int r = 0; r < 3; r++) {
      reach[r] += std::fabs(sides[k][r]);
    }
  }
  Box3d around;
  for (int r = 0; r < 3; r++) {
    const double pad = 1e-12 * (std::fabs(at[r]) + reach[r]);
    around.min[r] = at[r] - reach[r] - pad;
    around.max[r] = at[r] + reach[r] + pad;
  }
  const MeshTree &m = *trees_[c.tree];
  const auto &source = m.tree.source();
  const auto &order = m.tree.bvh().order();
  bool found = false;
  m.tree.bvh().traverse([&](const BvhNode<float> &n) { return !apart(around, n.min, n.max); },
                        [&](int first, int count) {
                          for (int i = first; i < first + count && !found; i++) {
                            const Box3f b = source.bounds(i);
                            if (apart(around, b.min, b.max)) {
                              continue;
                            }
                            const double3 n = wide(m.normals[order[i]]), away = at - source.corner(i, 0);
                            double most = 0.0;
                            for (int k = 0; k < 3; k++) {
                              most += std::fabs(n.dot(sides[k])) + 2e-7 * (std::fabs(away[k]) + reach[k]);
                            }
                            found = std::fabs(n.dot(away)) <= most;
                          }
                          return !found;
                        });
  return found;
}

bool CopyTrees::nothingIn(const Bounds3d &box, double slack, const uint8_t *meets) const
{
  Box3d wider;
  for (int k = 0; k < 3; k++) {
    wider.min[k] = box.min[k] - slack;
    wider.max[k] = box.max[k] + slack;
  }
  const double3 middle = (box.min + box.max) * 0.5;
  const double3 half = (box.max - box.min) * 0.5 + double3(slack, slack, slack);
  bool found = false;
  top_.traverse([&](const BvhNode<float> &n) { return !apart(wider, n.min, n.max); }, [&](int first, int count) {
    for (int i = first; i < first + count && !found; i++) {
      const PlacedCopy &c = copies_[top_.order()[i]];
      found = (meets == nullptr || meets[c.row] != 0) && touches(c, middle, half);
    }
    return !found;
  });
  return !found;
}

} // namespace forgedcc::render::gather
