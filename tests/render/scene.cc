#include "scene.h"

#include "forgedcc/render/testing/meshes.h"

#include <cmath>

using namespace forgedcc;
using namespace forgedcc::render;
using litestl::util::Vector;

namespace rtest {

RenderObject object(uint32_t id, uint64_t mesh, const Mat4d &world, float3 color, float metallic, float roughness)
{
  RenderObject o;
  o.id = id;
  o.mesh = mesh;
  o.world = world;
  o.material.baseColor = color;
  o.material.metallic = metallic;
  o.material.roughness = roughness;
  o.source = 1000 + id;
  return o;
}

RenderWorld makeScene()
{
  RenderWorld w;
  w.meshes.append(testing::makePlane(1, 10, 10));
  w.meshes.append(testing::makeBox(2, float3(1, 1, 1)));
  w.meshes.append(testing::makeUvSphere(3, 1.0f, 48, 24));
  w.objects.append(object(1, 1, Mat4d(), float3(0.5f, 0.5f, 0.5f), 0.0f, 0.8f));
  w.objects.append(object(2, 2, Mat4d::translation(double3(-1.5, 0, 1)) * Mat4d::rotation(double3(0, 0, 1), 0.5),
                          float3(0.8f, 0.2f, 0.1f), 0.0f, 0.45f));
  w.objects.append(object(kSphere, 3, Mat4d::translation(double3(1.6, 0.6, 1)), float3(1.0f, 0.78f, 0.34f), 1.0f, 0.3f));
  /* A metal box rotated, then scaled unevenly: sheared, so its normals need the normal matrix. */
  w.objects.append(object(4, 2,
                          Mat4d::translation(double3(0.3, 2.6, 0.5)) * Mat4d::scaling(double3(1.0, 0.3, 0.6)) *
                              Mat4d::rotation(double3(0, 0, 1), 0.8),
                          float3(0.9f, 0.9f, 0.95f), 1.0f, 0.25f));
  w.camera.world = lookAt(double3(1.0, -7.5, 4.5), double3(0, 0.5, 0.8), double3(0, 0, 1));
  w.camera.fovY = 0.75;
  w.lights.sun.direction = float3(0.35f, 0.5f, -1.0f);
  w.lights.sun.color = float3(1.0f, 0.95f, 0.9f);
  w.lights.sun.intensity = 3.0f;
  PointLight p;
  p.position = double3(2.5, -3, 2.5);
  p.color = float3(1.0f, 0.8f, 0.6f);
  p.intensity = 8.0f;
  w.lights.points.append(p);
  w.lights.environment.color = float3(0.25f, 0.3f, 0.4f);
  w.lights.sun.shadowed = false; /* the main pass's test is unshadowed; testShadow turns it on */
  return w;
}

/* Möller–Trumbore, front faces only. */
double intersect(const Ray &ray, const WorldTriangle &tri)
{
  const double3 e1 = tri.b - tri.a, e2 = tri.c - tri.a;
  const double3 p = ray.direction.cross(e2);
  const double det = e1.dot(p);
  if (det <= 1e-14) {
    return INFINITY;
  }
  const double3 s = ray.origin - tri.a;
  const double u = s.dot(p) / det;
  const double3 q = s.cross(e1);
  const double v = ray.direction.dot(q) / det;
  const double t = e2.dot(q) / det;
  return (u < 0 || v < 0 || u + v > 1 || t <= 0) ? INFINITY : t;
}

/* The distance along the ray to the sphere object's circumscribed sphere, or infinity. */
double sphereDistance(const Ray &ray, const double3 &centre, double radius)
{
  const double3 oc = ray.origin - centre;
  const double b = oc.dot(ray.direction);
  const double disc = b * b - (oc.dot(oc) - radius * radius);
  return disc < 0 ? INFINITY : -b - std::sqrt(disc);
}

Scene traceable(const RenderWorld &w)
{
  Scene s;
  for (int oi = 0; oi < int(w.objects.size()); oi++) {
    const RenderObject &o = w.objects[oi];
    if (o.id == kSphere) {
      s.sphereCentre = o.world.point(double3(0, 0, 0));
      s.sphereRadius = 1.0;
      continue;
    }
    const RenderMesh &m = *w.findMesh(o.mesh);
    const Mat4d nm = normalMatrix(o.world);
    ObjectBox box;
    box.first = int(s.triangles.size());
    box.count = int(m.triangleCount());
    box.lo = double3(INFINITY, INFINITY, INFINITY);
    box.hi = double3(-INFINITY, -INFINITY, -INFINITY);
    for (uint32_t t = 0; t < m.triangleCount(); t++) {
      auto world = [&](uint32_t v) {
        const float3 p = m.position(m.indices[int(t * 3 + v)]);
        return o.world.point(double3(p[0], p[1], p[2]));
      };
      WorldTriangle wt;
      wt.a = world(0);
      wt.b = world(1);
      wt.c = world(2);
      const float3 n = m.normal(m.indices[int(t * 3)]);
      const double3 wn = nm.direction(double3(n[0], n[1], n[2]));
      wt.normal = wn / std::sqrt(wn.dot(wn));
      wt.object = oi;
      if (m.faces.size() > 0) {
        wt.face = int(m.faces[int(m.indices[int(t * 3)])]);
      }
      for (const double3 &v : {wt.a, wt.b, wt.c}) {
        for (int k = 0; k < 3; k++) {
          box.lo[k] = std::fmin(box.lo[k], v[k]);
          box.hi[k] = std::fmax(box.hi[k], v[k]);
          s.extent = std::fmax(s.extent, std::fabs(v[k]));
        }
      }
      s.triangles.append(wt);
    }
    if (box.count > 0) {
      s.boxes.append(box);
    }
  }
  return s;
}

bool reaches(const Scene &s, const ObjectBox &box, const Ray &ray, double len)
{
  const double3 &o = ray.origin, &d = ray.direction;
  const double pad =
      1e-6 * std::fmax(s.extent, std::fmax(std::fabs(o[0]), std::fmax(std::fabs(o[1]), std::fabs(o[2]))));
  double t0 = 0.0, t1 = len;
  for (int k = 0; k < 3; k++) {
    const double lo = box.lo[k] - pad, hi = box.hi[k] + pad;
    if (d[k] == 0.0) {
      if (o[k] < lo || o[k] > hi) {
        return false;
      }
      continue;
    }
    const double a = (lo - o[k]) / d[k], b = (hi - o[k]) / d[k];
    t0 = std::fmax(t0, std::fmin(a, b));
    t1 = std::fmin(t1, std::fmax(a, b));
    if (t0 > t1) {
      return false;
    }
  }
  return true;
}

Hit trace(const Scene &s, const Ray &ray)
{
  Hit h;
  for (const ObjectBox &box : s.boxes) {
    if (!reaches(s, box, ray, INFINITY)) {
      continue;
    }
    for (int i = box.first; i < box.first + box.count; i++) {
      const double t = intersect(ray, s.triangles[i]);
      if (t < h.t) {
        h.t = t;
        h.triangle = i;
      }
    }
  }
  if (sphereDistance(ray, s.sphereCentre, s.sphereRadius) < h.t) {
    h.triangle = -2; /* the sphere, or near it */
  }
  return h;
}

/* Whether the rays 1.5 pixels around (x, y) hit what its centre hits: the same face of the same
 * object, the sphere, or nothing. Only such pixels are tested, so edges never are. */
bool interior(const Scene &s, const RenderCamera &camera, uint32_t x, uint32_t y, const Hit &centre)
{
  for (int k = 0; k < 9; k++) {
    if (k == 4) {
      continue;
    }
    const double ox = (k % 3 - 1) * 1.5, oy = (k / 3 - 1) * 1.5;
    const Hit n = trace(s, pixelRay(camera, kSize, kSize, x + 0.5 + ox, y + 0.5 + oy));
    if (centre.triangle < 0 ? n.triangle != centre.triangle
                            : (n.triangle < 0 || s.triangles[n.triangle].object != s.triangles[centre.triangle].object ||
                               s.triangles[n.triangle].normal.dot(s.triangles[centre.triangle].normal) < 1.0 - 1e-12)) {
      return false;
    }
  }
  return true;
}

} // namespace rtest
