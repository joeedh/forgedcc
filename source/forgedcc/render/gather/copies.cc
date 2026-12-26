#include "forgedcc/render/gather/copies.h"

#include "forgedcc/render/gather/chunks.h"
#include "forgedcc/render/gather/sampling.h"
#include "forgedcc/render/placements.h"
#include "forgedcc/render/view.h"

#include <algorithm>
#include <chrono>
#include <cstring>
#include <mutex>
#include <vector>

namespace forgedcc::render::gather {

using coredcc::Box3d;
using coredcc::Box3f;
using coredcc::Status;
using litestl::util::Map;
using litestl::util::Vector;

void RayCounts::add(const RayCounts &o)
{
  rays += o.rays;
  topNodes += o.topNodes;
  copies += o.copies;
  met += o.met;
  meshNodes += o.meshNodes;
  meshTriangles += o.meshTriangles;
  flatNodes += o.flatNodes;
  flatTriangles += o.flatTriangles;
}

#ifdef FORGEDCC_GATHER_COUNTS
namespace {
std::mutex countsLock;
std::vector<RayCounts *> countsOfThreads;
} // namespace
ThreadCounts::ThreadCounts()
{
  const std::lock_guard<std::mutex> hold(countsLock);
  countsOfThreads.push_back(this);
}
thread_local ThreadCounts threadCounts;
RayCounts takeCounts()
{
  const std::lock_guard<std::mutex> hold(countsLock);
  RayCounts all;
  for (RayCounts *c : countsOfThreads) {
    all.add(*c);
    *c = RayCounts();
  }
  return all;
}
#endif

namespace {

double secondsSince(const std::chrono::steady_clock::time_point &start)
{
  return std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
}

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
    const double3 n = (p[1] - p[0]).cross(p[2] - p[0]);
    const double twice = n.length();
    m->normals.append(twice > 0.0 ? narrow(n * (1.0 / twice)) : float3(0.0f, 0.0f, 1.0f));
  }
  coredcc::BvhOptions options;
  options.parallel = parallel;
  *status = m->tree.build(std::move(triangles), options);
  return m;
}

double areaOf(const Box3d &b)
{
  const double x = b.max[0] - b.min[0], y = b.max[1] - b.min[1], z = b.max[2] - b.min[2];
  return x * y + y * z + z * x;
}

Box3d boxOfNode(const MeshTree &m, uint32_t node)
{
  const auto &n = m.tree.bvh().nodes()[int(node)];
  Box3d b;
  for (int k = 0; k < 3; k++) {
    b.min[k] = double(n.min[k]);
    b.max[k] = double(n.max[k]);
  }
  return b;
}

/* Up to @p count nodes that cover all below @p root: the largest is divided first. */
Vector<uint32_t> cutOf(const MeshTree &m, uint32_t root, int count)
{
  Vector<uint32_t> nodes;
  nodes.append(root);
  while (int(nodes.size()) < count) {
    int largest = -1;
    double area = -1.0;
    for (int i = 0; i < int(nodes.size()); i++) {
      const double a = areaOf(boxOfNode(m, nodes[i]));
      if (m.tree.bvh().nodes()[int(nodes[i])].count == 0 && a > area) {
        largest = i;
        area = a;
      }
    }
    if (largest < 0) {
      break;
    }
    const uint32_t node = nodes[largest];
    nodes[largest] = node + 1;
    nodes.append(m.tree.bvh().nodes()[int(node)].rightOrFirst);
  }
  return nodes;
}

Box3f outward(const Box3d &b)
{
  Box3f r;
  for (int k = 0; k < 3; k++) {
    r.min[k] = coredcc::bvh::roundDown<float>(b.min[k]);
    r.max[k] = coredcc::bvh::roundUp<float>(b.max[k]);
  }
  return r;
}

Box3d placedBox(const MeshTree &m, const Vector<uint32_t> &nodes, const Mat4d &place)
{
  Box3d all;
  for (const uint32_t n : nodes) {
    all.include(coredcc::transformBox(boxOfNode(m, n), place.m));
  }
  return all;
}

} // namespace

size_t treeBytes(const MeshTree::Tree &tree)
{
  /* A node and the size that it was built with; the order; nine floats for a triangle. */
  return size_t(tree.bvh().nodes().size()) * (sizeof(coredcc::BvhNode<float>) + sizeof(double)) +
         size_t(tree.bvh().order().size()) * (sizeof(int) + 9 * sizeof(float));
}

size_t MeshTree::bytes() const
{
  return sizeof(MeshTree) + treeBytes(tree) + normals.size() * sizeof(float3);
}

size_t CopyTrees::meshBytes() const
{
  size_t sum = 0;
  for (const auto &t : trees_) {
    sum += t->bytes();
  }
  return sum;
}

size_t CopyTrees::topBytes() const
{
  return size_t(top_.nodes().size()) * (sizeof(coredcc::BvhNode<float>) + sizeof(double)) + top_.order().size() * sizeof(int) +
         entries_.size() * sizeof(Entry) + boxes_.size() * sizeof(Box3f) + copies_.size() * sizeof(PlacedCopy);
}

void CopyTrees::clear()
{
  *this = CopyTrees();
}

bool CopyTrees::current(const RenderWorld &world, const MeshIndex &meshes, const double3 &centre,
                        const CopyOptions &options) const
{
  if (!built_ || memcmp(&centre, &centre_, sizeof(centre)) != 0 || options.topLeaf != options_.topLeaf ||
      options.nearFirst != options_.nearFirst || options.tight != options_.tight || options.opened != options_.opened ||
      options.quick != options_.quick)
  {
    return false;
  }
  int at = 0;
  for (int i = 0; i < int(world.objects.size()); i++) {
    const RenderObject &o = world.objects[i];
    if (!o.visible || o.placements == 0) {
      continue;
    }
    if (at == int(sources_.size())) {
      return false;
    }
    const Source &s = sources_[at++];
    const RenderPlacements &p = *meshes.placements(o.placements);
    if (s.object != uint32_t(i) || s.placements != p.id || s.version != p.version || s.meshVersion != p.meshVersion ||
        s.placementMaterials != o.placementMaterials || memcmp(s.world.m, o.world.m, sizeof(s.world.m)) != 0)
    {
      return false;
    }
  }
  if (at != int(sources_.size())) {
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
                        const CopyOptions &options)
{
  const auto start = std::chrono::steady_clock::now();
  Vector<std::shared_ptr<const MeshTree>> had = std::move(trees_);
  clear();
  options_ = options;
  centre_ = centre;
  Map<uint64_t, int> hadAt, rowOf;
  for (int i = 0; i < int(had.size()); i++) {
    hadAt.insert(had[i]->mesh, i);
  }
  /* Which meshes, and which of them need a tree. */
  Vector<const RenderMesh *> used;
  Vector<int> small, large;
  size_t count = 0;
  for (int i = 0; i < int(world.objects.size()); i++) {
    const RenderObject &o = world.objects[i];
    if (!o.visible || o.placements == 0) {
      continue;
    }
    const RenderPlacements &p = *meshes.placements(o.placements);
    sources_.append({uint32_t(i), p.id, p.version, p.meshVersion, o.placementMaterials, o.world});
    count += p.copyCount();
    for (const RenderPlacements::Group &g : p.groups) {
      if (rowOf.lookup_ptr(g.mesh) != nullptr) {
        continue;
      }
      const RenderMesh *mesh = meshes.find(g.mesh);
      const int row = int(used.size());
      rowOf.insert(g.mesh, row);
      used.append(mesh);
      const int *old = hadAt.lookup_ptr(g.mesh);
      const bool keep = old != nullptr && had[*old]->version == mesh->version;
      trees_.append(keep ? had[*old] : nullptr);
      if (!keep) {
        (mesh->triangleCount() < 50000 ? small : large).append(row);
      }
    }
  }
  if (count == 0) {
    built_ = true;
    return Status();
  }
  litestl::task::ScopedBandCount bands(threads);
  Vector<Status> failed;
  failed.resize(used.size());
  inChunks(int(small.size()), 1, threads,
           [&](int i, int) { trees_[small[i]] = treeOf(*used[small[i]], false, &failed[small[i]]); });
  for (const int row : large) {
    trees_[row] = treeOf(*used[row], threads > 1, &failed[row]);
  }
  for (const Status &s : failed) {
    if (!s.ok()) {
      clear();
      return s;
    }
  }
  const double meshTime = secondsSince(start);
  const auto topStart = std::chrono::steady_clock::now();

  Vector<Vector<uint32_t>> cuts;
  cuts.resize(trees_.size());
  for (int i = 0; i < int(trees_.size()); i++) {
    cuts[i] = cutOf(*trees_[i], 0, options.tight);
  }
  Vector<Mat4d> places;
  copies_.ensure_capacity(count);
  places.ensure_capacity(count);
  for (const Source &s : sources_) {
    const RenderPlacements &p = *meshes.placements(s.placements);
    for (const RenderPlacements::Clump &c : p.clumps) {
      const RenderPlacements::Group &g = p.groups[int(c.group)];
      const Mat4d clump = relativeTo(s.world * Mat4d::translation(c.centre), centre);
      PlacedCopy copy;
      copy.tree = *rowOf.lookup_ptr(g.mesh);
      copy.object = s.object;
      copy.firstMaterial = s.placementMaterials < 0 ? -1 : s.placementMaterials + int32_t(g.firstMaterial);
      if (trees_[copy.tree]->tree.bvh().nodes().size() == 0) {
        continue;
      }
      for (uint32_t i = c.first; i < c.first + c.count; i++) {
        const Mat4d place = clump * copyMatrix(&p.rows[int(i * 12)]);
        Mat4d inverse;
        if (!place.inverted(&inverse)) {
          flat_++;
          continue;
        }
        for (int k = 0; k < 12; k++) {
          copy.inverse[k] = inverse.at(k / 4, k % 4);
        }
        copies_.append(copy);
        places.append(place);
      }
    }
  }
  const int copies = int(copies_.size());
  Vector<Entry> entries;
  Boxes boxes;
  entries.resize(size_t(copies));
  boxes.boxes.resize(size_t(copies));
  Vector<double> areas;
  areas.resize(size_t(copies));
  inChunks(copies, 256, threads, [&](int first, int last) {
    for (int i = first; i < last; i++) {
      const Box3d b = placedBox(*trees_[copies_[i].tree], cuts[copies_[i].tree], places[i]);
      entries[i] = {i, 0};
      boxes.boxes[i] = outward(b);
      areas[i] = areaOf(b);
    }
  });
  if (options.opened > 1.0) {
    /* The largest box is replaced by those of its node's two children, until there are enough. */
    struct Open {
      double area;
      int entry;
      bool operator<(const Open &o) const
      {
        return area != o.area ? area < o.area : entry > o.entry;
      }
    };
    std::vector<Open> heap;
    for (int i = 0; i < copies; i++) {
      heap.push_back({areas[i], i});
    }
    std::make_heap(heap.begin(), heap.end());
    const size_t enough = size_t(double(copies) * options.opened);
    const int fit = (std::max)(1, options.tight / 4);
    while (entries.size() < enough && !heap.empty()) {
      std::pop_heap(heap.begin(), heap.end());
      const int at = heap.back().entry;
      heap.pop_back();
      const Entry e = entries[at];
      const MeshTree &m = *trees_[copies_[e.copy].tree];
      const auto &n = m.tree.bvh().nodes()[int(e.node)];
      if (n.count > 0) {
        continue;
      }
      const uint32_t children[2] = {e.node + 1, n.rightOrFirst};
      for (int k = 0; k < 2; k++) {
        const Box3d b = placedBox(m, cutOf(m, children[k], fit), places[e.copy]);
        const int to = k == 0 ? at : int(entries.size());
        if (k == 0) {
          entries[at] = {e.copy, children[k]};
          boxes.boxes[at] = outward(b);
        }
        else {
          entries.append({e.copy, children[k]});
          boxes.boxes.append(outward(b));
        }
        heap.push_back({areaOf(b), to});
        std::push_heap(heap.begin(), heap.end());
      }
    }
  }
  coredcc::BvhOptions top;
  top.leafSize = options.topLeaf;
  top.parallel = threads > 1;
  const Status s = top_.build(boxes, top);
  if (!s.ok()) {
    clear();
    return s;
  }
  for (const int i : top_.order()) {
    entries_.append(entries[i]);
    if (options.topLeaf > 1) {
      boxes_.append(boxes.boxes[i]);
    }
  }
  meshSeconds = meshTime;
  topSeconds = secondsSince(topStart);
  built_ = true;
  return s;
}

} // namespace forgedcc::render::gather
