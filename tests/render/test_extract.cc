/* The extractor (C2 step 9, docs/plans/2026-12-01-c2-offscreen-pbr.md): a document's scene as a render world.
 *
 *   forgedcc_extract_tests <case>
 *
 * Cases: mesh, versions, objects. No GPU. Exits 0 on success, 1 on a failure. */
#include "forgedcc/host/host.h"
#include "forgedcc/render/extract/extract.h"

#include "coredcc/api/resolve.h"
#include "coredcc/command/set_property.h"
#include "coredcc/scene/object.h"
#include "coredcc/scene/scene.h"

#include <cmath>
#include <cstdio>
#include <cstring>

using namespace forgedcc;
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

bool checkOk(const Status &s, const char *what)
{
  if (!s.ok()) {
    printf("FAILED: %s: %s\n", what, s.toString().c_str());
    failures++;
  }
  return s.ok();
}

/* Box "box" of size 2 with its frame origin at (100, -50, 20), extracted once. */
struct Fixture {
  Host host;
  extract::Extractor extractor;
  RenderWorld world;
  extract::ExtractCounts counts;

  bool extract()
  {
    return checkOk(extractor.extract(host.context(), &world, &counts), "extracting");
  }
};

void testMesh()
{
  Fixture f;
  if (!checkOk(addBoxAt(f.host, "box", 2.0, 100.0, -50.0, 20.0), "adding the box") || !f.extract()) {
    return;
  }
  CHECK(f.counts.objects == 1 && f.counts.meshesBuilt == 1 && f.counts.facesSkipped == 0);
  CHECK(f.world.objects.size() == 1 && f.world.meshes.size() == 1);
  if (f.world.meshes.size() != 1 || f.world.objects.size() != 1) {
    return;
  }
  const RenderMesh &m = f.world.meshes[0];
  const RenderObject &o = f.world.objects[0];
  printf("mesh: %u vertices, %u triangles; object %u at (%g, %g, %g)\n", m.vertexCount(), m.triangleCount(), o.id,
         o.world.m[12], o.world.m[13], o.world.m[14]);
  /* Six quads, each with its own four vertices. */
  CHECK(m.vertexCount() == 24 && m.triangleCount() == 12);
  CHECK(m.validate().ok());
  CHECK(o.id == 1 && o.mesh == m.id);
  /* Tile-local positions; the object's matrix carries the origin. */
  CHECK(m.bounds.min[0] == 0.0f && m.bounds.min[1] == 0.0f && m.bounds.min[2] == 0.0f);
  CHECK(m.bounds.max[0] == 2.0f && m.bounds.max[1] == 2.0f && m.bounds.max[2] == 2.0f);
  CHECK(o.world.m[12] == 100.0 && o.world.m[13] == -50.0 && o.world.m[14] == 20.0);
  const Bounds3d b = f.world.bounds();
  CHECK(b.min[0] == 100.0 && b.max[2] == 22.0);
  /* The scene's bounds (UberTopo's Spatial, through the same matrix) agree with the extracted mesh's. coredcc
   * rounds its world box outward by a few ulps, so it holds the mesh's and is within 1e-9 of it. */
  const coredcc::ObjectEval &e = coredcc::activeScene(f.host.context())->results()[0];
  bool agree = true;
  for (int i = 0; i < 3; i++) {
    const double tol = 1e-9 * (1.0 + fabs(b.max[i]));
    agree = agree && e.bounds.min[i] <= b.min[i] && e.bounds.max[i] >= b.max[i] && b.min[i] - e.bounds.min[i] < tol &&
            e.bounds.max[i] - b.max[i] < tol;
  }
  printf("scene bounds (%.17g %.17g %.17g) to (%.17g %.17g %.17g)\n", e.bounds.min[0], e.bounds.min[1],
         e.bounds.min[2], e.bounds.max[0], e.bounds.max[1], e.bounds.max[2]);
  printf("mesh bounds  (%.17g %.17g %.17g) to (%.17g %.17g %.17g)\n", b.min[0], b.min[1], b.min[2], b.max[0], b.max[1],
         b.max[2]);
  CHECK(agree);

  /* Every normal is an axis pointing out of the box; every triangle winds with it and is on its face. */
  int bad = 0;
  for (uint32_t t = 0; t < m.triangleCount(); t++) {
    const uint32_t i0 = m.indices[int(t * 3)], i1 = m.indices[int(t * 3 + 1)], i2 = m.indices[int(t * 3 + 2)];
    const float3 a = m.position(i0), p1 = m.position(i1), p2 = m.position(i2), n = m.normal(i0);
    const float3 u = p1 - a, v = p2 - a;
    const float3 cross(u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0]);
    const float3 centroid = (a + p1 + p2) * (1.0f / 3.0f);
    const float out = (centroid[0] - 1.0f) * n[0] + (centroid[1] - 1.0f) * n[1] + (centroid[2] - 1.0f) * n[2];
    const float wind = cross[0] * n[0] + cross[1] * n[1] + cross[2] * n[2];
    const float axis = fabsf(n[0]) + fabsf(n[1]) + fabsf(n[2]);
    const bool same = m.normal(i1) == n && m.normal(i2) == n;
    bad += !(out > 0.0f && wind > 0.0f && axis == 1.0f && same);
  }
  CHECK(bad == 0);
}

void testVersions()
{
  Fixture f;
  if (!checkOk(addBox(f.host, "box", 2.0), "adding the box") || !f.extract()) {
    return;
  }
  const uint64_t version = f.world.meshes[0].version;
  /* Nothing changed: the mesh isn't made again. */
  if (!f.extract()) {
    return;
  }
  CHECK(f.counts.meshesBuilt == 0 && f.world.meshes[0].version == version);
  /* A face's weight set through the datapath, as an undoable edit: Complex::version() moves, so the mesh is made
   * again. (Moving one vertex of the box would make its faces non-planar, which UberTopo refuses.) */
  coredcc::Context &ctx = f.host.context();
  checkOk(coredcc::setValueUndo(ctx, "complexes[\"box\"].faces[2].weight", coredcc::PropValue::ofFloat(0.5)),
          "setting a weight");
  if (!f.extract()) {
    return;
  }
  printf("weighted: %u built, version %llu -> %llu\n", f.counts.meshesBuilt, (unsigned long long)version,
         (unsigned long long)f.world.meshes[0].version);
  CHECK(f.counts.meshesBuilt == 1 && f.world.meshes[0].version > version);
  CHECK(f.world.meshes[0].vertexCount() == 24 && f.world.meshes[0].validate().ok());
}

void testObjects()
{
  Fixture f;
  if (!checkOk(addBox(f.host, "a", 1.0), "adding a") || !f.extract()) {
    return;
  }
  const coredcc::BlockHandle a = f.host.context().library() != nullptr
                                     ? coredcc::activeScene(f.host.context())->evaluatedObjects()[0]
                                     : coredcc::BlockHandle();
  CHECK(f.extractor.objectOf(1) == a && f.world.objects[0].source == a.computeHash());
  /* A second object: a new id, and the first keeps its own. */
  if (!checkOk(addBox(f.host, "b", 1.0), "adding b") || !f.extract()) {
    return;
  }
  CHECK(f.world.objects.size() == 2 && f.world.meshes.size() == 2 && f.counts.meshesBuilt == 1);
  bool one = false, two = false;
  for (const RenderObject &o : f.world.objects) {
    one = one || (o.id == 1 && o.source == a.computeHash());
    two = two || (o.id == 2 && o.source != a.computeHash());
  }
  CHECK(one && two);
  /* Hidden: left out, with its mesh; shown again, it has its id back and its mesh made again. */
  checkOk(coredcc::writeFlags(f.host.context(), a, coredcc::ObjectFlags::Hidden), "hiding a");
  if (!f.extract()) {
    return;
  }
  CHECK(f.world.objects.size() == 1 && f.world.objects[0].id == 2 && f.counts.objectsSkipped == 1);
  CHECK(f.world.meshes.size() == 1);
  checkOk(coredcc::writeFlags(f.host.context(), a, coredcc::ObjectFlags::None), "showing a");
  if (!f.extract()) {
    return;
  }
  CHECK(f.world.objects.size() == 2 && f.world.meshes.size() == 2 && f.counts.meshesBuilt == 1);
  CHECK(f.extractor.objectOf(1) == a && f.extractor.objectOf(3) == coredcc::BlockHandle());
  CHECK(f.world.validate().ok());
}

} // namespace

int main(int argc, char **argv)
{
  const char *which = argc > 1 ? argv[1] : "";
  if (strcmp(which, "mesh") == 0) {
    testMesh();
  }
  else if (strcmp(which, "versions") == 0) {
    testVersions();
  }
  else if (strcmp(which, "objects") == 0) {
    testObjects();
  }
  else {
    printf("usage: forgedcc_extract_tests mesh|versions|objects\n");
    return 1;
  }
  printf(failures == 0 ? "passed\n" : "%d failed\n", failures);
  return failures == 0 ? 0 : 1;
}
