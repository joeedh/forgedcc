#include "bounced_cases.h"

#include <cstdio>
#include <cstring>

namespace bounced {

using gather::RoomLight;

namespace {

/* What a renderer that has never drawn anything draws. */
FrameOutputs fresh(Bench &b, const RenderWorld &world, const FrameSettings &s)
{
  Renderer r(b.dev);
  FrameOutputs f;
  if (rtest::checkOk(r.init(), "a fresh renderer")) {
    RenderCache cache(b.dev);
    f = draw(r, cache, world, s);
  }
  return f;
}

/* The room with a lamp and a block in it whose mesh is its own, @p height m high. */
RenderWorld blockRoom(float height)
{
  RenderWorld w = gather::emptyRoom(RoomLight::Lamp);
  RenderMesh block = w.meshes[0];
  block.id = 900;
  for (int i = 2; i < int(block.positions.size()); i += 3) {
    block.positions[i] *= height;
  }
  block.computeBounds();
  w.meshes.append(block);
  RenderObject o;
  o.id = 900;
  o.mesh = 900;
  o.world = Mat4d::translation({3.0, 3.2, 0.5});
  o.material.baseColor = float3(0.7f, 0.2f, 0.1f);
  w.objects.append(o);
  return w;
}

void unchanged(const FrameOutputs &first, const FrameOutputs &again, const char *what)
{
  const FrameCounts &c = again.counts;
  printf("%s, drawn again: %llu rays, %llu bytes, %u bundles, %u objects written\n", what,
         static_cast<unsigned long long>(c.gatherRays), static_cast<unsigned long long>(c.bytesUploaded),
         c.bundlesEncoded, c.objectsWritten);
  CHECK(first.counts.gatherRays > 0 && first.counts.gatherMilliseconds > 0.0);
  CHECK(c.gatherRays == 0 && c.gatherMilliseconds == 0.0);
  CHECK(c.bytesUploaded == 0 && c.bundlesEncoded == 0 && c.objectsWritten == 0 && c.buffersCreated == 0);
  CHECK(sameBytes(first, again));
}

} // namespace

/* An unchanged frame gathers, writes and encodes nothing. */
void testUnchanged(Bench &b)
{
  const RenderWorld room = blockRoom(1.0f), window = gather::emptyRoom(RoomLight::SkyAndSun);
  for (const RenderWorld *w : {&room, &window}) {
    RenderCache cache(b.dev);
    const FrameSettings s = frameOf(200, 150, true);
    const FrameOutputs first = draw(*b.renderer, cache, *w, s);
    unchanged(first, draw(*b.renderer, cache, *w, s), "a room");
    unchanged(first, draw(*b.renderer, cache, *w, s), "a room");
    /* Off, and on again: the light is still there. */
    FrameSettings off = s;
    off.bouncedLight.on = false;
    CHECK(draw(*b.renderer, cache, *w, off).counts.gatherRays == 0);
    const FrameOutputs again = draw(*b.renderer, cache, *w, s);
    CHECK(again.counts.gatherRays == 0 && sameBytes(first, again));
    /* A document that has forgotten everything gathers again. */
    cache.clear();
    const FrameOutputs cleared = draw(*b.renderer, cache, *w, s);
    CHECK(cleared.counts.gatherRays > 0 && sameBytes(first, cleared));
  }
}

/* Everything that the light depends on makes it gathered again, and gives the picture that another renderer draws of a
 * document it has never seen. */
void testChanges(Bench &b)
{
  Renderer other(b.dev);
  if (!rtest::checkOk(other.init(), "another renderer")) {
    return;
  }
  RenderWorld w = blockRoom(1.0f);
  FrameSettings s = frameOf(200, 150, true);
  RenderCache cache(b.dev);
  FrameOutputs before = draw(*b.renderer, cache, w, s);
  const int block = int(w.objects.size()) - 1;
  const struct {
    const char *what;
    std::function<void()> change;
  } changes[] = {
      {"an object moved", [&] { w.objects[block].world = Mat4d::translation({2.0, 3.4, 0.5}); }},
      {"a lamp moved", [&] { w.lights.points[0].position = double3(1.5, 1.2, 2.4); }},
      {"a lamp's color", [&] { w.lights.points[0].color = float3(1.0f, 0.6f, 0.3f); }},
      {"the camera moved", [&] { w.camera.world.m[12] += 0.3; }},
      {"a base color", [&] { w.objects[block].material.baseColor = float3(0.1f, 0.3f, 0.8f); }},
      {"a glow", [&] { w.objects[block].material.emission = float3(2.0f, 1.0f, 0.5f); }},
      {"an object that casts no shadow", [&] { w.objects[block].castsShadows = false; }},
      {"an object hidden", [&] { w.objects[0].visible = false; }},
      {"the sky", [&] { w.lights.environment.color = float3(0.5f, 0.7f, 1.0f); }},
      {"the sun on", [&] { w.lights.sun.intensity = 3.0f; w.lights.sun.direction = float3(0.2f, 0.3f, 0.9f); }},
      {"the exposure", [&] { w.shading.exposure = 1.5f; }},
      {"a mesh's version",
       [&] {
         RenderMesh &m = w.meshes[int(w.meshes.size()) - 1];
         for (int i = 0; i < int(m.positions.size()); i += 3) {
           m.positions[i] *= 1.5f;
         }
         m.version++;
         m.computeBounds();
       }},
      {"more rays", [&] { s.bouncedLight.rays = 64; }},
      {"the picture's size", [&] { s.width = 170; }},
  };
  for (const auto &c : changes) {
    c.change();
    const FrameOutputs f = draw(*b.renderer, cache, w, s);
    RenderCache unseen(b.dev);
    const bool gathered = f.counts.gatherRays > 0, changed = !sameBytes(f, before);
    const bool right = sameBytes(f, draw(other, unseen, w, s));
    printf("%s: %s, %s, %s\n", c.what, gathered ? "gathered" : "FAILED: not gathered",
           changed ? "another picture" : "FAILED: the same picture",
           right ? "as another renderer's" : "FAILED: not another renderer's");
    rtest::failures += (gathered ? 0 : 1) + (changed ? 0 : 1) + (right ? 0 : 1);
    CHECK(draw(*b.renderer, cache, w, s).counts.gatherRays == 0);
    before = f;
  }
}

/* One renderer, two documents in turn. They differ only in a mesh's points: its id and version are the same, as
 * nothing keeps two documents' meshes from having the same ones. */
void testDocuments(Bench &b)
{
  const RenderWorld one = blockRoom(1.0f), other = blockRoom(1.9f);
  const FrameSettings s = frameOf(200, 150, true);
  const FrameOutputs rightOne = fresh(b, one, s), rightOther = fresh(b, other, s);
  CHECK(!sameBytes(rightOne, rightOther));
  RenderCache first(b.dev), second(b.dev);
  for (int turn = 0; turn < 3; turn++) {
    const bool a = sameBytes(draw(*b.renderer, first, one, s), rightOne);
    const bool c = sameBytes(draw(*b.renderer, second, other, s), rightOther);
    printf("turn %d: A %s, B %s\n", turn, a ? "right" : "WRONG", c ? "right" : "WRONG");
    CHECK(a && c);
  }
  /* A document closed and another opened, whose cache may be at the same address. */
  for (int turn = 0; turn < 4; turn++) {
    auto cache = std::make_unique<RenderCache>(b.dev);
    CHECK(sameBytes(draw(*b.renderer, *cache, turn % 2 == 0 ? one : other, s), turn % 2 == 0 ? rightOne : rightOther));
  }
}

/* One document from two cameras in turn. */
void testViews(Bench &b)
{
  const RenderWorld one = blockRoom(1.0f);
  RenderWorld other = one;
  other.camera.world = gather::emptyRoom(RoomLight::SkyAndSun).camera.world;
  other.camera.world.m[12] += 3.0;
  const FrameSettings s = frameOf(200, 150, true), small = frameOf(90, 131, true);
  const FrameOutputs right[] = {fresh(b, one, s), fresh(b, other, s), fresh(b, one, small)};
  CHECK(!sameBytes(right[0], right[1]));
  RenderCache cache(b.dev);
  for (int turn = 0; turn < 2; turn++) {
    CHECK(sameBytes(draw(*b.renderer, cache, one, s), right[0]));
    CHECK(sameBytes(draw(*b.renderer, cache, other, s), right[1]));
    CHECK(sameBytes(draw(*b.renderer, cache, one, small), right[2]));
  }
}

/* What is refused, and a scene that is too large: drawn without bounced light, and the frame says why. */
void testLimits(Bench &b)
{
  RenderWorld w = gather::emptyRoom(RoomLight::Lamp);
  RenderCache cache(b.dev);
  FrameOutputs f;
  for (const int rays : {0, 3, 257}) {
    FrameSettings s = frameOf(64, 48, true);
    s.bouncedLight.rays = rays;
    const coredcc::Status refused = b.renderer->render(cache, w, s, &f);
    CHECK(!refused.ok());
    printf("%d rays: %s\n", rays, refused.ok() ? "taken" : refused.message());
    s.bouncedLight.on = false; /* checked while it is off, too */
    CHECK(!b.renderer->render(cache, w, s, &f).ok());
  }
  /* 9 million triangles in 100 objects, all without area: one with area, drawn so often, took WARP 4 minutes, and one
   * mesh of them all takes 20 seconds to upload. */
  const FrameSettings on = frameOf(64, 48, true), off = frameOf(64, 48, false);
  const FrameOutputs before = draw(*b.renderer, cache, w, off);
  RenderMesh many = w.meshes[0];
  many.id = 901;
  many.indices.clear();
  while (many.triangleCount() < 90000) {
    for (int k = 0; k < 3; k++) {
      many.indices.append(0u);
    }
  }
  w.meshes.append(many);
  for (uint32_t i = 0; i < 100; i++) {
    RenderObject o = w.objects[0];
    o.id = 901 + i;
    o.mesh = 901;
    o.castsShadows = false; /* or WARP draws them six more times, for the lamp */
    w.objects.append(o);
  }
  CHECK(b.renderer->render(cache, w, on, &f).ok());
  CHECK(f.problems.size() == 1 && strstr(f.problems[0].c_str(), "9000072") != nullptr && f.counts.gatherRays == 0);
  for (const auto &p : f.problems) {
    printf("the frame says: %s\n", p.c_str());
  }
  CHECK(sameBytes(f, before));
}

} // namespace bounced
