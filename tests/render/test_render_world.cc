/* The render world and the test meshes (C2 step 2, docs/plans/2026-12-01-c2-offscreen-pbr.md).
 *
 *   forgedcc_render_world_tests <case>
 *
 * Cases: mat4, bounds, meshes, validate. No GPU. Exits 0 on success, 1 on a failure. */
#include "forgedcc/render/testing/meshes.h"
#include "forgedcc/render/world.h"

#include <cmath>
#include <cstdio>
#include <cstring>

using namespace forgedcc::render;
using coredcc::Status;

namespace {

int failures = 0;

void check(bool ok, const char *what, int line)
{
  if (!ok) {
    printf("FAILED (line %d): %s\n", line, what);
    failures++;
  }
}
#define CHECK(expr) check((expr), #expr, __LINE__)

bool within(double a, double b, double tolerance)
{
  return std::fabs(a - b) <= tolerance;
}

/** That @p s failed, with @p fragment in its message. */
void refused(const Status &s, const char *fragment, int line)
{
  if (s.ok()) {
    printf("FAILED (line %d): accepted, expected a refusal naming \"%s\"\n", line, fragment);
    failures++;
  }
  else if (strstr(s.message(), fragment) == nullptr) {
    printf("FAILED (line %d): refused with \"%s\", expected \"%s\" in it\n", line, s.message(), fragment);
    failures++;
  }
}
#define REFUSED(expr, fragment) refused((expr), fragment, __LINE__)

void caseMat4()
{
  const Mat4d t = Mat4d::translation(double3(1, 2, 3));
  const Mat4d s = Mat4d::scaling(double3(2, 3, 4));
  /* t * s: scale first, then translate. */
  const double3 p = (t * s).point(double3(1, 1, 1));
  CHECK(p[0] == 3 && p[1] == 5 && p[2] == 7);
  const double3 q = (s * t).point(double3(1, 1, 1));
  CHECK(q[0] == 4 && q[1] == 9 && q[2] == 16);
  CHECK(t.m[12] == 1 && t.m[13] == 2 && t.m[14] == 3); /* column-major, as dataWorld() */
  const double3 d = t.direction(double3(1, 0, 0));
  CHECK(d[0] == 1 && d[1] == 0 && d[2] == 0);

  /* Right-handed: a quarter turn about z takes x to y. */
  const Mat4d r = Mat4d::rotation(double3(0, 0, 2), 3.14159265358979323846 / 2);
  const double3 x = r.direction(double3(1, 0, 0));
  CHECK(within(x[0], 0, 1e-15) && within(x[1], 1, 1e-15) && within(x[2], 0, 1e-15));
  const Mat4d a = Mat4d::rotation(double3(1, 2, 3), 0.7);
  for (int i = 0; i < 3; i++) {
    for (int j = 0; j < 3; j++) {
      double dot = 0;
      for (int k = 0; k < 3; k++) {
        dot += a.at(k, i) * a.at(k, j);
      }
      CHECK(within(dot, i == j ? 1.0 : 0.0, 1e-14));
    }
  }
  const Mat4d i = a * Mat4d::identity();
  CHECK(memcmp(i.m, a.m, sizeof(a.m)) == 0);
  Mat4d bad;
  bad.m[7] = NAN;
  CHECK(!bad.finite() && a.finite());
}

void caseBounds()
{
  Bounds3f empty;
  CHECK(empty.empty());
  CHECK(worldBounds(empty, Mat4d()).empty());

  Bounds3f unit;
  unit.add(float3(-1, -1, -1));
  unit.add(float3(1, 1, 1));
  CHECK(!unit.empty());
  const Bounds3d moved = worldBounds(unit, Mat4d::translation(double3(1e6, 0, 0)) * Mat4d::scaling(double3(2, 1, 1)));
  CHECK(moved.min[0] == 1e6 - 2 && moved.max[0] == 1e6 + 2 && moved.min[1] == -1 && moved.max[2] == 1);

  /* Against the eight corners, for a rotated, scaled, moved box. */
  Bounds3f box;
  box.add(float3(-1, -2, -0.5f));
  box.add(float3(3, 1, 0.25f));
  const Mat4d m = Mat4d::translation(double3(5, -7, 2)) * Mat4d::rotation(double3(1, 1, 0), 0.9) *
                  Mat4d::scaling(double3(1, 2, -3));
  Bounds3d corners;
  for (int k = 0; k < 8; k++) {
    const double3 c((k & 1) ? box.max[0] : box.min[0], (k & 2) ? box.max[1] : box.min[1],
                    (k & 4) ? box.max[2] : box.min[2]);
    corners.add(m.point(c));
  }
  const Bounds3d arvo = worldBounds(box, m);
  for (int i = 0; i < 3; i++) {
    CHECK(within(arvo.min[i], corners.min[i], 1e-12) && within(arvo.max[i], corners.max[i], 1e-12));
  }

  /* A quarter turn about z of the unit cube's diagonal square: √2 wide at 45°. */
  const Bounds3d turned = worldBounds(unit, Mat4d::rotation(double3(0, 0, 1), 3.14159265358979323846 / 4));
  CHECK(within(turned.max[0], std::sqrt(2.0), 1e-12) && within(turned.min[1], -std::sqrt(2.0), 1e-12));
}

/** Twice the signed volume (by the divergence theorem) and the area-weighted normal sum. */
void surface(const RenderMesh &m, double *volume, double3 *normalSum)
{
  double v6 = 0;
  double3 sum(0, 0, 0);
  for (uint32_t t = 0; t < m.triangleCount(); t++) {
    const float3 a = m.position(m.indices[t * 3]), b = m.position(m.indices[t * 3 + 1]),
                 c = m.position(m.indices[t * 3 + 2]);
    const double3 da(a[0], a[1], a[2]), db(b[0], b[1], b[2]), dc(c[0], c[1], c[2]);
    v6 += da.dot(db.cross(dc));
    sum += (db - da).cross(dc - da);
  }
  *volume = v6 / 6.0;
  *normalSum = sum;
}

/** Every triangle faces the way its vertices' normals do. */
bool facesOut(const RenderMesh &m)
{
  for (uint32_t t = 0; t < m.triangleCount(); t++) {
    const uint32_t i0 = m.indices[t * 3], i1 = m.indices[t * 3 + 1], i2 = m.indices[t * 3 + 2];
    const float3 a = m.position(i0), b = m.position(i1), c = m.position(i2);
    const float3 face = (b - a).cross(c - a);
    if (!(face.dot(m.normal(i0)) > 0 && face.dot(m.normal(i1)) > 0 && face.dot(m.normal(i2)) > 0)) {
      printf("  mesh %llu: triangle %u faces in\n", (unsigned long long)m.id, t);
      return false;
    }
  }
  return true;
}

void caseMeshes()
{
  double volume;
  double3 sum;

  const RenderMesh box = testing::makeBox(1, float3(1, 2, 3));
  CHECK(box.validate().ok());
  CHECK(box.id == 1 && box.version == 1);
  CHECK(box.vertexCount() == 24 && box.triangleCount() == 12);
  CHECK(box.bounds.min == float3(-1, -2, -3) && box.bounds.max == float3(1, 2, 3));
  CHECK(facesOut(box));
  surface(box, &volume, &sum);
  CHECK(within(volume, 48.0, 1e-9));
  CHECK(within(sum[0], 0, 1e-9) && within(sum[1], 0, 1e-9) && within(sum[2], 0, 1e-9));
  /* Flat: each face's normal is exactly its triangles' direction. */
  for (uint32_t t = 0; t < box.triangleCount(); t++) {
    const uint32_t i0 = box.indices[t * 3];
    const float3 a = box.position(i0), b = box.position(box.indices[t * 3 + 1]), c = box.position(box.indices[t * 3 + 2]);
    const float3 f = (b - a).cross(c - a).normalized();
    CHECK(f == box.normal(i0));
  }

  const float r = 1.5f;
  const RenderMesh sphere = testing::makeUvSphere(2, r, 32, 16);
  CHECK(sphere.validate().ok());
  CHECK(sphere.vertexCount() == 2 + 15 * 32 && sphere.triangleCount() == 2 * 32 * 15);
  CHECK(facesOut(sphere));
  for (uint32_t v = 0; v < sphere.vertexCount(); v++) {
    const float3 p = sphere.position(v), n = sphere.normal(v);
    CHECK(within(std::sqrt(p.dot(p)), r, 1e-6));
    CHECK(within((p - n * r).dot(p - n * r), 0, 1e-11));
  }
  surface(sphere, &volume, &sum);
  /* A polyhedron inscribed in the sphere: a little under 4/3 π r³ (0.997 of it at 32 × 16). */
  const double ball = 4.0 / 3.0 * 3.14159265358979323846 * r * r * r;
  CHECK(volume < ball && volume > 0.98 * ball);
  CHECK(within(sum[0], 0, 1e-5) && within(sum[1], 0, 1e-5) && within(sum[2], 0, 1e-5));
  CHECK(within(sphere.bounds.max[2], r, 0) && within(sphere.bounds.min[2], -r, 0));

  const RenderMesh small = testing::makeUvSphere(3, 1.0f, 1, 1); /* raised to 3 × 2 */
  CHECK(small.validate().ok() && small.vertexCount() == 5 && small.triangleCount() == 6 && facesOut(small));

  const RenderMesh plane = testing::makePlane(4, 5, 3);
  CHECK(plane.validate().ok());
  CHECK(plane.vertexCount() == 4 && plane.triangleCount() == 2 && facesOut(plane));
  CHECK(plane.bounds.min == float3(-5, -3, 0) && plane.bounds.max == float3(5, 3, 0));
  surface(plane, &volume, &sum);
  CHECK(sum[0] == 0 && sum[1] == 0 && within(sum[2], 2 * 10.0 * 6.0, 1e-9)); /* twice the area, up */
}

RenderWorld makeWorld()
{
  RenderWorld w;
  w.meshes.append(testing::makeBox(10, float3(1, 1, 1)));
  w.meshes.append(testing::makePlane(11, 10, 10));
  RenderObject box;
  box.id = 1;
  box.mesh = 10;
  box.world = Mat4d::translation(double3(0, 0, 1));
  w.objects.append(box);
  RenderObject floor;
  floor.id = 2;
  floor.mesh = 11;
  w.objects.append(floor);
  return w;
}

void caseValidate()
{
  CHECK(RenderWorld().validate().ok());
  const RenderWorld good = makeWorld();
  CHECK(good.validate().ok());
  const Bounds3d all = good.bounds();
  CHECK(all.min == double3(-10, -10, 0) && all.max == double3(10, 10, 2));
  CHECK(good.findMesh(11) == &good.meshes[1] && good.findMesh(12) == nullptr);

  RenderWorld w = makeWorld();
  w.meshes[0].indices[4] = 24;
  REFUSED(w.validate(), "past its 24 vertices");
  w = makeWorld();
  w.meshes[0].normals.pop_back();
  REFUSED(w.validate(), "normal floats");
  w = makeWorld();
  w.meshes[0].indices.pop_back();
  REFUSED(w.validate(), "not whole triangles");
  w = makeWorld();
  w.meshes[0].normals[0] = 2.0f;
  REFUSED(w.validate(), "unit length");
  w = makeWorld();
  w.meshes[0].positions[0] = 5.0f;
  REFUSED(w.validate(), "outside its bounds");
  w = makeWorld();
  w.meshes[0].changedIndices.append(Range{30, 7});
  REFUSED(w.validate(), "changed range");
  w = makeWorld();
  w.meshes[1].id = 10;
  REFUSED(w.validate(), "two meshes have the id 10");
  w = makeWorld();
  w.meshes[1].id = 0;
  REFUSED(w.validate(), "mesh 1 has the id 0");

  w = makeWorld();
  w.objects[1].id = 1;
  REFUSED(w.validate(), "two objects have the id 1");
  w = makeWorld();
  w.objects[0].id = 0;
  REFUSED(w.validate(), "background");
  w = makeWorld();
  w.objects[1].mesh = 99;
  REFUSED(w.validate(), "mesh 99 isn't in the world");
  w = makeWorld();
  w.objects[0].world.m[3] = INFINITY;
  REFUSED(w.validate(), "object 1's matrix");
  w = makeWorld();
  w.objects[1].material.roughness = 1.5f;
  REFUSED(w.validate(), "object 2: metallic and roughness");
  w = makeWorld();
  w.objects[1].material.baseColor[1] = -0.1f;
  REFUSED(w.validate(), "negative");

  w = makeWorld();
  w.camera.farClip = w.camera.nearClip;
  REFUSED(w.validate(), "near < far");
  w = makeWorld();
  w.camera.fovY = 3.2;
  REFUSED(w.validate(), "field of view");
  w = makeWorld();
  w.camera.projection = Projection::Orthographic;
  w.camera.orthoHeight = 0;
  REFUSED(w.validate(), "orthographic");

  w = makeWorld();
  for (int i = 0; i <= kMaxPointLights; i++) {
    w.lights.points.append(PointLight());
  }
  REFUSED(w.validate(), "17 point lights");
  w.lights.points.pop_back();
  CHECK(w.validate().ok());
  w = makeWorld();
  w.lights.sun.direction = float3(0, 0, 0);
  REFUSED(w.validate(), "sun's direction");
  w = makeWorld();
  w.lights.environment.kind = EnvironmentKind::Image;
  w.lights.environment.width = 4;
  w.lights.environment.height = 2;
  w.lights.environment.image.resize(23);
  REFUSED(w.validate(), "23 floats for 4x2");
  w.lights.environment.image.resize(24);
  CHECK(w.validate().ok());
}

} // namespace

int main(int argc, char **argv)
{
  if (argc != 2) {
    printf("usage: forgedcc_render_world_tests <mat4|bounds|meshes|validate>\n");
    return 1;
  }
  const char *name = argv[1];
  if (strcmp(name, "mat4") == 0) {
    caseMat4();
  }
  else if (strcmp(name, "bounds") == 0) {
    caseBounds();
  }
  else if (strcmp(name, "meshes") == 0) {
    caseMeshes();
  }
  else if (strcmp(name, "validate") == 0) {
    caseValidate();
  }
  else {
    printf("no case \"%s\"\n", name);
    return 1;
  }
  printf("%s: %s\n", name, failures == 0 ? "passed" : "FAILED");
  return failures == 0 ? 0 : 1;
}
