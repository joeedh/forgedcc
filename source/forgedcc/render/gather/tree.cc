#include "forgedcc/render/gather/tree.h"

#include "forgedcc/render/gather/sampling.h"
#include "forgedcc/render/view.h"

#include "litestl/util/task.h"

#include <cmath>
#include <cstring>

namespace forgedcc::render::gather {

using coredcc::Status;

double3 sceneCentre(const RenderWorld &world)
{
  const bool copies = hasCopies(world);
  const Bounds3d b = copies ? world.sceneBounds() : world.bounds();
  if (b.empty()) {
    return double3(0.0, 0.0, 0.0);
  }
  double3 centre = (b.min + b.max) * 0.5;
  const double size = (b.max - b.min).length();
  if (copies && size > 0.0) {
    /* size is `share` times a power of two, and share is at least 0.5 and below 1. */
    int power = 0;
    const double share = std::frexp(size, &power);
    const double grid = std::ldexp(1.0, power - (share == 0.5 ? 5 : 4));
    for (int k = 0; k < 3; k++) {
      centre[k] = std::round(centre[k] / grid) * grid + 0.0; /* no -0, which isn't the same bytes as 0 */
    }
  }
  return centre;
}

double rayOffset(const RenderWorld &world)
{
  /* Hits are kept as floats, right to 6e-8 of the scene's size. */
  const Bounds3d b = world.bounds();
  return b.empty() ? 0.0 : (b.max - b.min).length() * 5e-7;
}

float3 planeNormal(const double3 corners[3])
{
  const double3 n = (corners[1] - corners[0]).cross(corners[2] - corners[0]);
  const double twice = n.length();
  return twice > 0.0 ? narrow(n * (1.0 / twice)) : float3(0.0f, 0.0f, 1.0f);
}

PlacedMesh::PlacedMesh(const RenderMesh &mesh, const Mat4d &place) : mesh_(mesh), place_(place), mirrored_(mirrors(place)) {}

void PlacedMesh::corners(uint32_t triangle, double3 out[3]) const
{
  for (int k = 0; k < 3; k++) {
    const int corner = mirrored_ && k > 0 ? 3 - k : k;
    out[k] = place_.point(wide(mesh_.position(mesh_.indices[int(triangle * 3) + corner])));
  }
}

bool RayTree::current(const RenderWorld &world, const MeshIndex &meshes, const double3 &centre) const
{
  if (!built_ || memcmp(&centre, &centre_, sizeof(centre)) != 0) {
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
  return row == int(parts_.size());
}

void RayTree::clear()
{
  *this = RayTree();
}

Status RayTree::build(const RenderWorld &world, const MeshIndex &meshes, const double3 &centre, int threads)
{
  clear();
  centre_ = centre;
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
    const PlacedMesh placed(mesh, relativeTo(o.world, centre_));
    part.mirrored = placed.mirrored();
    const uint32_t row = uint32_t(parts_.size());
    for (uint32_t t = 0; t < mesh.triangleCount(); t++) {
      double3 p[3];
      placed.corners(t, p);
      triangles.append(p[0], p[1], p[2]);
      rows_.append(row);
      normals_.append(planeNormal(p));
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

} // namespace forgedcc::render::gather
