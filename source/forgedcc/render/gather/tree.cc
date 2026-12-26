#include "forgedcc/render/gather/tree.h"

#include "forgedcc/render/gather/copies.h"
#include "forgedcc/render/gather/sampling.h"
#include "forgedcc/render/view.h"

#include "litestl/util/task.h"

#include <cstring>

namespace forgedcc::render::gather {

using coredcc::Status;

PlacedMesh::PlacedMesh(const RenderObject &object, const RenderMesh &mesh, const double3 &centre)
    : mesh_(mesh), place_(relativeTo(object.world, centre)), mirrored_(mirrors(object.world))
{
}

void PlacedMesh::corners(uint32_t triangle, double3 out[3]) const
{
  for (int k = 0; k < 3; k++) {
    const int corner = mirrored_ && k > 0 ? 3 - k : k;
    out[k] = place_.point(wide(mesh_.position(mesh_.indices[int(triangle * 3) + corner])));
  }
}

namespace {

void centreOf(const RenderWorld &world, double3 *centre, double *offset)
{
  const Bounds3d b = pressure.centre & 4 ? world.sceneBounds() : world.bounds();
  *centre = double3(0.0, 0.0, 0.0);
  *offset = 0.0;
  if (b.empty()) {
    return;
  }
  *centre = (b.min + b.max) * 0.5;
  const double size = (b.max - b.min).length();
  /* Hits are kept as floats, right to 6e-8 of the scene's size. */
  *offset = size * 5e-7;
  const int way = pressure.centre & 3;
  if (way != 0 && size > 0.0 && (hasCopies(world) || (pressure.centre & 8) != 0)) {
    const double power = std::exp2(std::ceil(std::log2(size))), grid = power / 16.0;
    for (int k = 0; k < 3; k++) {
      (*centre)[k] = std::round((*centre)[k] / grid) * grid;
    }
    *offset = (way == 1 ? power : size) * 5e-7;
  }
}

} // namespace

bool RayTree::centred(const RenderWorld &world) const
{
  double3 centre;
  double offset;
  centreOf(world, &centre, &offset);
  return built_ && memcmp(&centre, &centre_, sizeof(centre)) == 0 && (offset == 0.0 || offset_ == offset);
}

size_t RayTree::bytes() const
{
  return treeBytes(tree_) + parts_.size() * sizeof(Part) + rows_.size() * sizeof(uint32_t) + normals_.size() * sizeof(float3);
}

bool RayTree::current(const RenderWorld &world, const MeshIndex &meshes) const
{
  if (!built_) {
    return false;
  }
  int row = 0;
  for (const RenderObject &o : world.objects) {
    if (!gathered(o)) {
      continue;
    }
    if (row == int(parts_.size())) {
      return false;
    }
    const Part &p = parts_[row++];
    if (p.mesh != o.mesh || p.version != meshes.find(o.mesh)->version ||
        memcmp(p.world.m, o.world.m, sizeof(p.world.m)) != 0)
    {
      return false;
    }
  }
  return row == int(parts_.size()) && (pressure.centre == 0 || centred(world));
}

void RayTree::clear()
{
  *this = RayTree();
}

Status RayTree::build(const RenderWorld &world, const MeshIndex &meshes, int threads)
{
  clear();
  centreOf(world, &centre_, &offset_);
  const size_t count = size_t(visibleTriangles(world, meshes));
  coredcc::TriangleSource<float> triangles;
  triangles.ensureCapacity(int(count));
  rows_.ensure_capacity(count);
  normals_.ensure_capacity(count);
  for (const RenderObject &o : world.objects) {
    if (!gathered(o)) {
      continue;
    }
    const RenderMesh &mesh = *meshes.find(o.mesh);
    Part part;
    part.mesh = o.mesh;
    part.version = mesh.version;
    part.world = o.world;
    part.normals = render::normalMatrix(o.world);
    part.firstTriangle = uint32_t(rows_.size());
    const PlacedMesh placed(o, mesh, centre_);
    part.mirrored = placed.mirrored();
    const uint32_t row = uint32_t(parts_.size());
    for (uint32_t t = 0; t < mesh.triangleCount(); t++) {
      double3 p[3];
      placed.corners(t, p);
      triangles.append(p[0], p[1], p[2]);
      const double3 n = (p[1] - p[0]).cross(p[2] - p[0]);
      const double twice = n.length();
      rows_.append(row);
      normals_.append(twice > 0.0 ? narrow(n * (1.0 / twice)) : float3(0.0f, 0.0f, 1.0f));
    }
    parts_.append(part);
  }
  coredcc::BvhOptions options;
  options.parallel = threads > 1;
  litestl::task::ScopedBandCount bands(threads);
  const Status s = tree_.build(std::move(triangles), options);
  if (!s.ok()) {
    clear();
    return s;
  }
  built_ = true;
  return s;
}

uint64_t visibleTriangles(const RenderWorld &world, const MeshIndex &meshes)
{
  uint64_t count = 0;
  for (const RenderObject &o : world.objects) {
    count += gathered(o) ? meshes.find(o.mesh)->triangleCount() : 0;
  }
  return count;
}

uint64_t sharedTriangles(const RenderWorld &world, const MeshIndex &meshes)
{
  litestl::util::Map<uint64_t, int> seen;
  uint64_t count = 0;
  for (const RenderObject &o : world.objects) {
    if (!o.visible || o.placements == 0) {
      continue;
    }
    for (const RenderPlacements::Group &g : meshes.placements(o.placements)->groups) {
      if (seen.lookup_ptr(g.mesh) == nullptr) {
        seen.insert(g.mesh, 1);
        count += meshes.find(g.mesh)->triangleCount();
      }
    }
  }
  return count;
}

} // namespace forgedcc::render::gather
