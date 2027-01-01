/* The sun's split shadow map drawn, on WARP or the hardware adapter, against rays (docs/renderer/shadows.md, "The sun").
 *
 * - tile: 500 m of ground with a road, at a bend with the sun at 10 and at 5 degrees, and from above: hardly a pixel is dark or
 *   lit by mistake, and with one map many are.
 * - scenes: a roof 100 m over the ground, from above it, so that both need their shadows; plates near the camera and ground
 *   from 300 m on, so that a quarter is empty; and trees as copies in one object.
 * - wide: a sun 5 degrees wide in an accumulated frame.
 * - square: a floor with nothing over it and the sun straight above, level and tilted, from several places: it doesn't shadow
 *   itself, with one map or four.
 * - wall: a wall that the sun grazes, with a floor that meets it from inside: the floor's edge doesn't shade it. With a ledge on
 *   the wall, whose shadow stays.
 * - again: maps of other sizes, odd ones too. Frames after the camera, the sun, or the mesh changed are those that a new
 *   cache draws, and a small scene's picture is the same with the split off and at its default.
 * - kept: nothing of a frame's fit is left in the next one, whatever changed in between, also when the next needs maps only for
 *   the environment's light. And each quarter draws the groups of casters that touch it, all of them and no other. */
#include "bench.h"
#include "../cases.h"
#include "plain_fit.h"

#include "../harness.h"

#include "forgedcc/gpu/disk_cache.h"
#include "forgedcc/gpu/loader.h"
#include "forgedcc/render/testing/meshes.h"
#include "forgedcc/render/view.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>

using namespace forgedcc;
using namespace forgedcc::render;
using namespace sunTests;
using rtest::failures;

namespace {

Errors say(const char *what, const Errors &e)
{
  printf("%-34s dark %6.2f %%, leaks %6.2f %%, mean %6.3f %%, visible %6.2f %% of %d pixels\n", what, e.dark, e.leak, e.mean,
         e.visible, e.pixels);
  return e;
}

int maps(const FrameOutputs &o)
{
  int n = 0;
  for (const SunQuarter &q : o.shadow.quarters) {
    n += o.shadow.split && q.valid ? 1 : 0;
  }
  return o.shadow.split ? n : 1;
}

struct Limits {
  double dark, leak, mean;
};
/* The default's picture is within @p limits of the rays; one map's is more than @p worse times farther from them, or, when that
 * is 0, within them too. */
void against(Bench &b, const std::string &name, Scene *s, const Limits &limits, double worse)
{
  b.prepare(s);
  FrameOutputs out;
  const Errors split = say((name + ", split").c_str(), b.errors(*s, b.settings(SunShadowSplit::Auto), &out));
  CHECK(out.shadow.split && int(out.counts.shadowMaps) == maps(out) && split.pixels > 5000);
  CHECK(split.dark < limits.dark && split.leak < limits.leak && split.mean < limits.mean);
  const Errors one = say((name + ", one map").c_str(), b.errors(*s, b.settings(SunShadowSplit::Never), &out));
  CHECK(!out.shadow.split && out.counts.shadowMaps == 1);
  CHECK(worse > 0.0 ? one.mean > worse * split.mean : one.dark < limits.dark && one.leak < limits.leak && one.mean < limits.mean);
}

TileOptions tileOf(double elevation)
{
  TileOptions o;
  o.size = 500.0;
  o.poles = true;
  o.elevation = elevation;
  return o;
}

void testTile(Bench &b)
{
  for (const double elevation : {10.0, 5.0}) {
    const TileOptions o = tileOf(elevation);
    Scene s;
    s.world = makeTile(o);
    placeCamera(&s.world, o, View::Bend);
    const std::string sun = "the bend, sun at " + std::to_string(int(elevation));
    against(b, sun, &s, Limits{0.3, 0.2, 1.0}, 10.0);
    placeCamera(&s.world, o, View::Down);
    against(b, "from above, sun at " + std::to_string(int(elevation)), &s, Limits{0.5, 0.2, 1.4}, 4.0);
  }
}

void testTower(Bench &b)
{
  Scene s;
  s.world = makeTower();
  against(b, "the tower", &s, Limits{0.05, 0.05, 0.07}, 8.0);
}

void testGap(Bench &b)
{
  Scene s;
  s.world = makeGap();
  against(b, "the gap", &s, Limits{0.4, 0.05, 0.05}, 0.0);
  FrameOutputs out;
  b.draw(s.world, b.settings(SunShadowSplit::Auto), &out);
  printf("%d maps for four slices\n", maps(out));
  CHECK(maps(out) < 4);
}

void testCopies(Bench &b)
{
  Scene s;
  s.world = makeForest(60);
  against(b, "copies", &s, Limits{0.2, 0.2, 1.8}, 10.0);
}

void testWide(Bench &b)
{
  constexpr uint32_t kSamples = 16;
  const TileOptions o = tileOf(10.0);
  Scene s;
  s.world = makeTile(o);
  placeCamera(&s.world, o, View::Bend);
  s.world.lights.sun.angle = 0.0873f;
  b.prepare(&s);
  std::vector<float> truth(s.seen.hit.size(), -1.0f);
  eachRow(int(b.size), [&](int y) {
    for (size_t i = size_t(y) * b.size; i < size_t(y + 1) * b.size; i++) {
      float sum = 0.0f;
      for (uint32_t k = 0; k < kSamples && s.seen.hit[i]; k++) {
        sum += s.rays->reaches(s.seen.point[i], s.seen.flat[i], sunPlace(s.world.lights.sun, k)) ? 1.0f : 0.0f;
      }
      truth[i] = s.seen.hit[i] ? sum / float(kSamples) : -1.0f;
    }
  });
  for (const SunShadowSplit split : {SunShadowSplit::Auto, SunShadowSplit::Never}) {
    FrameSettings f = b.settings(split);
    f.accumulate = kSamples;
    FrameOutputs out;
    const std::vector<float> v = visibilityOf(b.radiance(s.world, f, &out), s.open, s.sky);
    const Errors e = say(split == SunShadowSplit::Auto ? "a wide sun, split" : "a wide sun, one map",
                         compare(v, truth, s.seen, s.open, s.sky));
    printf("%u maps for %u samples\n", out.counts.shadowMaps, kSamples);
    CHECK(out.counts.shadowMaps == kSamples * uint32_t(maps(out)));
    CHECK(split == SunShadowSplit::Never ? e.mean > 6.0 : e.mean < 2.0);
  }
}

void testSquare(Bench &b)
{
  /* The casters' slope bias is 0 there, so what is left of the bias has to cover the rounding of the floor's points, which
   * depends on where the camera is. */
  uint32_t id = 1;
  for (const double half : {3.0, 60.0}) {
    for (const double tilt : {0.0, 0.6}) {
      Scene s;
      const Mat4d turn = Mat4d::rotation(double3(1, 0, 0), tilt);
      addObject(&s.world, testing::makePlane(id++, float(half), float(half)), turn, float3(0.4f, 0.4f, 0.4f));
      const double3 down = turn.direction(double3(0, 0, -1));
      s.world.lights.sun.direction = float3(float(down[0]), float(down[1]), float(down[2]));
      s.world.lights.sun.intensity = 1.0f;
      s.world.lights.environment.color = float3(0.0f, 0.0f, 0.0f);
      s.world.camera.nearClip = 0.1;
      s.world.camera.farClip = 1000.0;
      for (const SunShadowSplit split : {SunShadowSplit::Never, SunShadowSplit::Always}) {
        int floor = 0, specks = 0;
        for (const double3 &eye : {double3(1.6, -4.2, 2.4), double3(-3.3, 2.7, 1.3), double3(0.4, -5.1, 6.7), double3(9.1, 7.3, 11.9)}) {
          look(&s.world, turn.direction(eye), turn.direction(double3(0.1, 0.3, 0.0)));
          s.world.lights.sun.shadowed = false;
          const Image open = b.radiance(s.world, b.settings(split));
          s.world.lights.sun.shadowed = true;
          FrameOutputs out;
          const Image shaded = b.radiance(s.world, b.settings(split), &out);
          CHECK(out.shadow.valid && out.shadow.split == (split == SunShadowSplit::Always));
          for (size_t i = 0; i < open.size(); i += 3) {
            floor += open[i] > 0.01f ? 1 : 0;
            specks += std::fabs(open[i] - shaded[i]) > 0.01f * open[i] ? 1 : 0;
          }
        }
        printf("a floor of %.0f m tilted by %.1f, %s: %d of %d pixels shadow themselves\n", 2.0 * half, tilt,
               split == SunShadowSplit::Always ? "split" : "one map", specks, floor);
        CHECK(floor > 100000 && specks == 0);
      }
      b.forget();
    }
  }
}

void testWall(Bench &b)
{
  struct Kind {
    const char *name;
    bool ground, ledge;
    Limits limits;
  };
  /* One map over all of the ground is too coarse for a ledge 0.2 m deep. */
  const Kind kinds[] = {{"a block", false, false, {0.05, 0.02, 0.05}},
                        {"on ground", true, false, {0.05, 0.02, 0.15}},
                        {"with a ledge", true, true, {0.05, 0.15, 0.4}}};
  /* Towards the sun, 5, 2, 11 and 7 degrees off the wall. */
  for (const Kind &k : kinds) {
    for (const double3 &sun : {double3(-98, -12, 85), double3(-98, -4, 85), double3(-98, -25, 85), double3(60, -8, 30)}) {
      Scene s;
      s.world = makeStoreys(k.ground, k.ledge);
      double3 to = sun;
      to.normalize();
      s.world.lights.sun.direction = float3(float(-to[0]), float(-to[1]), float(-to[2]));
      s.world.lights.sun.intensity = float(1.0 / -to[1]);
      b.prepare(&s);
      for (const SunShadowSplit split : {SunShadowSplit::Always, SunShadowSplit::Never}) {
        const bool one = split == SunShadowSplit::Never;
        if (one && k.ledge) {
          continue;
        }
        char name[96];
        snprintf(name, sizeof(name), "%s, sun from %.0f, %.0f, %s", k.name, sun[0], sun[1], one ? "one map" : "split");
        FrameOutputs out;
        const Errors e = say(name, b.errors(s, b.settings(split), &out));
        CHECK(out.shadow.valid && out.shadow.split == !one && e.pixels > 200000);
        CHECK(e.dark < k.limits.dark && e.leak < k.limits.leak && e.mean < k.limits.mean);
      }
    }
  }
}

void testSizes(Bench &b)
{
  const TileOptions o = tileOf(20.0);
  Scene s;
  s.world = makeTile(o);
  placeCamera(&s.world, o, View::Bend);
  b.prepare(&s);
  double last = 100.0;
  for (const uint32_t size : {64u, 511u, 1022u, 4096u}) {
    FrameSettings f = b.settings(SunShadowSplit::Auto);
    f.shadowMapSize = size;
    f.outputs.sunMap = true;
    FrameOutputs out;
    const Errors e = say(("a map of " + std::to_string(size)).c_str(), b.errors(s, f, &out));
    CHECK(out.shadow.split && out.sunMap.width == size && e.mean < last);
    last = e.mean;
  }
  CHECK(last < 0.6);
  /* Too small to divide: one map, whatever is asked. */
  FrameSettings f = b.settings(SunShadowSplit::Always);
  f.shadowMapSize = 16;
  FrameOutputs out;
  b.draw(s.world, f, &out);
  CHECK(!out.shadow.split && out.counts.shadowMaps == 1);
}

bool same(const gpu::Readback &a, const gpu::Readback &b)
{
  return a.data.size() > 0 && a.data.size() == b.data.size() && memcmp(a.data.data(), b.data.data(), a.data.size()) == 0;
}

void testAgain(Renderer &r)
{
  const TileOptions o = tileOf(10.0);
  RenderWorld w = makeTile(o);
  placeCamera(&w, o, View::Bend);
  FrameSettings s;
  s.width = s.height = 256;
  s.shadowMapSize = 1024;
  s.outputs.sunMap = true;
  RenderCache cache(r.device());
  const auto next = [&](const char *what) {
    FrameOutputs out, again;
    RenderCache fresh(r.device());
    if (!rtest::checkOk(r.render(cache, w, s, &out), what) || !rtest::checkOk(r.render(fresh, w, s, &again), what)) {
      return FrameCounts();
    }
    const bool equal = same(out.display, again.display) && same(out.sunMap, again.sunMap);
    printf("%s: %u maps, %u bundles, the same as a new cache's: %s\n", what, out.counts.shadowMaps, out.counts.bundlesEncoded,
           equal ? "yes" : "NO");
    CHECK(equal && out.shadow.split);
    return out.counts;
  };
  next("the first frame");
  CHECK(next("again").bytesUploaded == 0);
  w.camera.world = Mat4d::translation(double3(3, 2, 0)) * w.camera.world;
  CHECK(next("the camera moved").bundlesEncoded == 0);
  w.lights.sun.direction[0] += 0.1f;
  CHECK(next("the sun moved").bundlesEncoded == 0);
  /* The ground right before the camera comes up to it: the nearest surface is found in the edited triangles. */
  RenderMesh &m = w.meshes[0];
  const double3 eye = w.camera.world.point(double3(0, 0, 0)), ahead = w.camera.world.point(double3(0, 0, -6));
  uint32_t nearest = 0;
  double best = 1e30;
  for (uint32_t v = 0; v < m.vertexCount(); v++) {
    const float3 p = m.position(v);
    const double dx = p[0] - ahead[0], dy = p[1] - ahead[1];
    if (dx * dx + dy * dy < best) {
      best = dx * dx + dy * dy;
      nearest = v;
    }
  }
  FrameOutputs before, after;
  rtest::checkOk(r.render(cache, w, s, &before), "before the edit");
  for (int k = 0; k < 3; k++) {
    const double toEye = 0.9 * eye[k] + 0.1 * ahead[k] - (k == 2 ? 0.3 : 0.0);
    m.positions[int(nearest * 3) + k] = float(toEye);
  }
  m.version++;
  m.computeBounds();
  m.changedVertices.clear();
  m.changedVertices.append({nearest, 1});
  next("a vertex moved to the camera");
  rtest::checkOk(r.render(cache, w, s, &after), "after the edit");
  printf("a texel of the first quarter: %g m before, %g m after\n", before.shadow.quarters[0].texelWorld[0],
         after.shadow.quarters[0].texelWorld[0]);
  CHECK(after.shadow.quarters[0].texelWorld[0] < 0.7 * before.shadow.quarters[0].texelWorld[0]);

  /* A small scene keeps its one map and its picture. */
  const RenderWorld small = makePlaneAndBox(3.0);
  FrameOutputs automatic, never, always;
  RenderCache other(r.device());
  rtest::checkOk(r.render(other, small, s, &automatic), "a small scene");
  s.sunShadowSplit = SunShadowSplit::Never;
  rtest::checkOk(r.render(other, small, s, &never), "a small scene with one map");
  s.sunShadowSplit = SunShadowSplit::Always;
  rtest::checkOk(r.render(other, small, s, &always), "a small scene with the split");
  CHECK(!automatic.shadow.split && same(automatic.display, never.display) && same(automatic.sunMap, never.sunMap));
  CHECK(always.shadow.split && !same(always.sunMap, never.sunMap));
}

/* The fits of one renderer's frames against the plain one. */
void testKept(Renderer &r)
{
  FrameSettings s;
  s.width = s.height = 128;
  s.sunShadowSplit = SunShadowSplit::Always;
  RenderWorld w = makeMixed(1);
  std::unique_ptr<RenderCache> cache = std::make_unique<RenderCache>(r.device());
  ShadowView last;
  const auto next = [&](const char *what) {
    for (const SunShadowSplit split : {SunShadowSplit::Never, SunShadowSplit::Always}) {
      s.sunShadowSplit = split;
      FrameOutputs out;
      if (!rtest::checkOk(r.render(*cache, w, s, &out), what)) {
        return;
      }
      const ViewMatrices v = viewMatrices(w.camera, s.width, s.height);
      const bool right = sameFit(out.shadow, plainFitSun(w, v, s.shadowMapSize, split, w.lights.sun.direction));
      const bool changed = !sameFit(out.shadow, last);
      printf("%s, %s: the plain fit: %s, another than before: %s\n", what, split == SunShadowSplit::Always ? "split" : "one map",
             right ? "yes" : "NO", changed ? "yes" : "NO");
      CHECK(right && changed);
      last = out.shadow;
    }
  };
  next("the first frame");
  RenderObject &o = w.objects[1];
  o.visible = o.castsShadows = true;
  o.world = Mat4d::translation(double3(0, 0, 60)) * o.world;
  next("an object moved");
  RenderMesh &m = w.meshes[1];
  for (float &p : m.positions) {
    p *= 3.0f;
  }
  m.computeBounds();
  m.version++;
  next("its mesh edited");
  o.visible = false;
  next("it is hidden");
  w.camera.world = Mat4d::translation(double3(3, 2, 1)) * w.camera.world;
  next("the camera moved");
  w = makeMixed(2);
  cache = std::make_unique<RenderCache>(r.device());
  next("another world");

  /* Most of many casters are over one quarter. */
  w = makeBoxes(2500);
  cache = std::make_unique<RenderCache>(r.device());
  FrameOutputs many;
  if (rtest::checkOk(r.render(*cache, w, s, &many), "many boxes")) {
    uint32_t touching = 0;
    for (const SunQuarter &q : many.shadow.quarters) {
      ViewMatrices cull = viewMatrices(w.camera, s.width, s.height);
      cull.viewProjection = q.viewProjection;
      for (const RenderCache::CastGroup &g : cache->castGroups()) {
        touching += q.valid && boundsInView(cull, g.bounds) ? uint32_t(g.items.size()) : 0;
      }
    }
    printf("2500 boxes: %u casters drawn in %u maps, %u in groups that touch them\n", many.counts.castersDrawn,
           many.counts.shadowMaps, touching);
    CHECK(many.counts.castersDrawn == touching && touching > 2300 && touching < 5000 && many.counts.shadowMaps > 1);
  }

  /* Its matrices aren't told, so its picture is compared with that of a renderer that has drawn nothing else. */
  w = makeMixed(3);
  w.lights.sun.shadowed = false;
  s.accumulate = 8;
  s.environmentShadows = true;
  FrameOutputs out, first, without;
  Renderer other(r.device());
  RenderCache its(r.device()), another(r.device()), third(r.device());
  if (!rtest::checkOk(other.init(), "another renderer") ||
      !rtest::checkOk(r.render(another, w, s, &out), "the environment's light") ||
      !rtest::checkOk(other.render(its, w, s, &first), "the same by another renderer"))
  {
    return;
  }
  s.environmentShadows = false;
  rtest::checkOk(r.render(third, w, s, &without), "without its shadows");
  printf("the environment's light: the same by a new renderer: %s, with shadows: %s\n", same(out.display, first.display) ? "yes" : "NO",
         same(out.display, without.display) ? "NO" : "yes");
  CHECK(!out.shadow.valid && same(out.display, first.display) && !same(out.display, without.display));
  CHECK(out.counts.shadowMaps == s.accumulate);
}

} // namespace

int main(int argc, char **argv)
{
  return rtest::runRendererCases<Renderer>(argc, argv, failures, [&](Renderer &r, const std::string &which) {
    Bench b(r, 512);
    if (which == "tile") {
      testTile(b);
    }
    else if (which == "scenes") {
      testTower(b);
      testGap(b);
      testCopies(b);
    }
    else if (which == "wide") {
      b.size = 256;
      testWide(b);
    }
    else if (which == "square") {
      testSquare(b);
    }
    else if (which == "wall") {
      testWall(b);
    }
    else if (which == "again") {
      testSizes(b);
      testAgain(r);
    }
    else if (which == "kept") {
      testKept(r);
    }
    else {
      printf("usage: forgedcc_sun_tests tile|scenes|wide|square|wall|again|kept [warp|hardware]\n");
      return false;
    }
    return true;
  });
}
