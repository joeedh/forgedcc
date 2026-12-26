#include "forgedcc/render/gather/scene.h"

#include "forgedcc/render/gather/sampling.h"
#include "forgedcc/render/placements.h"
#include "forgedcc/render/view.h"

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

Scene::Scene(const RenderWorld &world, const MeshIndex &meshes, const RayTree &tree, const EnvironmentPoints &picture,
             const CopyTrees *copies)
    : world_(world), tree_(tree), copies_(copies != nullptr && !copies->empty() ? copies : nullptr), networks_(world)
{
  for (int i = 0; copies_ != nullptr && i < copies_->treeCount(); i++) {
    copyMeshes_.append(meshes.find(copies_->treeMesh(i)));
  }
  for (const RenderObject &o : world.objects) {
    allCopiesCast_ = allCopiesCast_ && (o.placements == 0 || o.castsShadows);
  }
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
  const auto listGlow = [&](const RenderMesh &mesh, int part, const RenderMaterial &m, auto &&cornersOf) {
    const Surface s = surfaceOf(world, networks_, m);
    if (!(s.glow > 0.0f)) {
      return;
    }
    const uint32_t first = part < 0 ? 0 : mesh.parts[part].firstIndex / 3;
    const uint32_t count = part < 0 ? mesh.triangleCount() : mesh.parts[part].indexCount / 3;
    for (uint32_t t = first; t < first + count; t++) {
      double3 p[3];
      cornersOf(t, p);
      const double3 ab = p[1] - p[0], ac = p[2] - p[0], n = ab.cross(ac);
      const double twice = n.length();
      if (twice > 0.0) {
        glowing.append({p[0], ab, ac, n * (1.0 / twice), s.glows});
        power += 0.5 * twice * double(s.glow);
        glowSums.append(power);
      }
    }
  };
  for (int i = 0; pressure.glow == 1 && copies_ != nullptr && i < int(world.objects.size()); i++) {
    const RenderObject &o = world.objects[i];
    if (!o.visible || o.placements == 0 || !o.castsShadows) {
      continue;
    }
    forEachPlaced(meshes, o, [&](const Placed &placed) {
      if (placed.clump == nullptr) {
        return;
      }
      const Mat4d clump = relativeTo(placed.world, centre());
      for (uint32_t c = placed.clump->first; c < placed.clump->first + placed.clump->count; c++) {
        const Mat4d place = clump * copyMatrix(&placed.placements->rows[int(c * 12)]);
        const bool turned = mirrors(place);
        forEachPlacedMaterial(world, o, placed, [&](const RenderMaterial &m, int part) {
          listGlow(*placed.mesh, part, m, [&](uint32_t t, double3 *p) {
            for (int k = 0; k < 3; k++) {
              const int corner = turned && k > 0 ? 3 - k : k;
              p[k] = place.point(wide(placed.mesh->position(placed.mesh->indices[int(t * 3) + corner])));
            }
          });
        });
      }
    });
  }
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

namespace {

/* The flat tree's answers. A build that counts goes through the tree itself, with the same result. */
template <class Accept> inline RayHit flatClosest(const RayTree &tree, const Ray &ray, Accept &&accept)
{
#ifdef FORGEDCC_GATHER_COUNTS
  RayHit best;
  if (ray.valid() && tree.triangleCount() > 0) {
    const coredcc::bvh::RayQuery q(ray);
    double limit = q.tMax;
    walkFrom(tree.tree(), 0, q, limit, true, [&](int i, const coredcc::bvh::PrimHit &h) {
      const int id = tree.tree().bvh().order()[i];
      const RayHit hit{id, q.toRayT(h.t), h.u, h.v, h.inside, h.backFacing};
      if ((best.primitive < 0 || h.t < limit || (h.t == limit && id < best.primitive)) && accept(hit)) {
        best = hit;
        limit = h.t;
      }
      return true;
    });
  }
  return best;
#else
  return tree.tree().rayClosest(ray, accept);
#endif
}

template <class Accept> inline bool flatAny(const RayTree &tree, const Ray &ray, Accept &&accept)
{
#ifdef FORGEDCC_GATHER_COUNTS
  bool any = false;
  if (ray.valid() && tree.triangleCount() > 0) {
    const coredcc::bvh::RayQuery q(ray);
    double limit = q.tMax;
    walkFrom(tree.tree(), 0, q, limit, true, [&](int i, const coredcc::bvh::PrimHit &h) {
      any = accept(RayHit{tree.tree().bvh().order()[i], q.toRayT(h.t), h.u, h.v, h.inside, h.backFacing});
      return !any;
    });
  }
  return any;
#else
  return tree.tree().rayAny(ray, accept);
#endif
}

SurfaceHit hitOf(const CopyHit &h)
{
  return {h.triangle, h.t, h.u, h.v, h.back, h.copy};
}
SurfaceHit hitOf(const RayHit &h)
{
  return {h.primitive, h.t, h.u, h.v, h.backFacing, -1};
}

} // namespace

SurfaceHit Scene::closest(const double3 &origin, const double3 &dir) const
{
  FORGEDCC_COUNT(rays, 1);
  const Ray ray = rayFrom(origin, dir);
  const RayHit h = allCast_ ? flatClosest(tree_, ray, coredcc::bvh::AcceptAll()) :
                              flatClosest(tree_, ray, [&](const RayHit &x) { return casts(x.primitive); });
  if (copies_ == nullptr) {
    return hitOf(h);
  }
  CopyHit best{h.primitive, -1, h.t, h.u, h.v, h.backFacing};
  copies_->closest(ray, &best, [&](int copy, bool) { return copyCasts(copy); });
  return hitOf(best);
}

SurfaceHit Scene::closestFront(const double3 &origin, const double3 &dir, double from, double to) const
{
  FORGEDCC_COUNT(rays, 1);
  Ray ray = rayFrom(origin, dir);
  ray.tMin = from;
  ray.tMax = to;
  const RayHit h = flatClosest(tree_, ray, [](const RayHit &x) { return !x.backFacing; });
  if (copies_ == nullptr) {
    return hitOf(h);
  }
  CopyHit best{h.primitive, -1, h.t, h.u, h.v, h.backFacing};
  copies_->closest(ray, &best, [](int, bool back) { return !back || pressure.mistake == 5; });
  return hitOf(best);
}

bool Scene::blocked(const double3 &origin, const double3 &to) const
{
  FORGEDCC_COUNT(rays, 1);
  Ray ray = rayFrom(origin, to);
  ray.tMax = 1.0 - 1e-6;
  const bool flat = allCast_ ? flatAny(tree_, ray, coredcc::bvh::AcceptAll()) :
                               flatAny(tree_, ray, [&](const RayHit &x) { return casts(x.primitive); });
  return flat || (copies_ != nullptr && copies_->any(ray, [&](int copy) { return copyCasts(copy); }));
}

bool Scene::open(const double3 &origin, const double3 &dir) const
{
  FORGEDCC_COUNT(rays, 1);
  const Ray ray = rayFrom(origin, dir);
  const bool flat = allCast_ ? flatAny(tree_, ray, coredcc::bvh::AcceptAll()) :
                               flatAny(tree_, ray, [&](const RayHit &x) { return casts(x.primitive); });
  return !flat && (copies_ == nullptr || !copies_->any(ray, [&](int copy) { return copyCasts(copy); }));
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
  return !found && (copies_ == nullptr || pressure.mistake == 6 || copies_->nothingIn(box, offset(), [&](int copy) { return copyCasts(copy); }));
}

double3 Scene::smoothNormal(const SurfaceHit &hit) const
{
  if (hit.copy >= 0) {
    const PlacedCopy &c = copies_->copy(hit.copy);
    const RenderMesh &mesh = *copyMeshes_[c.tree];
    const double weights[3] = {1.0 - hit.u - hit.v, hit.u, hit.v};
    double3 n(0.0, 0.0, 0.0);
    for (int k = 0; k < 3; k++) {
      n += wide(mesh.normal(mesh.indices[hit.triangle * 3 + k])) * weights[k];
    }
    n = pressure.mistake == 7 ? c.direction(n) : c.normal(n);
    const double size = n.length();
    return size > 0.0 ? n * (1.0 / size) : normal(hit.triangle, hit.copy);
  }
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
