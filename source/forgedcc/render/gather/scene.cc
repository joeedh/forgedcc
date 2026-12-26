#include "forgedcc/render/gather/scene.h"

#include <algorithm>
#include <utility>

namespace forgedcc::render::gather {

using coredcc::Ray;
using coredcc::RayHit;
using litestl::util::Vector;

namespace {

Ray rayFrom(const double3 &origin, const double3 &dir)
{
  Ray ray;
  ray.origin = origin;
  ray.dir = dir;
  return ray;
}

/* The triangles of a part, or with -1 of the whole mesh: the first, and how many. */
std::pair<uint32_t, uint32_t> trianglesOf(const RenderMesh &mesh, int part)
{
  return part < 0 ? std::pair(0u, mesh.triangleCount()) :
                    std::pair(mesh.parts[part].firstIndex / 3, mesh.parts[part].indexCount / 3);
}

SurfaceHit hitOf(const RayHit &h)
{
  return {{h.primitive, -1}, h.t, h.u, h.v, h.backFacing};
}

} // namespace

Scene::Scene(const RenderWorld &world, const MeshIndex &meshes, const RayTree &tree, const CopyTrees &copies,
             const EnvironmentPoints &picture)
    : world_(world), tree_(tree), copies_(hasCopies(world) ? &copies : nullptr), offset_(rayOffset(world)),
      networks_(world)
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
    const PlacedMesh placed(mesh, relativeTo(o.world, centre()));
    forEachMaterial(world, o, &mesh, [&](const RenderMaterial &m, int part) {
      addGlow(placed, mesh, part, surfaceOf(world, networks_, m));
    });
  }
  if (copies_ != nullptr) {
    readCopies(meshes);
    if (glowingInCopies_ > 0 && glowingInCopies_ <= kMostGlowingInCopies) {
      addGlowingCopies(meshes);
    }
  }
}

void Scene::addGlow(const PlacedMesh &placed, const RenderMesh &mesh, int part, const Surface &s)
{
  if (!(s.glow > 0.0f)) {
    return;
  }
  double power = glowPower();
  const auto [first, count] = trianglesOf(mesh, part);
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
}

void Scene::readCopies(const MeshIndex &meshes)
{
  for (const auto &t : copies_->meshTrees()) {
    copyMeshes_.append(meshes.find(t->mesh));
  }
  for (int i = 0; i < int(world_.objects.size()); i++) {
    const RenderObject &o = world_.objects[i];
    if (!hasGatheredCopies(o)) {
      continue;
    }
    copyObjects_.append(uint32_t(i));
    copiesCast_.append(o.castsShadows ? 1 : 0);
    allCopiesCast_ = allCopiesCast_ && o.castsShadows;
    if (!o.castsShadows) {
      continue; /* it gives no light, as above */
    }
    const RenderPlacements &p = *meshes.placements(o.placements);
    Vector<uint64_t> copiesOf;
    copiesOf.resize(p.groups.size());
    std::fill(copiesOf.begin(), copiesOf.end(), 0);
    for (const RenderPlacements::Clump &c : p.clumps) {
      copiesOf[int(c.group)] += c.count;
    }
    for (int g = 0; g < int(p.groups.size()); g++) {
      const RenderMesh *mesh = meshes.find(p.groups[g].mesh);
      forEachGroupMaterial(world_, o, p.groups[g], mesh, [&](const RenderMaterial &m, int part) {
        if (copiesOf[g] > 0 && surfaceOf(world_, networks_, m).glow > 0.0f) {
          glowingInCopies_ += copiesOf[g] * trianglesOf(*mesh, part).second;
        }
      });
    }
  }
}

void Scene::addGlowingCopies(const MeshIndex &meshes)
{
  for (const RenderObject &o : world_.objects) {
    if (!hasGatheredCopies(o) || !o.castsShadows) {
      continue;
    }
    forEachPlaced(meshes, o, [&](const Placed &placed) {
      if (placed.clump == nullptr) {
        return;
      }
      forEachPlacedMaterial(world_, o, placed, [&](const RenderMaterial &m, int part) {
        const Surface s = surfaceOf(world_, networks_, m);
        if (s.glow > 0.0f) {
          forEachCopy(placed, centre(), [&](const Mat4d &place) {
            addGlow(PlacedMesh(*placed.mesh, place), *placed.mesh, part, s);
          });
        }
      });
    });
  }
}

const RenderMaterial &Scene::material(const TriangleRef &at) const
{
  if (at.copy < 0) {
    const Drawn &d = drawn_[tree_.row(at.triangle)];
    const RenderObject &o = world_.objects[int(d.object)];
    return materialOfTriangle(world_, o.material, o.partMaterials, *d.mesh, tree_.inMesh(at.triangle));
  }
  const PlacedCopy &c = copies_->copy(at.copy);
  const RenderObject &o = world_.objects[int(copyObjects_[c.row])];
  return materialOfTriangle(world_, o.material, o.placementMaterials < 0 ? -1 : o.placementMaterials + c.firstMaterial,
                            *copyMeshes_[c.tree], uint32_t(at.triangle));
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
  SurfaceHit hit = hitOf(h);
  if (copies_ != nullptr) {
    copies_->closest(ray, copiesCast(), false, &hit);
  }
  return hit;
}

SurfaceHit Scene::closestFront(const double3 &origin, const double3 &dir, double from, double to) const
{
  Ray ray = rayFrom(origin, dir);
  ray.tMin = from;
  ray.tMax = to;
  SurfaceHit hit = hitOf(tree_.tree().rayClosest(ray, [](const RayHit &x) { return !x.backFacing; }));
  if (copies_ != nullptr) {
    copies_->closest(ray, nullptr, true, &hit);
  }
  return hit;
}

bool Scene::blocked(const double3 &origin, const double3 &to) const
{
  Ray ray = rayFrom(origin, to);
  ray.tMax = 1.0 - 1e-6;
  return anything(ray);
}

bool Scene::anything(const Ray &ray) const
{
  return (allCast_ ? tree_.tree().rayAny(ray) :
                     tree_.tree().rayAny(ray, [&](const RayHit &x) { return casts(x.primitive); })) ||
         (copies_ != nullptr && copies_->any(ray, copiesCast()));
}

bool Scene::open(const double3 &origin, const double3 &dir) const
{
  return !anything(rayFrom(origin, dir));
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
  return !found && (copies_ == nullptr || copies_->nothingIn(box, offset(), copiesCast()));
}

double3 Scene::smoothNormal(const SurfaceHit &hit) const
{
  const PlacedCopy *copy = hit.copy < 0 ? nullptr : &copies_->copy(hit.copy);
  const int row = copy != nullptr ? -1 : tree_.row(hit.triangle);
  const RenderMesh &mesh = copy != nullptr ? *copyMeshes_[copy->tree] : *drawn_[row].mesh;
  const uint32_t t = copy != nullptr ? uint32_t(hit.triangle) : tree_.inMesh(hit.triangle);
  const bool turned = copy == nullptr && tree_.mirrored(row);
  const double weights[3] = {1.0 - hit.u - hit.v, turned ? hit.v : hit.u, turned ? hit.u : hit.v};
  double3 n(0.0, 0.0, 0.0);
  for (int k = 0; k < 3; k++) {
    n += wide(mesh.normal(mesh.indices[int(t * 3 + uint32_t(k))])) * weights[k];
  }
  n = copy != nullptr ? copy->normal(n) : tree_.normalMatrix(row).direction(n);
  const double size = n.length();
  return size > 0.0 ? n * (1.0 / size) : normal(hit);
}

} // namespace forgedcc::render::gather
