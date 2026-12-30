#include "gather_cases.h"

#include "forgedcc/render/gather/material.h"
#include "forgedcc/render/testing/meshes.h"

namespace forgedcc::render::gather {

/* Trees are kept while the drawn triangles stay, and what is kept never shows in the light. */
void testKept()
{
  LightGatherer gatherer;
  const auto same = [&](const RenderWorld &w, int built, int line) {
    Gathered g;
    check(gatherer.gather(w, GatherSettings(), 128, 96, &g).ok(), "gathered", line);
    check(g.hash() == gathered(w, 128, 96).hash(), "the same light as from a new gatherer", line);
    if (gatherer.treesBuilt() != built) {
      printf("FAILED (line %d): %d trees built, not %d\n", line, gatherer.treesBuilt(), built);
      failures++;
    }
  };
  RenderWorld a = emptyRoom(RoomLight::SkyAndSun);
  same(a, 1, __LINE__);
  same(a, 1, __LINE__);
  /* Nothing here moves a triangle. */
  a.objects[1].material.baseColor = float3(0.9f, 0.1f, 0.1f);
  a.objects[2].material.emission = float3(0.5f, 0.1f, 0.1f);
  a.lights.sun.intensity = 5.0f;
  a.camera.fovY *= 0.8;
  same(a, 1, __LINE__);
  a.objects[3].castsShadows = false;
  same(a, 1, __LINE__);

  /* Hidden, moved, and another version of a mesh: each is another tree. */
  RenderWorld b = a;
  b.objects[2].visible = false;
  same(b, 2, __LINE__);
  same(a, 2, __LINE__);
  same(b, 2, __LINE__);
  same(a, 2, __LINE__);
  RenderWorld c = a;
  c.objects[2].world = Mat4d::translation(double3(0.1, 0.0, 0.0)) * c.objects[2].world;
  same(c, 3, __LINE__);
  /* `a` was used after `b`, so `b`'s tree made way. */
  same(a, 3, __LINE__);
  same(b, 4, __LINE__);
  c = b;
  for (float &p : c.meshes[0].positions) {
    p *= 0.99f;
  }
  c.meshes[0].version++;
  same(c, 5, __LINE__);

  /* Environment pictures: one replaced by another, and by a color. */
  RenderWorld sky = emptyRoom(RoomLight::Sky);
  const auto picture = [&](float bright) {
    Environment &e = sky.lights.environment;
    e.kind = EnvironmentKind::Image;
    e.width = 16;
    e.height = 8;
    e.image.clear();
    for (int i = 0; i < 16 * 8 * 3; i++) {
      e.image.append(i == 40 ? bright : 0.5f);
    }
  };
  picture(5.0f);
  same(sky, 6, __LINE__);
  picture(50.0f);
  same(sky, 6, __LINE__);
  sky.lights.environment = Environment();
  same(sky, 6, __LINE__);
  gatherer.clear();
  same(sky, 7, __LINE__);
}

/* The same bytes whatever the number of threads. */
void testThreads()
{
  RenderWorld picture = emptyRoom(RoomLight::SkyAndSun);
  picture.lights.sun.angle = 0.1f;
  Environment &e = picture.lights.environment;
  e.kind = EnvironmentKind::Image;
  e.width = 32;
  e.height = 16;
  for (int i = 0; i < 32 * 16 * 3; i++) {
    e.image.append(i % 97 == 0 ? 30.0f : 0.3f);
  }
  const RenderWorld worlds[] = {picture, emptyRoom(RoomLight::Panel, 0.6, 0.01), manyLamps(),
                                furnishedHouse(30000, HouseLight::SunAndSixLamps), roomsFromAbove(0.05), thousandBoxes()};
  /* 12 threads and 5, by turns. */
  int threads = 12;
  for (const RenderWorld &w : worlds) {
    GatherSettings s;
    s.threads = 1;
    const Gathered one = gathered(w, 192, 192, s);
    s.threads = threads;
    const Gathered g = gathered(w, 192, 192, s);
    CHECK(g.hash() == one.hash());
    CHECK(g.counts.rays() == one.counts.rays());
    threads = 17 - threads;
  }
}

/* What is refused, what gets a warning, and a world with nothing in it. */
void testLimits()
{
  const RenderWorld room = emptyRoom(RoomLight::Lamp);
  LightGatherer gatherer;
  Gathered g;
  const auto refused = [&](void (*change)(GatherSettings &), uint32_t width) {
    GatherSettings s;
    change(s);
    return gatherer.gather(room, s, width, 64, &g).code() == coredcc::StatusCode::InvalidArgument;
  };
  CHECK(refused([](GatherSettings &s) { s.rays = 3; }, 64));
  CHECK(refused([](GatherSettings &s) { s.rays = 257; }, 64));
  CHECK(refused([](GatherSettings &s) { s.threads = 0; }, 64));
  CHECK(refused([](GatherSettings &s) { s.threads = 13; }, 64));
  CHECK(refused([](GatherSettings &) {}, 0));
  CHECK(refused([](GatherSettings &s) { s.step = 1; s.rays = 256; }, 1u << 20));
  CHECK(!refused([](GatherSettings &s) { s.rays = 4; }, 64));
  CHECK(!refused([](GatherSettings &s) { s.rays = 256; s.threads = 12; }, 64));

  /* A mesh of a million triangles, drawn nine times. Nothing is built from it. */
  Maker m;
  const uint64_t mesh = m.add(testing::makeUvSphere(1, 1.0f, 1000, 501));
  for (int i = 0; i < 9; i++) {
    m.put(mesh, Mat4d::translation(double3(3.0 * i, 0.0, 0.0)), kGrey);
  }
  m.look({12.0, -20.0, 0.0}, {12.0, 0.0, 0.0}, 1.0);
  RenderWorld heavy = m.done();
  const int built = gatherer.treesBuilt();
  CHECK(visibleTriangles(heavy, MeshIndex(heavy)) == 9000000);
  CHECK(gatherer.gather(heavy, GatherSettings(), 64, 64, &g).ok());
  CHECK(g.points.size() == 0 && g.light.size() == 0 && gatherer.treesBuilt() == built);
  CHECK(strstr(g.warning.c_str(), "9000000") != nullptr && strstr(g.warning.c_str(), "8000000") != nullptr);
  printf("the warning: %s\n", g.warning.c_str());
  /* Hidden objects don't count: eight millions are not too many. */
  heavy.objects[0].visible = false;
  CHECK(visibleTriangles(heavy, MeshIndex(heavy)) == kMostTriangles);

  RenderWorld nothing = room;
  for (RenderObject &o : nothing.objects) {
    o.visible = false;
  }
  CHECK(gatherer.gather(nothing, GatherSettings(), 64, 64, &g).ok());
  CHECK(g.warning.size() == 0 && g.points.size() == 256 && g.light.size() == 256 && g.links.size() == 256);
  CHECK(g.counts.points == 0 && lightAt(g, 0) == 0.0 && g.points[0].triangle == -1);

  /* The one place that knows an object's materials. */
  const RenderObject &o = room.objects[2];
  CHECK(&materialOfTriangle(room, o.material, o.partMaterials, *room.findMesh(o.mesh), 5) == &o.material);
  RenderMaterial odd;
  odd.baseColor = float3(2.0f, -1.0f, 0.5f);
  const Surface s = surfaceOf(room, NetworkColors(room), odd);
  CHECK(s.reflects[0] == 1.0f && s.reflects[1] == 0.0f && s.reflects[2] == 0.5f);
}

} // namespace forgedcc::render::gather
