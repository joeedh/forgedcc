#include "cases.h"

#include "forgedcc/render/testing/meshes.h"

#include <cmath>
#include <cstring>

namespace forgedcc::render::gather {

using namespace copies;

namespace {

/* That @p w is refused with a warning that has @p words in it, and that nothing is built. */
void refused(const RenderWorld &w, std::initializer_list<const char *> words, int line)
{
  LightGatherer gatherer;
  Gathered g;
  rtest::check(gatherer.gather(w, GatherSettings(), 64, 64, &g).ok(), "no error", line);
  printf("the warning: %s\n", g.warning.c_str());
  for (const char *word : words) {
    rtest::check(strstr(g.warning.c_str(), word) != nullptr, word, line);
  }
  rtest::check(g.light.size() == 0 && gatherer.treesBuilt() == 0 && gatherer.copyTreesBuilt() == 0, "nothing is built", line);
}

} // namespace

/* Too many triangles, too many because of a cut, and too many copies. */
void testLimits()
{
  CopyModel model;
  RenderMesh heavy = testing::makeBox(50, float3(0.5f, 0.5f, 0.5f));
  while (heavy.triangleCount() < 5000000) {
    for (int k = 0; k < 3; k++) {
      heavy.indices.append(0u);
    }
  }
  const RenderMaterial grey = material(float3(0.5f, 0.5f, 0.5f), 0.0f, 0.8f);
  model.addMesh(heavy, {grey});
  for (int i = 0; i < 10; i++) {
    model.add(0, Mat4d::translation(double3(2.0 * i, 0, 0)));
  }
  RenderWorld w = copies::floorWorld(false);
  addCopies(&w, model, 60, Mat4d());
  const uint64_t floor = visibleTriangles(w, MeshIndex(w));
  /* The mesh counts once however many copies there are, and once more for an object of its own. */
  CHECK(tracedTriangles(w, MeshIndex(w)) == floor + 5000000);
  RenderObject own = rtest::object(61, 50, Mat4d(), float3(0.5f, 0.5f, 0.5f), 0.0f, 0.9f);
  w.objects.append(own);
  CHECK(tracedTriangles(w, MeshIndex(w)) == floor + 10000000);
  char count[32];
  snprintf(count, sizeof(count), "%llu", static_cast<unsigned long long>(floor + 10000000));
  refused(w, {count, "8000000", "its objects have"}, __LINE__);
  w.whole = w.bounds();
  w.wholeTriangles = 6000000;
  refused(w, {count, "8000000", "because of the cut"}, __LINE__);
  w.wholeTriangles = 9000000;
  refused(w, {count, "8000000", "its objects have"}, __LINE__);
  w.objects.last().visible = false;
  CHECK(tracedTriangles(w, MeshIndex(w)) == floor + 5000000);

  /* Three objects that share one list. */
  CopyModel many;
  many.addMesh(testing::makeBox(51, float3(0.5f, 0.5f, 0.5f)), {grey});
  for (int i = 0; i < 400000; i++) {
    many.add(0, Mat4d::translation(double3(2.0 * (i % 1000), 2.0 * (i / 1000), 0)));
  }
  RenderWorld shared = copies::floorWorld(false);
  addCopies(&shared, many, 70, Mat4d());
  const RenderObject first = shared.objects.last();
  for (uint32_t i = 1; i < 3; i++) {
    RenderObject o = first;
    o.id = 70 + i;
    o.world = Mat4d::translation(double3(3000.0 * i, 0, 0));
    shared.objects.append(o);
  }
  CHECK(shared.validate().ok());
  refused(shared, {"1200000 copies", "1048576"}, __LINE__);
}

/* Copies that their own transform flattens, straight or turned, or that their object's does, are left out and counted. */
void testFlat()
{
  const Mixed m = mixed(5.0f);
  const RenderWorld without = worldOf(m, true);
  CopyModel sheets = m.plain;
  sheets.copies.clear();
  const Mat4d turned = Mat4d::rotation(double3(1, 2, 3), 1.0);
  const Mat4d flat = Mat4d::scaling(double3(1, 1, 0));
  for (int i = 0; i < 20; i++) {
    const Mat4d at = Mat4d::translation(double3(i - 10.0, 0.0, 2.5));
    sheets.add(i % 2, i < 10 ? at * flat : at * turned * flat * Mat4d::rotation(double3(i, 1, 0), 1.0));
  }
  RenderWorld with = without;
  addCopies(&with, sheets, 950, Mat4d());
  const Gathered a = lightOf(without, 128), b = lightOf(with, 128);
  CHECK(a.flatCopies == 0 && b.flatCopies == 20);
  int other = 0;
  for (int i = 0; i < int(a.light.size()); i++) {
    other += memcmp(&a.light[i], &b.light[i], sizeof(a.light[i])) != 0;
  }
  printf("%u flat copies left out; %d of %d points have another light\n", b.flatCopies, other, int(a.points.size()));
  CHECK(other == 0);

  /* Under a flat object all are, however they are turned. */
  RenderWorld pressed = without;
  for (RenderObject &o : pressed.objects) {
    if (o.id == 10 || o.id == 11) {
      o.world = turned * flat;
    }
  }
  const Gathered c = lightOf(pressed, 128);
  printf("under a flat object: %u left out\n", c.flatCopies);
  CHECK(c.flatCopies == uint32_t(m.plain.copies.size()) + 40);
  /* What was left out gives no light either. */
  CHECK(c.glowingInCopies == 40 * 12);
}

} // namespace forgedcc::render::gather
