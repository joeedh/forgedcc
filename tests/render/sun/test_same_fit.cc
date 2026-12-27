/* The fit of the sun's maps gives the same numbers, to the last bit, as the plain one (plain_fit.h). No GPU.
 *
 *   forgedcc_sun_same_tests worlds   the worlds of the other tests, 10,000 objects, copies, and 300 random worlds: one map
 *                                    and four, the points of a wide sun, and directions into the environment */
#include "plain_fit.h"
#include "tile.h"

#include "forgedcc/render/lights/light_points.h"
#include "forgedcc/render/lights/sun_maps.h"
#include "forgedcc/render/lights/view_slice.h"
#include "forgedcc/render/testing/meshes.h"

#include <cmath>
#include <cstdio>
#include <string>

using namespace forgedcc::render;
using namespace sunTests;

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

constexpr uint32_t kMap = 2048, kPicture = 512;

struct Count {
  int fits = 0, split = 0, differ = 0;
};

/* One world's fits, all from one list of boxes as in a frame: the sun's own, with groups and without, @p samples points of a
 * wide sun and as many directions from above. */
Count compareFits(const char *name, RenderWorld w, uint32_t samples)
{
  Count c;
  const ViewMatrices v = viewMatrices(w.camera, kPicture, kPicture);
  w.lights.sun.angle = 0.0873f;
  TriangleGroups groups;
  const FitBoxes boxes = fitBoxesOf(w, v);
  const auto compare = [&](const ShadowView &now, const ShadowView &plain) {
    c.fits++;
    c.split += now.split ? 1 : 0;
    c.differ += sameFit(now, plain) ? 0 : 1;
  };
  for (const SunShadowSplit split : {SunShadowSplit::Never, SunShadowSplit::Auto, SunShadowSplit::Always}) {
    SunSlices slices;
    const ShadowView own = fitSun(w, boxes, v, kMap, split, &groups, &slices);
    compare(own, plainFitSun(w, v, kMap, split, w.lights.sun.direction));
    compare(fitSun(w, v, kMap, split), own);
    for (uint32_t k = 1; k <= samples; k++) {
      const float3 along = sunPlace(w.lights.sun, k);
      ShadowView s = own;
      if (own.split) {
        fitQuarters(&s, slices, boxes, v, kMap, along);
      }
      else {
        s = fitShadowAlong(boxes, kMap, along);
      }
      compare(s, plainFitSun(w, v, kMap, split, along));
    }
  }
  for (uint32_t k = 0; k < samples; k++) {
    const float turn = 2.4f * float(k);
    const float3 along(std::cos(turn) * float(k) * 0.3f, std::sin(turn) * float(k) * 0.3f, -1.0f);
    compare(fitShadowAlong(boxes, kMap, along), plainFitAlong(w, v, kMap, along));
  }
  if (name != nullptr) {
    printf("%s: %d fits, %d split, %d differ\n", name, c.fits, c.split, c.differ);
  }
  CHECK(c.differ == 0);
  return c;
}

/* A box just outside the picture, but within the slices, which are a little wider: the one map leaves it out. */
RenderWorld makeEdge()
{
  RenderWorld w;
  addBox(&w, double3(0, 10, 1), double3(1, 1, 1), float3(0.5f, 0.5f, 0.5f));
  const double left = 11.0 * std::tan(0.4) * (1.0 + 0.5 * kSliceMargin);
  addBox(&w, double3(left + 10.0, 10.5, 1), double3(10.0, 0.5, 1), float3(0.5f, 0.5f, 0.5f));
  look(&w, double3(0, 0, 1), double3(0, 10, 1), 0.8);
  setSun(&w, 30.0, 40.0);
  const ViewMatrices v = viewMatrices(w.camera, kPicture, kPicture);
  Bounds3d box = worldBounds(w.meshes[1].bounds, w.objects[1].world);
  CHECK(!boundsInView(v, box));
  box.min = box.min - v.origin;
  box.max = box.max - v.origin;
  CHECK(ViewSlice(v, w.camera.nearClip, w.camera.farClip).place(box) == ViewSlice::Place::Across);
  return w;
}

/* @p w and its camera 10,000 km from the origin. */
RenderWorld farAway(RenderWorld w)
{
  const Mat4d away = Mat4d::translation(double3(1e7, -3e6, 12.3));
  for (RenderObject &o : w.objects) {
    o.world = away * o.world;
  }
  w.camera.world = away * w.camera.world;
  return w;
}

/* The forest with objects that a fit could get wrong: one that draws a mesh of its own besides its copies, copies that
 * cast nothing, hidden ones, and a mesh without triangles. */
RenderWorld makeOddForest()
{
  RenderWorld w = makeForest(40);
  RenderObject o = w.objects[1];
  o.id = 3;
  o.mesh = 2;
  o.world = Mat4d::translation(double3(30, 20, 0)) * Mat4d::rotation(double3(1, 2, 3), 0.4);
  w.objects.append(o);
  o.id = 4;
  o.world = Mat4d::translation(double3(-60, 0, 90));
  o.castsShadows = false;
  w.objects.append(o);
  o.id = 5;
  o.world = Mat4d::translation(double3(0, 0, 500));
  o.castsShadows = true;
  o.visible = false;
  w.objects.append(o);
  RenderMesh empty = forgedcc::render::testing::makeBox(9, float3(500.0f, 500.0f, 500.0f));
  empty.indices.clear();
  w.meshes.append(empty);
  o.id = 6;
  o.mesh = 9;
  o.placements = 0;
  o.visible = true;
  w.objects.append(o);
  return w;
}

void testWorlds()
{
  TileOptions o;
  o.size = 500.0;
  o.poles = true;
  RenderWorld tile = makeTile(o);
  const char *views[] = {"the tile at the bend", "the tile from above", "all of the tile"};
  for (const View view : {View::Bend, View::Down, View::All}) {
    placeCamera(&tile, o, view);
    compareFits(views[int(view)], tile, 4);
  }
  compareFits("the tower", makeTower(), 4);
  compareFits("the gap", makeGap(), 4);
  compareFits("a box on a plane of 10 km", makePlaneAndBox(10000.0), 4);
  compareFits("10,000 boxes", makeBoxes(10000), 4);
  compareFits("copies", makeForest(100), 4);
  compareFits("the odd forest", makeOddForest(), 4);
  compareFits("copies, far away", farAway(makeForest(40)), 4);
  compareFits("a box beside the picture", makeEdge(), 4);
  RenderWorld none;
  none.camera = tile.camera;
  compareFits("nothing", none, 2);
  /* Straight along the axes, where products are zeros of both signs. */
  RenderWorld level = makePlaneAndBox(100.0);
  for (const float3 along : {float3(0, 0, -1), float3(0, 1, -0.0f), float3(-1, -0.0f, 0), float3(0, 0, 1)}) {
    level.lights.sun.direction = along;
    compareFits("along an axis", level, 2);
  }
  Count all;
  for (uint32_t seed = 1; seed <= 300; seed++) {
    const RenderWorld w = makeMixed(seed);
    const Count c = compareFits(nullptr, seed % 4 == 0 ? farAway(w) : w, 2);
    all.fits += c.fits;
    all.split += c.split;
    all.differ += c.differ;
  }
  printf("300 random worlds: %d fits, %d split, %d differ\n", all.fits, all.split, all.differ);
  CHECK(all.split > 1000 && all.fits - all.split > 1000);
}

} // namespace

int main(int argc, char **argv)
{
  const std::string which = argc > 1 ? argv[1] : "";
  if (which == "worlds") {
    testWorlds();
  }
  else {
    printf("usage: forgedcc_sun_same_tests worlds\n");
    return 1;
  }
  printf(failures ? "%d failed\n" : "passed\n", failures);
  return failures ? 1 : 0;
}
