#pragma once

/* The renderer tests' scene, and rays through it in C++ (C2, docs/plans/2026-12-01-c2-offscreen-pbr.md). */

#include "forgedcc/render/view.h"
#include "forgedcc/render/world.h"

namespace rtest {

using forgedcc::render::double3;
using forgedcc::render::float3;
using forgedcc::render::Mat4d;
using forgedcc::render::Ray;
using forgedcc::render::RenderCamera;
using forgedcc::render::RenderObject;
using forgedcc::render::RenderWorld;

constexpr uint32_t kSize = 512;
constexpr double kExposure = 0.8;
constexpr uint32_t kSphere = 3;

RenderObject object(uint32_t id, uint64_t mesh, const Mat4d &world, float3 color, float metallic, float roughness);

/* A plane, a box, a gold sphere and a sheared metal box, a sun, a point light and a constant environment. */
RenderWorld makeScene();

struct WorldTriangle {
  double3 a, b, c;
  double3 normal; /* the vertex normal through the normal matrix: exact for a flat face */
  int object;
  int face = -1; /* the mesh's face number at its first vertex, or -1 */
};

struct Hit {
  double t = INFINITY;
  int triangle = -1;
};

/* Möller–Trumbore, front faces only. */
double intersect(const Ray &ray, const WorldTriangle &tri);

/* The distance along the ray to the sphere object's circumscribed sphere, or infinity. */
double sphereDistance(const Ray &ray, const double3 &centre, double radius);

/* One object's triangles, `first` to `first + count`, and their world bounds. */
struct ObjectBox {
  int first = 0, count = 0;
  double3 lo, hi;
};

struct Scene {
  litestl::util::Vector<WorldTriangle> triangles;
  /* In the order of `triangles`, so that a loop over them meets the triangles in the same order. */
  litestl::util::Vector<ObjectBox> boxes;
  /* The largest coordinate of any vertex: the scale of the boxes' padding. */
  double extent = 0;
  double3 sphereCentre;
  double sphereRadius = 0;
};

/* Whether @p ray can meet a triangle of @p box within [0, @p len]: false only when it can't. The box is padded by
 * 1e-6 of the scene's extent or the ray origin's distance, whichever is larger, which covers rounding. */
bool reaches(const Scene &s, const ObjectBox &box, const Ray &ray, double len);

Scene traceable(const RenderWorld &w);

/* The nearest triangle, -2 for the sphere (or near it), -1 for nothing. */
Hit trace(const Scene &s, const Ray &ray);

/* Whether the rays 1.5 pixels around (x, y) hit what its centre hits: the same face of the same
 * object, the sphere, or nothing. Only such pixels are tested, so edges never are. */
bool interior(const Scene &s, const RenderCamera &camera, uint32_t x, uint32_t y, const Hit &centre);

} // namespace rtest
