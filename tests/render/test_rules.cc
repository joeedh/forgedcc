/* The renderer's rules on WARP or the hardware adapter (C2 step 8, docs/plans/2026-12-01-c2-offscreen-pbr.md,
 * "Steps", 8). Each case draws the main scene, changes one thing, and draws it again with the same cache. It
 * checks what the second frame wrote and re-encodes, and that its image is the one a new cache draws of the
 * changed world, byte for byte. The process's uncaptured errors are checked at the end (test_renderer.cc). */
#include "test_rules.h"

#include "forgedcc/render/testing/meshes.h"
#include "harness.h"
#include "scene.h"

#include <cstdio>
#include <cstring>

using namespace forgedcc;
using namespace forgedcc::render;

namespace rtest {

namespace {

constexpr uint32_t kFrame = 128;

FrameSettings settings(bool ids = false)
{
  FrameSettings s;
  s.width = s.height = kFrame;
  s.outputs.id = ids;
  return s;
}

bool draw(Renderer &r, RenderCache &cache, const RenderWorld &w, const FrameSettings &s, FrameOutputs *out)
{
  return checkOk(r.render(cache, w, s, out), "rendering");
}

/* Whether @p out's images are byte for byte those a new cache draws of @p w. */
bool asNew(Renderer &r, const RenderWorld &w, const FrameSettings &s, const FrameOutputs &out)
{
  RenderCache fresh(r.device());
  FrameOutputs again;
  if (!draw(r, fresh, w, s, &again)) {
    return false;
  }
  auto same = [](const gpu::Readback &a, const gpu::Readback &b) {
    return a.data.size() == b.data.size() && memcmp(a.data.data(), b.data.data(), a.data.size()) == 0;
  };
  return same(out.display, again.display) && same(out.toneMapped, again.toneMapped) && same(out.id, again.id);
}

void print(const char *what, const FrameCounts &c)
{
  printf("%s: written %u objects, %u meshes, %llu bytes; %u lists (%u culled), %u bundles encoded; %u objects drawn\n",
         what, c.objectsWritten, c.meshesUploaded, (unsigned long long)c.bytesUploaded, c.lists, c.listsCulled,
         c.bundlesEncoded, c.objectsDrawn);
}

int objectIndex(const RenderWorld &w, uint32_t id)
{
  for (int i = 0; i < int(w.objects.size()); i++) {
    if (w.objects[i].id == id) {
      return i;
    }
  }
  return -1;
}

/* A shader whose text isn't Slang: its program fails, and its objects draw with the fixed material. */
int32_t failingShader(RenderWorld &w)
{
  RenderShader sh;
  sh.source = "this isn't Slang";
  w.shaders.append(sh);
  return int32_t(w.shaders.size()) - 1;
}

bool idShown(const gpu::Readback &ids, uint32_t id)
{
  for (size_t i = 0; i + 4 <= ids.data.size(); i += 4) {
    uint32_t v;
    memcpy(&v, &ids.data[int(i)], 4);
    if (v == id) {
      return true;
    }
  }
  return false;
}

void testUnchanged(Renderer &r)
{
  const RenderWorld w = makeScene();
  RenderCache cache(r.device());
  FrameOutputs first, second;
  if (!draw(r, cache, w, settings(), &first) || !draw(r, cache, w, settings(), &second)) {
    return;
  }
  print("first", first.counts);
  print("second", second.counts);
  CHECK(first.counts.bundlesEncoded == 1 && first.counts.objectsWritten == 4 && first.counts.meshesUploaded == 3);
  CHECK(second.counts.bundlesEncoded == 0 && second.counts.objectsWritten == 0 && second.counts.meshesUploaded == 0 &&
        second.counts.bytesUploaded == 0);
  CHECK(second.counts.objectsDrawn == 4 && second.problems.size() == 0);
  CHECK(asNew(r, w, settings(), second));
}

void testMove(Renderer &r)
{
  RenderWorld w = makeScene();
  RenderCache cache(r.device());
  FrameOutputs first, second;
  if (!draw(r, cache, w, settings(), &first)) {
    return;
  }
  RenderObject &box = w.objects[objectIndex(w, 2)];
  box.world = Mat4d::translation(double3(0.3, 0.2, 0.0)) * box.world;
  if (!draw(r, cache, w, settings(), &second)) {
    return;
  }
  print("moved", second.counts);
  CHECK(second.counts.objectsWritten == 1 && second.counts.bytesUploaded == sizeof(GpuObject));
  CHECK(second.counts.bundlesEncoded == 0);
  CHECK(asNew(r, w, settings(), second));
}

void testCamera(Renderer &r)
{
  RenderWorld w = makeScene();
  RenderCache cache(r.device());
  FrameOutputs first, turned, moved;
  if (!draw(r, cache, w, settings(), &first)) {
    return;
  }
  /* Turned about its own position: the origin stays, so no object changes; only the view does. */
  const double3 eye = w.camera.world.point(double3(0, 0, 0));
  w.camera.world = lookAt(eye, double3(0.5, 0.7, 1.0), double3(0, 0, 1));
  if (!draw(r, cache, w, settings(), &turned)) {
    return;
  }
  print("turned", turned.counts);
  CHECK(turned.counts.objectsWritten == 0 && turned.counts.bytesUploaded == sizeof(GpuView));
  CHECK(turned.counts.bundlesEncoded == 0);
  CHECK(asNew(r, w, settings(), turned));
  /* Moved: every object is relative to the new origin. */
  w.camera.world = lookAt(eye + double3(0.4, -0.3, 0.2), double3(0.5, 0.7, 1.0), double3(0, 0, 1));
  if (!draw(r, cache, w, settings(), &moved)) {
    return;
  }
  print("moved", moved.counts);
  CHECK(moved.counts.objectsWritten == 4 && moved.counts.bundlesEncoded == 0);
  CHECK(asNew(r, w, settings(), moved));
  /* Looking straight up, away from everything: the list is culled whole, and only the sky is drawn. */
  FrameOutputs up;
  const double3 at = w.camera.world.point(double3(0, 0, 0));
  w.camera.world = lookAt(at, at + double3(0, 0, 1), double3(0, 1, 0));
  if (!draw(r, cache, w, settings(), &up)) {
    return;
  }
  print("up", up.counts);
  CHECK(up.counts.listsCulled == 1 && up.counts.objectsDrawn == 0 && up.counts.bundlesEncoded == 0);
  CHECK(asNew(r, w, settings(), up));
}

void testMesh(Renderer &r)
{
  RenderWorld w = makeScene();
  RenderCache cache(r.device());
  FrameOutputs first, edited, grown;
  if (!draw(r, cache, w, settings(), &first)) {
    return;
  }
  /* Edited in place: 100 vertices of the sphere pushed out by 2%, and only they are sent. */
  RenderMesh *sphere = nullptr;
  for (RenderMesh &m : w.meshes) {
    sphere = m.id == 3 ? &m : sphere;
  }
  for (int i = 0; i < 300; i++) {
    sphere->positions[i] *= 1.02f;
  }
  sphere->computeBounds();
  sphere->changedVertices.append({0, 100});
  sphere->version++;
  CHECK(w.validate().ok());
  if (!draw(r, cache, w, settings(), &edited)) {
    return;
  }
  print("edited", edited.counts);
  CHECK(edited.counts.meshesUploaded == 1 && edited.counts.bytesUploaded == 100 * 12 * 2);
  CHECK(edited.counts.bundlesEncoded == 0);
  CHECK(asNew(r, w, settings(), edited));
  /* Grown: a finer sphere under the same id needs larger buffers, so its list is encoded again. */
  RenderMesh finer = testing::makeUvSphere(3, 1.0f, 64, 32);
  finer.version = sphere->version + 1;
  *sphere = static_cast<RenderMesh &&>(finer);
  if (!draw(r, cache, w, settings(), &grown)) {
    return;
  }
  print("grown", grown.counts);
  CHECK(grown.counts.meshesUploaded == 1 && grown.counts.bundlesEncoded == 1);
  CHECK(asNew(r, w, settings(), grown));
  /* Grown in vertices only: three more, which the last triangle now uses. The index count is the same, but
   * the buffers are new, so the list must be encoded again; a bundle with the old ones fails the submit. */
  FrameOutputs regrown;
  const uint32_t n = sphere->vertexCount();
  const uint32_t last = uint32_t(sphere->indices.size()) - 3;
  for (int k = 0; k < 3; k++) {
    const uint32_t v = sphere->indices[int(last) + k];
    for (int c = 0; c < 3; c++) {
      sphere->positions.append(sphere->positions[int(v * 3 + c)]);
      sphere->normals.append(sphere->normals[int(v * 3 + c)]);
    }
    sphere->indices[int(last) + k] = n + k;
  }
  sphere->version++;
  CHECK(w.validate().ok());
  if (!draw(r, cache, w, settings(), &regrown)) {
    return;
  }
  print("regrown", regrown.counts);
  CHECK(regrown.counts.meshesUploaded == 1 && regrown.counts.bundlesEncoded == 1);
  CHECK(asNew(r, w, settings(), regrown));
}

void testMembership(Renderer &r)
{
  /* Two lists: the metal box under a program that failed, drawn as the fixed material. */
  RenderWorld w = makeScene();
  w.objects[objectIndex(w, 4)].material.shader = failingShader(w);
  RenderCache cache(r.device());
  FrameOutputs first, added, removed;
  if (!draw(r, cache, w, settings(true), &first)) {
    return;
  }
  CHECK(first.counts.lists == 2 && first.counts.programsFailed == 1 && first.problems.size() == 1);
  if (first.problems.size() == 1) {
    printf("first: \"%s\"\n", first.problems[0].c_str());
  }
  /* Added to the fixed material's list: its prepass and main bundles are encoded again, not the other's. */
  w.objects.append(object(7, 2, Mat4d::translation(double3(1.2, -2.2, 0.4)) * Mat4d::scaling(double3(0.4, 0.4, 0.4)),
                          float3(0.2f, 0.7f, 0.3f), 0.0f, 0.5f));
  if (!draw(r, cache, w, settings(true), &added)) {
    return;
  }
  print("added", added.counts);
  CHECK(added.counts.bundlesEncoded == 2 && added.counts.objectsWritten == 1);
  CHECK(idShown(added.id, 7) && idShown(added.id, 2));
  CHECK(asNew(r, w, settings(true), added));
  /* Removed: the same list again; its id is gone from the image, and the new one's stays. */
  w.objects.remove_at(objectIndex(w, 2));
  if (!draw(r, cache, w, settings(true), &removed)) {
    return;
  }
  print("removed", removed.counts);
  CHECK(removed.counts.bundlesEncoded == 2 && removed.counts.objectsWritten == 0);
  CHECK(!idShown(removed.id, 2) && idShown(removed.id, 7) && idShown(removed.id, 4));
  bool listed7 = false, listed2 = false;
  for (const IdEntry &e : removed.ids) {
    listed7 = listed7 || (e.id == 7 && e.source == 1007);
    listed2 = listed2 || e.id == 2;
  }
  CHECK(listed7 && !listed2);
  CHECK(asNew(r, w, settings(true), removed));
}

void testGrow(Renderer &r)
{
  RenderWorld w = makeScene();
  w.objects[objectIndex(w, 4)].material.shader = failingShader(w);
  RenderCache cache(r.device());
  FrameOutputs first, grown;
  if (!draw(r, cache, w, settings(), &first)) {
    return;
  }
  /* 70 more objects pass the buffer's first 64 slots: a new buffer, so every list is encoded again. */
  for (uint32_t i = 0; i < 70; i++) {
    const double x = -4.0 + (i % 10) * 0.8, y = 4.0 + (i / 10) * 0.8;
    w.objects.append(object(100 + i, 2, Mat4d::translation(double3(x, y, 0.1)) * Mat4d::scaling(double3(0.1, 0.1, 0.1)),
                            float3(0.3f, 0.3f, 0.8f), 0.0f, 0.5f));
  }
  if (!draw(r, cache, w, settings(), &grown)) {
    return;
  }
  print("grown", grown.counts);
  CHECK(grown.counts.lists == 2 && grown.counts.bundlesEncoded == 2 && grown.counts.objectsWritten == 74);
  CHECK(asNew(r, w, settings(), grown));
}

void testProgram(Renderer &r)
{
  RenderWorld w = makeScene();
  w.objects[objectIndex(w, 2)].material.shader = failingShader(w);
  RenderCache cache(r.device());
  FrameOutputs out, again;
  if (!draw(r, cache, w, settings(), &out)) {
    return;
  }
  print("failed program", out.counts);
  CHECK(out.counts.programsFailed == 1 && out.counts.programsPending == 0 && out.problems.size() == 1);
  CHECK(out.counts.programsCompiled == 1);
  if (out.problems.size() == 1) {
    printf("problem: \"%s\"\n", out.problems[0].c_str());
    CHECK(strstr(out.problems[0].c_str(), "A material's program failed") != nullptr);
  }
  /* The failure is kept by its text: the next frame doesn't compile it again. */
  if (!draw(r, cache, w, settings(), &again)) {
    return;
  }
  CHECK(again.counts.programsCompiled == 0 && again.counts.programsFailed == 1);
  /* Drawn with the fixed material, the rest unchanged: the image of the world with the box on the fixed one. */
  RenderWorld fixed = w;
  fixed.objects[objectIndex(fixed, 2)].material.shader = -1;
  CHECK(asNew(r, fixed, settings(), out));
}

void testDestroy(Renderer &r)
{
  RenderWorld w = makeScene();
  RenderCache cache(r.device());
  FrameOutputs first, after;
  if (!draw(r, cache, w, settings(), &first)) {
    return;
  }
  /* The sphere and its mesh go: the mesh's buffers are destroyed, and its list is encoded without it. The
   * frame's submit would fail if a bundle still used them. */
  w.objects.remove_at(objectIndex(w, kSphere));
  for (int i = 0; i < int(w.meshes.size()); i++) {
    if (w.meshes[i].id == 3) {
      w.meshes.remove_at(i);
      break;
    }
  }
  if (!draw(r, cache, w, settings(), &after)) {
    return;
  }
  print("destroyed", after.counts);
  CHECK(after.counts.bundlesEncoded == 1 && after.counts.objectsDrawn == 3);
  CHECK(cache.mesh(3) == nullptr);
  CHECK(asNew(r, w, settings(), after));
}

} // namespace

bool runRulesCase(const char *which, Renderer &r)
{
  struct Case {
    const char *name;
    void (*run)(Renderer &);
  };
  static const Case kCases[] = {{"rules_unchanged", testUnchanged}, {"rules_move", testMove},
                                {"rules_camera", testCamera},       {"rules_mesh", testMesh},
                                {"rules_membership", testMembership}, {"rules_grow", testGrow},
                                {"rules_program", testProgram},     {"rules_destroy", testDestroy}};
  for (const Case &c : kCases) {
    if (strcmp(which, c.name) == 0) {
      c.run(r);
      return true;
    }
  }
  return false;
}

} // namespace rtest
