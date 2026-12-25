#include "scene.h"

#include "forgedcc/render/view.h"

#include <cmath>

namespace forgedcc::render::gather {

using coredcc::Ray;
using coredcc::Status;
using coredcc::StatusCode;

namespace {

float3 toFloat(const double3 &v)
{
  return float3(float(v[0]), float(v[1]), float(v[2]));
}

} // namespace

Status Scene::build(const RenderWorld &world, int threads)
{
  if (world.lights.environment.kind != EnvironmentKind::Constant) {
    return Status::error(StatusCode::InvalidArgument, "gather: only an environment of one color");
  }
  for (const PointLight &l : world.lights.points) {
    if (l.sized()) {
      return Status::error(StatusCode::InvalidArgument, "gather: a light with a size or a cone");
    }
  }
  *this = Scene();
  world_ = &world;
  const Bounds3d bounds = world.bounds();
  if (bounds.empty()) {
    return Status::error(StatusCode::InvalidArgument, "gather: nothing is drawn");
  }
  centre_ = (bounds.min + bounds.max) * 0.5;
  /* Hits are kept as floats, right to 6e-8 of the scene's size. */
  offset_ = (bounds.max - bounds.min).length() * 5e-7;
  sky = world.lights.environment.color * world.lights.environment.intensity;

  const MeshIndex meshes(world);
  size_t count = 0;
  for (const RenderObject &o : world.objects) {
    count += o.visible ? meshes.find(o.mesh)->triangleCount() : 0;
  }
  coredcc::TriangleSource<float> triangles;
  triangles.ensureCapacity(int(count));
  objects_.ensure_capacity(count);
  normals_.ensure_capacity(count);
  double power = 0.0;
  for (int i = 0; i < int(world.objects.size()); i++) {
    const RenderObject &o = world.objects[i];
    if (!o.visible) {
      continue;
    }
    const RenderMesh &mesh = *meshes.find(o.mesh);
    Surface s;
    s.reflects = o.material.baseColor;
    s.glows = o.material.emission * world.shading.exposure;
    s.glow = (s.glows[0] + s.glows[1] + s.glows[2]) / 3.0f;
    s.casts = o.castsShadows;
    allCast_ = allCast_ && s.casts;
    const bool turned = mirrors(o.world);
    const uint32_t row = uint32_t(surfaces_.size());
    surfaces_.append(s);
    drawn_.append(uint32_t(i));
    meshes_.append(&mesh);
    firstTriangle_.append(uint32_t(objects_.size()));
    normalMatrices_.append(normalMatrix(o.world));
    mirrored_.append(turned ? 1 : 0);
    const Mat4d local = relativeTo(o.world, centre_);
    for (uint32_t t = 0; t < mesh.triangleCount(); t++) {
      double3 p[3];
      for (int k = 0; k < 3; k++) {
        const float3 q = mesh.position(mesh.indices[int(t * 3 + uint32_t(turned && k > 0 ? 3 - k : k))]);
        p[k] = local.point(double3(q[0], q[1], q[2]));
      }
      triangles.append(p[0], p[1], p[2]);
      objects_.append(row);
      double3 n = (p[1] - p[0]).cross(p[2] - p[0]);
      const double twice = n.length();
      n = twice > 0.0 ? n * (1.0 / twice) : double3(0.0, 0.0, 1.0);
      normals_.append(toFloat(n));
      if (s.glow > 0.0f && twice > 0.0) {
        glowing.append({p[0], p[1] - p[0], p[2] - p[0], n, s.glows});
        power += 0.5 * twice * double(s.glow);
        glowSums.append(power);
      }
    }
  }
  coredcc::BvhOptions options;
  options.parallel = threads > 1;
  litestl::task::ScopedBandCount bands(threads);
  return tree_.build(std::move(triangles), options);
}

SurfaceHit Scene::cast(const Ray &ray) const
{
  const coredcc::RayHit h =
      allCast_ ? tree_.rayClosest(ray) :
                 tree_.rayClosest(ray, [&](const coredcc::RayHit &x) { return surface(x.primitive).casts; });
  return {h.primitive, h.t, h.u, h.v, h.backFacing};
}

SurfaceHit Scene::closest(const double3 &origin, const double3 &dir) const
{
  Ray ray;
  ray.origin = origin;
  ray.dir = dir;
  return cast(ray);
}

SurfaceHit Scene::closestFront(const double3 &origin, const double3 &dir, double from, double to) const
{
  Ray ray;
  ray.origin = origin;
  ray.dir = dir;
  ray.tMin = from;
  ray.tMax = to;
  const coredcc::RayHit h = tree_.rayClosest(ray, [](const coredcc::RayHit &x) { return !x.backFacing; });
  return {h.primitive, h.t, h.u, h.v, h.backFacing};
}

bool Scene::blocked(const double3 &origin, const double3 &to) const
{
  Ray ray;
  ray.origin = origin;
  ray.dir = to;
  ray.tMax = 1.0 - 1e-6;
  return allCast_ ? tree_.rayAny(ray) :
                    tree_.rayAny(ray, [&](const coredcc::RayHit &x) { return surface(x.primitive).casts; });
}

bool Scene::empty(const Bounds3d &box) const
{
  double3 lo, hi;
  for (int k = 0; k < 3; k++) {
    lo[k] = box.min[k] - offset_;
    hi[k] = box.max[k] + offset_;
  }
  const auto apart = [&](const float *min, const float *max) {
    return double(min[0]) > hi[0] || double(max[0]) < lo[0] || double(min[1]) > hi[1] || double(max[1]) < lo[1] ||
           double(min[2]) > hi[2] || double(max[2]) < lo[2];
  };
  const double3 middle = (lo + hi) * 0.5, half = (hi - lo) * 0.5;
  bool found = false;
  tree_.bvh().traverse([&](const coredcc::BvhNode<float> &n) { return !apart(n.min, n.max); },
                       [&](int first, int count) {
                         for (int i = first; i < first + count && !found; i++) {
                           const coredcc::Box3f b = tree_.source().bounds(i);
                           if (apart(b.min, b.max)) {
                             continue;
                           }
                           /* Its box meets this one; its plane may still pass by. */
                           const float3 &n = normals_[tree_.bvh().order()[i]];
                           double away = 0.0, reach = offset_;
                           const double3 from = middle - tree_.source().corner(i, 0);
                           for (int k = 0; k < 3; k++) {
                             away += double(n[k]) * from[k];
                             reach += std::fabs(double(n[k])) * half[k] + 2e-7 * std::fabs(from[k]);
                           }
                           found = std::fabs(away) <= reach;
                         }
                         return !found;
                       });
  return !found;
}

bool Scene::open(const double3 &origin, const double3 &dir) const
{
  Ray ray;
  ray.origin = origin;
  ray.dir = dir;
  return allCast_ ? !tree_.rayAny(ray) :
                    !tree_.rayAny(ray, [&](const coredcc::RayHit &x) { return surface(x.primitive).casts; });
}

double3 Scene::smoothNormal(const SurfaceHit &hit) const
{
  const int row = int(objects_[hit.triangle]);
  const RenderMesh &mesh = *meshes_[row];
  const uint32_t t = uint32_t(hit.triangle) - firstTriangle_[row];
  const bool turned = mirrored_[row] != 0;
  const double weights[3] = {1.0 - hit.u - hit.v, turned ? hit.v : hit.u, turned ? hit.u : hit.v};
  double3 n(0.0, 0.0, 0.0);
  for (int k = 0; k < 3; k++) {
    const float3 m = mesh.normal(mesh.indices[int(t * 3 + uint32_t(k))]);
    n += double3(m[0], m[1], m[2]) * weights[k];
  }
  n = normalMatrices_[row].direction(n);
  const double size = n.length();
  return size > 0.0 ? n * (1.0 / size) : normal(hit.triangle);
}

} // namespace forgedcc::render::gather
