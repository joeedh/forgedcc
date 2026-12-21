/* The extractor (C2 step 9, docs/plans/2026-12-01-c2-offscreen-pbr.md): a document's scene as a render world.
 *
 *   forgedcc_extract_tests <case>
 *
 * Cases: mesh, versions, objects, materials, lights, reading, faces, face_paths; and `times`, run by hand, which prints how
 * long extracting takes and judges nothing. No GPU. Exits 0 on success, 1 on a
 * failure. */
#include "forgedcc/host/host.h"
#include "forgedcc/render/extract/camera.h"
#include "forgedcc/render/extract/extract.h"
#include "forgedcc/render/extract/lights.h"

#include "doc_solids.h"

#include "renderkit/renderkit.h"

#include "ubertopo/dcc/complex_block.h"
#include "ubertopo/topo/face_tess.h"

#include "coredcc/api/ref_text.h"
#include "coredcc/api/resolve.h"
#include "coredcc/command/executor.h"
#include "coredcc/command/set_property.h"
#include "coredcc/lib/block_list.h"
#include "coredcc/scene/commands.h"
#include "coredcc/scene/object.h"
#include "coredcc/scene/scene.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <memory>
#include <string>
#include <vector>
#include <cstdio>
#include <cstring>

using namespace forgedcc;
using namespace forgedcc::render;
using coredcc::Status;
namespace docsolids = rtest::docsolids;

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

coredcc::BlockHandle objectNamed(const coredcc::Library &lib, const char *name)
{
  coredcc::BlockHandle found;
  lib.forEach([&](coredcc::BlockHandle h, const coredcc::Datablock &d) {
    if (d.type() == coredcc::TypeId::of(coredcc::kObjectType) && strcmp(d.name().c_str(), name) == 0) {
      found = h;
    }
  });
  return found;
}

/* An object's place among the scene's evaluated objects, or -1. Places aren't in the scene's order, and a vacant
 * one has a null handle (coredcc's evaluator plan, S3). */
int placeOf(const coredcc::Scene &scene, coredcc::BlockHandle object)
{
  for (int i = 0; i < int(scene.evaluatedObjects().size()); i++) {
    if (object && scene.evaluatedObjects()[i] == object) {
      return i;
    }
  }
  return -1;
}

void testObjects()
{
  Fixture f;
  if (!checkOk(addBox(f.host, "a", 1.0), "adding a") || !f.extract()) {
    return;
  }
  const coredcc::BlockHandle a = objectNamed(*f.host.context().library(), "a");
  CHECK(a && placeOf(*coredcc::activeScene(f.host.context()), a) >= 0);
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

  /* Deleted: its place is vacant (coredcc's evaluator plan, S3) and skipped; b keeps its id. A new object may take
   * the place and gets a new id. */
  coredcc::Context &ctx = f.host.context();
  const coredcc::BlockId idA = ctx.library()->get(a)->id();
  const coredcc::CommandDef *del = ctx.runtime().ext<coredcc::CommandRegistry>().find(coredcc::kDeleteObjectCommand);
  coredcc::PropertyBag in = del->newInputs();
  if (!checkOk(in.set("objects", coredcc::blockList(std::span<const coredcc::BlockId>(&idA, 1))), "the objects") ||
      !checkOk(ctx.executor()->run(ctx, *del, std::move(in)).status(), "deleting a") || !f.extract()) {
    return;
  }
  const coredcc::Scene &scene = *coredcc::activeScene(ctx);
  int vacant = 0;
  for (int i = 0; i < int(scene.evaluatedObjects().size()); i++) {
    vacant += !scene.evaluatedObjects()[i] && !scene.results()[size_t(i)].member ? 1 : 0;
  }
  printf("after a delete: %d places, %d vacant\n", int(scene.evaluatedObjects().size()), vacant);
  CHECK(f.world.objects.size() == 1 && f.world.objects[0].id == 2 && f.world.meshes.size() == 1);
  if (!checkOk(addBox(f.host, "c", 1.0), "adding c") || !f.extract()) {
    return;
  }
  bool b = false, c = false;
  for (const RenderObject &o : f.world.objects) {
    b = b || o.id == 2;
    c = c || (o.id == 3 && f.extractor.objectOf(3) == objectNamed(*ctx.library(), "c"));
  }
  CHECK(f.world.objects.size() == 2 && b && c && f.world.validate().ok());
}

/* Runs `id` with pointer inputs, each a block or null. */
Status runWith(coredcc::Context &ctx, const char *id,
               std::initializer_list<std::pair<const char *, coredcc::BlockHandle>> pointers)
{
  const coredcc::CommandDef *def = ctx.runtime().ext<coredcc::CommandRegistry>().find(id);
  coredcc::PropertyBag in = def->newInputs();
  for (const auto &[name, h] : pointers) {
    CDCC_TRY(in.set(name, h ? coredcc::detail::pointerTo(*ctx.library(), h) : coredcc::PropValue()));
  }
  return ctx.executor()->run(ctx, *def, std::move(in)).status();
}

coredcc::BlockHandle materialNamed(const coredcc::Library &lib, const char *name)
{
  coredcc::BlockHandle found;
  lib.forEach([&](coredcc::BlockHandle h, const coredcc::Datablock &d) {
    if (renderkit::materialOf(lib, h) && strcmp(d.name().c_str(), name) == 0) {
      found = h;
    }
  });
  return found;
}

/* The kit's slots (C3 step 3): the object's beats its data's beats the default; values out of range are drawn
 * clamped and reported; emission in nits is exposed. */
void testMaterials()
{
  Fixture f;
  coredcc::Context &ctx = f.host.context();
  if (!checkOk(addBoxAt(f.host, "a", 1.0, 0.0, 0.0, 0.0), "adding a") ||
      !checkOk(addBoxAt(f.host, "b", 1.0, 3.0, 0.0, 0.0), "adding b") ||
      !checkOk(coredcc::invoke(ctx, "render.material.new(name='Red' baseColor=(1.0, 0.0, 0.0))").status(), "Red") ||
      !checkOk(coredcc::invoke(ctx, "render.material.new(name='Steel' metallic=1.0 roughness=0.2)").status(), "Steel"))
  {
    return;
  }
  const coredcc::Library &lib = *ctx.library();
  const coredcc::BlockHandle red = materialNamed(lib, "Red"), steel = materialNamed(lib, "Steel");
  if (!f.extract()) {
    return;
  }
  const coredcc::Scene *scene = coredcc::activeScene(ctx);
  const coredcc::BlockHandle objA = objectNamed(lib, "a"), objB = objectNamed(lib, "b");
  const int placeA = placeOf(*scene, objA), placeB = placeOf(*scene, objB);
  CHECK(placeA >= 0 && placeB >= 0);
  if (placeA < 0 || placeB < 0) {
    return;
  }
  const coredcc::BlockHandle dataA = scene->results()[size_t(placeA)].data;
  const coredcc::BlockHandle dataB = scene->results()[size_t(placeB)].data;
  /* The drawn object whose source is `object`; the world's order isn't the scene's. */
  auto drawn = [&](coredcc::BlockHandle object) {
    for (const RenderObject &o : f.world.objects) {
      if (o.source == object.computeHash()) {
        return o.material;
      }
    }
    check(false, "the object was drawn", __LINE__);
    return RenderMaterial();
  };
  /* Nothing assigned: C2's fixed material, which is the kit's default. */
  CHECK(drawn(objA).baseColor[0] == 0.8f && drawn(objA).metallic == 0.0f && drawn(objA).roughness == 0.5f);

  /* A's mesh is red; B has nothing; A's own slot then wins with steel; emptied, A's mesh shows through. */
  checkOk(runWith(ctx, renderkit::kAssignMaterialCommand, {{"target", dataA}, {"material", red}}), "Red on a's mesh");
  if (!f.extract()) {
    return;
  }
  CHECK(drawn(objA).baseColor[0] == 1.0f && drawn(objA).baseColor[1] == 0.0f && drawn(objB).baseColor[0] == 0.8f);
  checkOk(runWith(ctx, renderkit::kAssignMaterialCommand, {{"target", objA}, {"material", steel}}), "Steel on a");
  checkOk(runWith(ctx, renderkit::kAssignMaterialCommand, {{"target", dataB}, {"material", red}}), "Red on b's mesh");
  if (!f.extract()) {
    return;
  }
  CHECK(drawn(objA).metallic == 1.0f && std::fabs(drawn(objA).roughness - 0.2f) < 1e-6f && drawn(objB).baseColor[0] == 1.0f);
  checkOk(runWith(ctx, renderkit::kAssignMaterialCommand, {{"target", objA}, {"material", coredcc::BlockHandle()}}),
          "emptying a's slot");
  if (!f.extract()) {
    return;
  }
  CHECK(drawn(objA).baseColor[0] == 1.0f && drawn(objA).metallic == 0.0f);

  /* A value the datapath would never write, put in by hand: drawn as the default, and reported. */
  renderkit::Material *r = const_cast<renderkit::Material *>(renderkit::materialOf(lib, red));
  r->roughness = std::nanf("");
  r->metallic = 2.0f;
  if (!f.extract()) {
    return;
  }
  for (const litestl::util::string &w : f.counts.warnings) {
    printf("warning: %s\n", w.c_str());
  }
  CHECK(drawn(objA).roughness == 0.5f && drawn(objA).metallic == 1.0f && f.counts.warnings.size() == 2);
  CHECK(f.world.validate().ok());
  r->roughness = 0.5f;
  r->metallic = 0.0f;

  /* 1.2 · 2^15 nits at EV100 15 is exactly 1. */
  r->emissionStrength = float(1.2 * 32768.0);
  extract::ExtractOptions options;
  options.exposure = extract::exposureScale(15.0);
  if (!checkOk(f.extractor.extract(ctx, &f.world, &f.counts, options), "extracting, exposed")) {
    return;
  }
  /* The material keeps its nits; the world carries the exposure, which the GPU applies (C4 §6). */
  const double exposed = double(drawn(objA).emission[0]) * double(f.world.shading.exposure);
  printf("emission at EV100 15: %g\n", exposed);
  CHECK(std::fabs(exposed - 1.0) < 1e-5 && f.counts.warnings.size() == 0);
  CHECK(drawn(objA).emission[0] == float(1.2 * 32768.0));
}

} // namespace

namespace {

bool invoked(Fixture &f, const char *text)
{
  return checkOk(coredcc::invoke(f.host.context(), text).status(), text);
}

int warningsNaming(const extract::SceneLights &sl, const char *name)
{
  int n = 0;
  for (const litestl::util::string &w : sl.warnings) {
    n += strstr(w.c_str(), name) != nullptr ? 1 : 0;
  }
  return n;
}

/* The kit's lights (C3 step 4): no sun is no sun and no shadow, the brightest sun wins, 16 points and one
 * environment are drawn and the rest reported, hidden lights don't count, and everything is pre-exposed. */
void testLights()
{
  Fixture f;
  coredcc::Context &ctx = f.host.context();
  const float k = extract::exposureScale(15.0);
  extract::SceneLights sl;
  auto lights = [&]() { return f.extract() && checkOk(extract::extractLights(ctx, k, &sl), "the lights"); };
  if (!checkOk(addBox(f.host, "box", 1.0), "adding the box") || !lights()) {
    return;
  }
  CHECK(!sl.any && sl.warnings.size() == 0 && f.counts.lights == 0);

  char text[160];
  for (int i = 0; i < 17; i++) {
    snprintf(text, sizeof(text), "render.light.newObject(name='P%d' kind='point' location=(%d.0, 0.0, 2.0))", i, i);
    if (!invoked(f, text)) {
      return;
    }
  }
  if (!lights()) {
    return;
  }
  printf("17 points: %d drawn, %d warnings\n", int(sl.lights.points.size()), int(sl.warnings.size()));
  CHECK(sl.any && f.counts.lights == 17 && f.counts.objectsSkipped == 0 && f.world.objects.size() == 1);
  CHECK(sl.lights.points.size() == 16 && sl.warnings.size() == 1 && warningsNaming(sl, "'P16'") == 1);
  CHECK(sl.lights.points[3].position[0] == 3.0 && sl.lights.points[3].position[2] == 2.0);
  CHECK(sl.lights.points[3].intensity == 1000.0f * k);
  /* No sun and no environment: no sunlight, no shadow, a black sky. */
  CHECK(sl.lights.sun.intensity == 0.0f && !sl.lights.sun.shadowed);
  CHECK(sl.lights.environment.color[0] == 0.0f && sl.lights.environment.kind == EnvironmentKind::Constant);

  /* A hidden point doesn't count: the 17th is drawn. */
  checkOk(coredcc::writeFlags(ctx, objectNamed(*ctx.library(), "P0"), coredcc::ObjectFlags::Hidden), "hiding P0");
  if (!lights()) {
    return;
  }
  CHECK(sl.lights.points.size() == 16 && sl.warnings.size() == 0 && sl.lights.points[0].position[0] == 1.0);

  /* Two suns: the brighter is drawn, whichever comes first; the other is named. */
  if (!invoked(f, "render.light.newObject(name='Dim' kind='sun' location=(0.0, 0.0, 10.0))") ||
      !invoked(f, "render.light.newObject(name='Bright' kind='sun' location=(0.0, 0.0, 10.0))"))
  {
    return;
  }
  checkOk(coredcc::setValueUndo(ctx, "lights[\"Dim\"].intensity", coredcc::PropValue::ofFloat(50000.0)), "dimming");
  if (!lights()) {
    return;
  }
  CHECK(sl.lights.sun.intensity == 100000.0f * k && sl.lights.sun.shadowed);
  CHECK(sl.lights.sun.direction[2] == -1.0f && sl.lights.sun.direction[0] == 0.0f);
  CHECK(sl.lights.sun.angle == 0.0f);
  CHECK(sl.warnings.size() == 1 && warningsNaming(sl, "'Dim' was left out for 'Bright'") == 1);

  checkOk(coredcc::setValueUndo(ctx, "lights[\"Bright\"].angle", coredcc::PropValue::ofFloat(0.0093)), "the angle");
  if (!lights()) {
    return;
  }
  CHECK(sl.lights.sun.angle == 0.0093f);

  /* Two environments: the first is drawn. */
  if (!invoked(f, "render.light.newObject(name='Sky' kind='environment')") ||
      !invoked(f, "render.light.newObject(name='Sky2' kind='environment')") || !lights())
  {
    return;
  }
  for (const litestl::util::string &w : sl.warnings) {
    printf("warning: %s\n", w.c_str());
  }
  CHECK(sl.lights.environment.intensity == 5000.0f * k && sl.lights.environment.color[0] == 1.0f);
  CHECK(sl.warnings.size() == 2 && warningsNaming(sl, "'Sky2' was left out for 'Sky'") == 1);
  CHECK(f.counts.lights == 21 && f.world.objects.size() == 1);
}

/* The plan's claim 9: reading the kit's blocks each frame (every object's material, the lights, the camera) for
 * 1,000 objects. Times it after an evaluation; the bound here is loose, for Debug. */
void testReading()
{
  Fixture f;
  coredcc::Context &ctx = f.host.context();
  constexpr int kObjects = 1000;
  if (!invoked(f, "render.material.new(name='Red')") || !invoked(f, "render.camera.newObject(name='Cam')")) {
    return;
  }
  const coredcc::BlockHandle red = materialNamed(*ctx.library(), "Red");
  char text[160];
  for (int i = 0; i < kObjects; i++) {
    snprintf(text, sizeof(text), "render.light.newObject(name='P%d' location=(%d.0, 0.0, 2.0))", i, i);
    if (!invoked(f, text)) {
      return;
    }
  }
  if (!f.extract()) {
    return;
  }
  const coredcc::Scene *scene = coredcc::activeScene(ctx);
  for (int i = 0; i < int(scene->evaluatedObjects().size()); i++) {
    if (!scene->evaluatedObjects()[i]) {
      continue; /* a vacant place */
    }
    checkOk(runWith(ctx, renderkit::kAssignMaterialCommand, {{"target", scene->evaluatedObjects()[i]}, {"material", red}}),
            "assigning");
  }
  if (!f.extract()) {
    return;
  }
  const coredcc::Library &lib = *ctx.library();
  const auto start = std::chrono::steady_clock::now();
  int found = 0;
  extract::SceneLights sl;
  extract::SceneCamera sc;
  constexpr int kRounds = 20;
  for (int round = 0; round < kRounds; round++) {
    for (int i = 0; i < int(scene->evaluatedObjects().size()); i++) {
      found += renderkit::assignedMaterial(lib, scene->evaluatedObjects()[i], scene->results()[size_t(i)].data) ? 1 : 0;
    }
    checkOk(extract::extractLights(ctx, 1.0f, &sl), "the lights");
    checkOk(extract::extractCamera(ctx, &sc), "the camera");
  }
  const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count() / kRounds;
  printf("%d objects: materials, lights and camera read in %.3f ms a frame\n", int(scene->evaluatedObjects().size()),
         ms);
  CHECK(found == kRounds * (kObjects + 1) && sc.found && sl.lights.points.size() == 16);
  CHECK(ms < 50.0);
}

} // namespace

/* Whether point @p p lies on one of face @p row's triangles, as UberTopo tessellates it: in its plane and inside. */
bool onFace(const ubertopo::topo::Complex<double> &k, uint32_t row, const double p[3])
{
  namespace topo = ubertopo::topo;
  topo::Skeleton<double> sk(k);
  topo::FaceTess<double> tess;
  if (!k.faces.live(row) || tess.build(k, topo::FaceRef(row), sk) != topo::TessStatus::Ok) {
    return false;
  }
  for (const ubertopo::geom::Triangle &t : tess.triangles()) {
    double c[3][3];
    for (int i = 0; i < 3; i++) {
      const litestl::math::double3 q = ubertopo::geom::to_double3<double>(tess.corner(t, i));
      c[i][0] = q[0], c[i][1] = q[1], c[i][2] = q[2];
    }
    double u[3], v[3], w[3], n[3];
    for (int a = 0; a < 3; a++) {
      u[a] = c[1][a] - c[0][a], v[a] = c[2][a] - c[0][a], w[a] = p[a] - c[0][a];
    }
    n[0] = u[1] * v[2] - u[2] * v[1], n[1] = u[2] * v[0] - u[0] * v[2], n[2] = u[0] * v[1] - u[1] * v[0];
    const double nn = n[0] * n[0] + n[1] * n[1] + n[2] * n[2];
    if (!(nn > 0.0)) {
      continue;
    }
    const double off = (w[0] * n[0] + w[1] * n[1] + w[2] * n[2]) / std::sqrt(nn);
    /* Barycentric coordinates of w in u, v. */
    const double uu = u[0] * u[0] + u[1] * u[1] + u[2] * u[2], vv = v[0] * v[0] + v[1] * v[1] + v[2] * v[2];
    const double uv = u[0] * v[0] + u[1] * v[1] + u[2] * v[2];
    const double wu = w[0] * u[0] + w[1] * u[1] + w[2] * u[2], wv = w[0] * v[0] + w[1] * v[1] + w[2] * v[2];
    const double d = uu * vv - uv * uv;
    const double b1 = (wu * vv - wv * uv) / d, b2 = (wv * uu - wu * uv) / d;
    if (std::fabs(off) < 1e-6 && b1 >= -1e-9 && b2 >= -1e-9 && b1 + b2 <= 1.0 + 1e-9) {
      return true;
    }
  }
  return false;
}

/* extract_faces: each triangle's three vertices have one number, in the role's range, and it is the row of the face
 * the triangle lies on; for a box, an L and an L with a face left out. */
void testFaces()
{
  struct Case {
    const char *name;
    bool box;
    docsolids::Solid solid;
  };
  const Case cases[] = {{"box", true, {}}, {"L", false, docsolids::lShape()}, {"open L", false, docsolids::lShape(2)}};
  for (const Case &c : cases) {
    Fixture f;
    const Status added = c.box ? addBoxAt(f.host, c.name, 2.0, 1.0, 2.0, 3.0) : docsolids::addPrism(f.host, c.name, c.solid);
    if (!checkOk(added, c.name) || !f.extract() || f.world.meshes.size() != 1) {
      CHECK(false);
      continue;
    }
    const RenderMesh &m = f.world.meshes[0];
    const coredcc::Library &lib = *f.host.context().library();
    const coredcc::BlockHandle data = f.extractor.dataOf(f.world.objects[0].id);
    const auto *block = static_cast<const ubertopo::dcc::ComplexBlock<double> *>(lib.get(data)->clientData());
    const ubertopo::topo::Complex<double> &k = block->complex();
    int agree = 0, inRange = 0, onTheirFace = 0;
    std::vector<int> perFace(k.faces.capacity(), 0);
    CHECK(m.faces.size() == m.vertexCount());
    for (uint32_t t = 0; t < m.triangleCount() && m.faces.size() == m.vertexCount(); t++) {
      const uint32_t a = m.indices[t * 3], b = m.indices[t * 3 + 1], v = m.indices[t * 3 + 2];
      const float n = m.faces[a];
      agree += (m.faces[b] == n && m.faces[v] == n) ? 1 : 0;
      const bool ok = n >= 0.0f && n <= kMaxFaceNumber && n == std::floor(n);
      inRange += ok ? 1 : 0;
      double centre[3];
      for (int i = 0; i < 3; i++) {
        centre[i] = (double(m.positions[a * 3 + i]) + m.positions[b * 3 + i] + m.positions[v * 3 + i]) / 3.0;
      }
      if (ok && onFace(k, uint32_t(n), centre)) {
        onTheirFace++;
        perFace[uint32_t(n)]++;
      }
    }
    int facesSeen = 0;
    for (int n : perFace) {
      facesSeen += n > 0 ? 1 : 0;
    }
    printf("%s: %u triangles; one number %d, in range %d, on their face %d; %d faces of %u live\n", c.name,
           m.triangleCount(), agree, inRange, onTheirFace, facesSeen, k.faces.live_count());
    CHECK(int(m.triangleCount()) == agree && agree == inRange && inRange == onTheirFace);
    CHECK(facesSeen == int(k.faces.live_count()) && f.counts.facesUnnumbered == 0);
  }
}

/* B4 (claim 21): the paths of 10,000 faces, from one cylinder's, at most 20 ms at best. The best of 5, not the
 * median: on a shared CI runner the median was 46 ms where the best was 23 (docs/debugging.md). */
void testFacePaths()
{
  Fixture f;
  if (!checkOk(docsolids::addPrism(f.host, "c", docsolids::cylinder(9998, 1.0, 1.0)), "the cylinder") ||
      !f.extract() || f.world.objects.size() != 1)
  {
    return;
  }
  coredcc::Context &ctx = f.host.context();
  const coredcc::Library &lib = *ctx.library();
  const coredcc::BlockHandle data = f.extractor.dataOf(f.world.objects[0].id);
  std::vector<double> times;
  size_t chars = 0;
  int named = 0;
  for (int run = 0; run < 5; run++) {
    const auto start = std::chrono::steady_clock::now();
    named = 0;
    for (uint32_t n = 0; n < 10000; n++) {
      const std::string p = coredcc::formatRef(ctx.runtime(), f.extractor.faceRef(lib, data, n));
      chars += p.size();
      named += p.size() > 0 ? 1 : 0;
    }
    times.push_back(std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count());
  }
  std::sort(times.begin(), times.end());
  const std::string example = coredcc::formatRef(ctx.runtime(), f.extractor.faceRef(lib, data, 0));
  printf("10,000 face paths (%d named, %zu characters): best %.2f ms, median %.2f ms; for example %s\n", named,
         chars / 5, times[0], times[2], example.c_str());
  CHECK(named == 10000 && times[0] <= 20.0);
  /* The text parses back, and resolves to a face whose weight reads. */
  coredcc::Result<coredcc::StableRef> back = coredcc::parseRef(ctx.runtime(), example);
  CHECK(back.ok());
  if (back.ok()) {
    coredcc::Result<coredcc::ResolvedPath> rp = coredcc::resolve(ctx, *back);
    CHECK(rp.ok());
  }
}

/* Extracting 1,000 boxes, and one sheet of 10,000 quads: the first time, with nothing changed, and after an edit of some
 * meshes. The medians of 5. Then the first time for cylinders of more and more sides, whose ends are single faces. */
void printTimes()
{
  const auto ms = [](auto &&run) {
    const auto start = std::chrono::steady_clock::now();
    run();
    return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
  };
  const auto median = [](std::vector<double> v) {
    std::sort(v.begin(), v.end());
    return v[v.size() / 2];
  };
  for (const bool sheet : {false, true}) {
    Fixture f;
    const int count = sheet ? 1 : 1000, edits = sheet ? 1 : 50;
    for (int i = 0; i < count; i++) {
      const std::string name = "k" + std::to_string(i);
      const Status s = sheet ? docsolids::addPrism(f.host, name.c_str(), docsolids::quadSheet(100))
                             : addBoxAt(f.host, name.c_str(), 0.8, i % 32, i / 32, 0.0);
      if (!checkOk(s, name.c_str())) {
        return;
      }
    }
    f.extract();
    std::vector<double> first, same, edited;
    for (int run = 0; run < 5; run++) {
      /* On the heap: with the fixture's, a second pair is more than the stack holds. */
      const auto other = std::make_unique<extract::Extractor>();
      const auto world = std::make_unique<RenderWorld>();
      first.push_back(ms([&] { checkOk(other->extract(f.host.context(), world.get(), &f.counts), "a new extractor"); }));
    }
    for (int run = 0; run < 5; run++) {
      same.push_back(ms([&] { f.extract(); }));
      for (int i = 0; i < edits; i++) {
        const std::string path = "complexes[\"k" + std::to_string(i) + "\"].faces[2].weight";
        checkOk(coredcc::setValueUndo(f.host.context(), path, coredcc::PropValue::ofFloat(0.1f + 0.05f * float(run))), "a weight");
      }
      edited.push_back(ms([&] { f.extract(); }));
      CHECK(f.counts.meshesBuilt == uint32_t(edits));
    }
    printf("%s: a new extractor %.2f ms, unchanged %.3f ms, after editing %d %.3f ms\n",
           sheet ? "10,000 quads" : "1,000 boxes", median(first), median(same), edits, median(edited));
    fflush(stdout);
  }
  for (const int sides : {250, 500, 1000}) {
    Fixture f;
    if (checkOk(docsolids::addPrism(f.host, "round", docsolids::cylinder(sides, 1.0, 1.0)), "a cylinder")) {
      printf("a cylinder of %d sides: %.1f ms the first time\n", sides, ms([&] { f.extract(); }));
      fflush(stdout);
    }
  }
}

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
  else if (strcmp(which, "reading") == 0) {
    testReading();
  }
  else if (strcmp(which, "lights") == 0) {
    testLights();
  }
  else if (strcmp(which, "materials") == 0) {
    testMaterials();
  }
  else if (strcmp(which, "times") == 0) {
    printTimes();
  }
  else if (strcmp(which, "faces") == 0) {
    testFaces();
  }
  else if (strcmp(which, "face_paths") == 0) {
    testFacePaths();
  }
  else {
    printf("usage: forgedcc_extract_tests mesh|versions|objects|materials|lights|reading|faces|face_paths\n");
    return 1;
  }
  printf(failures == 0 ? "passed\n" : "%d failed\n", failures);
  return failures == 0 ? 0 : 1;
}
