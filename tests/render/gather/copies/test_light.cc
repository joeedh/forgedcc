#include "cases.h"

#include "../reference.h"
#include "forgedcc/render/testing/meshes.h"

#include <cmath>

namespace forgedcc::render::gather {

using namespace copies;

namespace {

GatherSettings manyRays()
{
  GatherSettings s;
  s.rays = 256;
  return s;
}

} // namespace

/* All the light, where rays are aimed at glowing copies: the sum shows whether a lamp is weighed right. No single point is
 * judged, since the list of what glows has another order, and so each point other random numbers. */
void testLight()
{
  const struct {
    float radiance;
    int lamps;
  } scenes[] = {{5.0f, 40}, {200.0f, 6}};
  for (const auto &x : scenes) {
    const Mixed m = mixed(x.radiance, x.lamps);
    const Gathered objects = lightOf(worldOf(m, false), 256, manyRays()), shared = lightOf(worldOf(m, true), 256, manyRays());
    const Off o = offBetween(objects, shared);
    print("mixed, 256 rays a point", o);
    CHECK(shared.glowingInCopies == uint64_t(12 * x.lamps) && shared.flatCopies == 0);
    CHECK(o.points > 2000 && o.notBoth <= 2);
    within("all the light", std::fabs(o.all), 0.3);
  }
}

/* Without glowing copies nearly every point is the same. */
void testForest()
{
  Asked a;
  const std::unique_ptr<Model> model = makeModel(a);
  CopyModel speck;
  speck.addMesh(testing::makeBox(5000, float3(0.01f, 0.01f, 0.01f)), {material(float3(0.5f, 0.5f, 0.5f), 0.0f, 0.8f)});
  speck.add(0, Mat4d::translation(double3(0.0, 0.0, -0.5)));
  RenderWorld flat = model->world(false, 1), shared = model->world(true, 1);
  addCopies(&flat, speck, 900000, Mat4d());
  addCopies(&shared, speck, 900000, Mat4d());
  const Off o = offBetween(lightOf(flat, 512), lightOf(shared, 512));
  print("a forest of 400 trees", o);
  CHECK(o.points > 10000 && o.notBoth <= 5);
  within("all the light", std::fabs(o.all), 0.1);
  within("95% of the points", o.most95, 0.5);
}

/* Copies against long path tracing through the scene of objects. The points are compared by their place in the world. */
void testPaths()
{
  const Mixed m = mixed(5.0f);
  const RenderWorld flat = worldOf(m, false), shared = worldOf(m, true);
  const Gathered objects = lightOf(flat, 256), copied = lightOf(shared, 256);
  const Traced traced(flat);
  double apart = 0.0;
  for (int i = 0; i < int(objects.points.size()); i++) {
    const GatherPoint &a = objects.points[i], &b = copied.points[i];
    if (a.triangle >= 0 && b.triangle >= 0) {
      apart = std::fmax(apart, (a.position + objects.centre - b.position - copied.centre).length());
    }
  }
  printf("the points are at most %.3g m apart\n", apart);
  CHECK(apart <= 20.0 * traced.scene().offset());
  const Reference reference(traced.scene(), objects, 11, 4096, true, 8);
  const Judged own = reference.judge(objects), j = reference.judge(copied);
  printf("%d points. Objects: %.2f%% at the median, %.1f%% at 95%%, all light %.4f. Copies: %.2f%%, %.1f%%, %.4f\n", j.places,
         100.0 * own.median, 100.0 * own.most, own.whole, 100.0 * j.median, 100.0 * j.most, j.whole);
  /* At 32 rays a point the scene of objects is off too, so copies may not be much further off. */
  within("copies against paths, median", 100.0 * j.median, 5.0);
  within("  more than with objects", 100.0 * (j.median - own.median), 0.5);
  within("all the light", 100.0 * std::fabs(j.whole - 1.0), 4.0);
  within("  against that with objects", 100.0 * std::fabs(j.whole - own.whole), 0.5);
}

/* More glowing triangles in copies than rays are aimed at, in lamps of the same shape, beside an ordinary glowing box that
 * rays are aimed at. The light stays the same on average. */
void testChance()
{
  const auto lit = [](int pieces) {
    RenderWorld w = worldOf(mixed(5.0f, 40, 300, pieces), true);
    w.meshes.append(testing::makeBox(700, float3(0.3f, 0.3f, 0.3f)));
    RenderObject o = rtest::object(7, 700, Mat4d::translation(double3(0, 0, 4)), float3(0.5f, 0.5f, 0.5f), 0.0f, 0.9f);
    o.material.emission = float3(5.0f, 5.0f, 5.0f);
    w.objects.append(o);
    return lightOf(w, 256, manyRays());
  };
  const Gathered few = lit(1), many = lit(46);
  CHECK(few.glowingInCopies == 40 * 12);
  CHECK(many.glowingInCopies == 40 * 12 * 46 * 46);
  const Off o = offBetween(few, many);
  print("aimed at, and found by chance", o);
  within("all the light", std::fabs(o.all), 1.0);
}

/* The same bytes whatever the number of threads, also where every copy is there twice and every hit is a tie. */
void testThreads()
{
  Mixed twice = mixed(5.0f);
  for (CopyModel *l : {&twice.plain, &twice.lamps}) {
    const std::vector<CopyModel::Copy> once = l->copies;
    l->copies.insert(l->copies.end(), once.begin(), once.end());
  }
  for (const RenderWorld &w : {worldOf(mixed(5.0f), true), worldOf(twice, true)}) {
    GatherSettings s;
    s.threads = 1;
    const Gathered one = lightOf(w, 128, s);
    for (const int threads : {3, 12}) {
      s.threads = threads;
      const Gathered g = lightOf(w, 128, s);
      CHECK(g.hash() == one.hash());
      CHECK(g.counts.rays() == one.counts.rays());
    }
  }
}

} // namespace forgedcc::render::gather
