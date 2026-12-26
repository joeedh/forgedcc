#include "forgedcc/render/gather/scene.h"

namespace forgedcc::render::gather {

using coredcc::Ray;
using coredcc::RayHit;

namespace {

Ray rayFrom(const double3 &origin, const double3 &dir)
{
  Ray ray;
  ray.origin = origin;
  ray.dir = dir;
  return ray;
}

} // namespace

Scene::Scene(const RenderWorld &world, const MeshIndex &meshes, const RayTree &tree, const EnvironmentPoints &picture)
    : world_(world), tree_(tree), networks_(world)
{
  const RenderLights &lights = world.lights;
  environmentScale_ = lights.environment.intensity;
  sky_ = wide(lights.environment.color) * environmentScale_;
  picture_ = lights.environment.kind == EnvironmentKind::Image ? &picture : nullptr;
  if (lights.sun.intensity > 0.0f) {
    sunward = wide(lights.sun.direction) * -1.0;
    sunward.normalize();
    sunLight = wide(lights.sun.color) * double(lights.sun.intensity);
  }
  for (const PointLight &l : lights.points) {
    const Lamp lamp(l, centre());
    if (meanOf(lamp.light) > 0.0) {
      lamps.append(lamp);
    }
  }
  double power = 0.0;
  for (int i = 0; i < int(world.objects.size()); i++) {
    const RenderObject &o = world.objects[i];
    if (!gathered(o)) {
      continue;
    }
    const RenderMesh &mesh = *meshes.find(o.mesh);
    drawn_.append({uint32_t(i), o.castsShadows, &mesh});
    allCast_ = allCast_ && o.castsShadows;
    /* Nothing that rays pass through can be found by them, so it gives no light either. */
    if (!o.castsShadows) {
      continue;
    }
    const PlacedMesh placed(o, mesh, centre());
    forEachMaterial(world, o, &mesh, [&](const RenderMaterial &m, int part) {
      const Surface s = surfaceOf(world, networks_, m);
      if (!(s.glow > 0.0f)) {
        return;
      }
      const uint32_t first = part < 0 ? 0 : mesh.parts[part].firstIndex / 3;
      const uint32_t count = part < 0 ? mesh.triangleCount() : mesh.parts[part].indexCount / 3;
      for (uint32_t t = first; t < first + count; t++) {
        double3 p[3];
        placed.corners(t, p);
        const double3 ab = p[1] - p[0], ac = p[2] - p[0], n = ab.cross(ac);
        const double twice = n.length();
        if (twice > 0.0) {
          glowing.append({p[0], ab, ac, n * (1.0 / twice), s.glows});
          power += 0.5 * twice * double(s.glow);
          glowSums.append(power);
        }
      }
    });
  }
}

double3 Scene::environment(const double3 &toward) const
{
  return picture_ != nullptr ? picture_->light(toward) * environmentScale_ : sky_;
}

SurfaceHit Scene::closest(const double3 &origin, const double3 &dir) const
{
  const Ray ray = rayFrom(origin, dir);
  const RayHit h = allCast_ ? tree_.tree().rayClosest(ray) :
                              tree_.tree().rayClosest(ray, [&](const RayHit &x) { return casts(x.primitive); });
  return {h.primitive, h.t, h.u, h.v, h.backFacing};
}

SurfaceHit Scene::closestFront(const double3 &origin, const double3 &dir, double from, double to) const
{
  Ray ray = rayFrom(origin, dir);
  ray.tMin = from;
  ray.tMax = to;
  const RayHit h = tree_.tree().rayClosest(ray, [](const RayHit &x) { return !x.backFacing; });
  return {h.primitive, h.t, h.u, h.v, h.backFacing};
}

bool Scene::blocked(const double3 &origin, const double3 &to) const
{
  Ray ray = rayFrom(origin, to);
  ray.tMax = 1.0 - 1e-6;
  return allCast_ ? tree_.tree().rayAny(ray) :
                    tree_.tree().rayAny(ray, [&](const RayHit &x) { return casts(x.primitive); });
}

bool Scene::open(const double3 &origin, const double3 &dir) const
{
  const Ray ray = rayFrom(origin, dir);
  return allCast_ ? !tree_.tree().rayAny(ray) :
                    !tree_.tree().rayAny(ray, [&](const RayHit &x) { return casts(x.primitive); });
}

bool Scene::empty(const Bounds3d &box) const
{
  const double3 slack(offset(), offset(), offset());
  const double3 lo = box.min - slack, hi = box.max + slack;
  const auto apart = [&](const float *min, const float *max) {
    return double(min[0]) > hi[0] || double(max[0]) < lo[0] || double(min[1]) > hi[1] || double(max[1]) < lo[1] ||
           double(min[2]) > hi[2] || double(max[2]) < lo[2];
  };
  const auto &bvh = tree_.tree().bvh();
  const auto &source = tree_.tree().source();
  const double3 middle = (lo + hi) * 0.5, half = (hi - lo) * 0.5;
  bool found = false;
  bvh.traverse([&](const coredcc::BvhNode<float> &n) { return !apart(n.min, n.max); },
               [&](int first, int count) {
                 for (int i = first; i < first + count && !found; i++) {
                   const coredcc::Box3f b = source.bounds(i);
                   if (apart(b.min, b.max) || !casts(bvh.order()[i])) {
                     continue;
                   }
                   /* Its box meets this one; its plane may still pass by. */
                   const float3 &n = tree_.normal(bvh.order()[i]);
                   double away = 0.0, reach = offset();
                   const double3 from = middle - source.corner(i, 0);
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

double3 Scene::smoothNormal(const SurfaceHit &hit) const
{
  const int row = tree_.row(hit.triangle);
  const RenderMesh &mesh = *drawn_[row].mesh;
  const uint32_t t = tree_.inMesh(hit.triangle);
  const bool turned = tree_.mirrored(row);
  const double weights[3] = {1.0 - hit.u - hit.v, turned ? hit.v : hit.u, turned ? hit.u : hit.v};
  double3 n(0.0, 0.0, 0.0);
  for (int k = 0; k < 3; k++) {
    n += wide(mesh.normal(mesh.indices[int(t * 3 + uint32_t(k))])) * weights[k];
  }
  n = tree_.normalMatrix(row).direction(n);
  const double size = n.length();
  return size > 0.0 ? n * (1.0 / size) : normal(hit.triangle);
}

} // namespace forgedcc::render::gather
