/* makePlacements(), RenderPlacements::validate() and forEachPlaced(), without a GPU (docs/renderer/copies.md).
 *
 * - groups: how copies are told apart, the groups' keys, and what a clump holds.
 * - clumps: their size, their boxes, their numbers, and the transforms put together again.
 * - far: a list whose origin is 100 km away.
 * - refused: lists and worlds that don't agree.
 * - readers: the bounds, and the cut view without copies. */
#include "copies.h"

#include "forgedcc/host/render/cut.h"
#include "forgedcc/render/testing/meshes.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <random>
#include <set>

using namespace forgedcc;
using namespace copies;
using litestl::util::Vector;
using rtest::failures;

namespace {

Mat4d at(double x, double y, double z)
{
  return Mat4d::translation(double3(x, y, z));
}

/* The transform of copy @p i, from its mesh's space to the list's. */
Mat4d rebuilt(const RenderPlacements &list, const RenderPlacements::Clump &c, uint32_t i)
{
  Mat4d m;
  for (int k = 0; k < 12; k++) {
    m.at(k / 4, k % 4) = double(list.rows[int(i * 12) + k]);
  }
  return Mat4d::translation(c.centre) * m;
}

/* All that a list promises, for any model; returns the largest error of a corner's place. */
double checkList(const CopyModel &model, const RenderPlacements &list)
{
  CHECK(list.validate().ok());
  CHECK(list.copyCount() == model.copies.size());
  Bounds3d whole;
  for (const CopyModel::Copy &c : model.copies) {
    const Bounds3d b = worldBounds(model.meshes[size_t(c.mesh)].bounds, Mat4d::translation(model.origin) * c.at);
    whole.add(b.min);
    whole.add(b.max);
  }
  std::vector<int> seen(model.copies.size(), 0);
  double most = 0.0, largest = 0.0; /* a corner's error, and a copy's longest side */
  for (const CopyModel::Copy &c : model.copies) {
    largest = std::fmax(largest, longestSide(worldBounds(model.meshes[size_t(c.mesh)].bounds, c.at)));
  }
  int outside = 0, large = 0, wrong = 0;
  for (const RenderPlacements::Clump &c : list.clumps) {
    const RenderPlacements::Group &g = list.groups[int(c.group)];
    const Bounds3d box = worldBounds(c.box, Mat4d::translation(c.centre));
    large += c.count > 1 && longestSide(box) > (0.25 * longestSide(whole) + largest) * (1.0 + 1e-6);
    double smallest = INFINITY;
    for (uint32_t i = c.first; i < c.first + c.count; i++) {
      const uint32_t place = list.places[int(i)];
      seen[place]++;
      const CopyModel::Copy &from = model.copies[place];
      const RenderMesh &mesh = model.meshes[size_t(from.mesh)];
      wrong += mesh.id != g.mesh;
      const Mat4d want = Mat4d::translation(model.origin) * from.at, got = rebuilt(list, c, i);
      const Bounds3d b = worldBounds(mesh.bounds, got);
      smallest = std::fmin(smallest, longestSide(b));
      const double slack = 1e-6 * (1.0 + longestSide(box));
      for (int k = 0; k < 3; k++) {
        outside += b.min[k] < box.min[k] - slack || b.max[k] > box.max[k] + slack;
      }
      for (int corner = 0; corner < 8; corner++) {
        const double3 p((corner & 1) ? mesh.bounds.max[0] : mesh.bounds.min[0],
                        (corner & 2) ? mesh.bounds.max[1] : mesh.bounds.min[1],
                        (corner & 4) ? mesh.bounds.max[2] : mesh.bounds.min[2]);
        most = std::fmax(most, (want.point(p) - got.point(p)).length());
      }
    }
    const double said = longestSide(worldBounds(c.smallest, Mat4d()));
    CHECK(std::fabs(said - smallest) <= 1e-6 * (1.0 + smallest + longestSide(box)));
  }
  int once = 0;
  for (int n : seen) {
    once += n == 1;
  }
  CHECK(once == int(seen.size()));
  CHECK(outside == 0 && large == 0 && wrong == 0);
  return most;
}

void testGroups()
{
  CopyModel m;
  const RenderMaterial grey = material(float3(0.5f, 0.5f, 0.5f), 0, 0.5f);
  m.addMesh(testing::makeBox(10, float3(0.5f, 0.5f, 0.5f)), {grey});
  m.addMesh(testing::makeUvSphere(11, 0.5f, 16, 8), {grey, grey, grey});
  m.own = {grey, grey};
  const Mat4d mirror = Mat4d::scaling(double3(-1, 1, 1)), flat = Mat4d::scaling(double3(1, 1, 0));
  m.add(1, at(0, 0, 0));
  m.add(0, at(1, 0, 0));
  m.add(0, at(2, 0, 0), 1);
  m.add(0, at(3, 0, 0) * mirror);
  m.add(0, at(4, 0, 0) * mirror * flat);
  m.add(1, at(5, 0, 0));
  m.add(0, at(6, 0, 0) * mirror * mirror);
  RenderPlacements list;
  Vector<GroupSource> sources;
  if (!placementsOf(m, 7, &list, &sources)) {
    return;
  }
  checkList(m, list);
  /* The ball; the box; the box in material 1; the box mirrored. A flat copy counts as not mirrored. */
  CHECK(list.groups.size() == 4 && sources.size() == 4);
  if (list.groups.size() != 4) {
    return;
  }
  CHECK(sources[0].kind == 1 && sources[1].kind == 0 && sources[2].material == 1 && sources[3].material == -1);
  CHECK(!list.groups[0].mirrored && !list.groups[1].mirrored && !list.groups[2].mirrored && list.groups[3].mirrored);
  CHECK(list.groups[0].firstMaterial == 0 && list.groups[1].firstMaterial == 3 && list.groups[3].firstMaterial == 5);
  int inBox = 0;
  for (const RenderPlacements::Clump &c : list.clumps) {
    inBox += c.group == 1 ? int(c.count) : 0;
  }
  CHECK(inBox == 3);

  /* The keys stay when the first copy goes, and the ball's group with it moves to the end. */
  std::swap(m.copies.front(), m.copies.back());
  std::swap(m.copies[5], m.copies[6]);
  RenderPlacements other;
  placementsOf(m, 7, &other);
  CHECK(other.groups.size() == 4 && other.groups[0].key == list.groups[1].key);
  bool found = false;
  for (const RenderPlacements::Group &g : other.groups) {
    found = found || (g.key == list.groups[0].key && g.mesh == 11);
  }
  CHECK(found);

  /* Two rows with one key are still two groups. A mesh with the id 0 is left out, and so is one without triangles. */
  const float rows[36] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 1, 0, 0, 5, 0, 1, 0, 0, 0, 0, 1, 0, 1, 0, 0, 9, 0, 1, 0, 0, 0, 0, 1, 0};
  const int32_t meshes[3] = {0, 1, 2};
  Bounds3f unit;
  unit.add(float3(0, 0, 0));
  unit.add(float3(1, 1, 1));
  const CopiedMesh kinds[3] = {{5, 20, unit, 1}, {5, 21, unit, 1}, {6, 0, unit, 1}};
  CHECK(makePlacements({rows, meshes, {}, kinds}, &other).ok());
  CHECK(other.groups.size() == 2 && other.copyCount() == 2 && other.groups[0].key != other.groups[1].key);
}

void testClumps()
{
  std::mt19937 rng(5);
  std::uniform_real_distribution<double> r(0.0, 1.0);
  const RenderMaterial grey = material(float3(0.5f, 0.5f, 0.5f), 0, 0.5f);
  CopyModel m;
  m.addMesh(testing::makeBox(10, float3(0.2f, 0.3f, 0.1f)), {grey});
  m.addMesh(testing::makeUvSphere(11, 0.3f, 16, 8), {grey});
  for (int i = 0; i < 5000; i++) {
    m.add(r(rng) < 0.7 ? 0 : 1, at(50 * r(rng), 30 * r(rng), 5 * r(rng)) *
                                    Mat4d::rotation(double3(r(rng), r(rng), r(rng) + 0.1), 6.0 * r(rng)) *
                                    Mat4d::scaling(double3(0.5 + r(rng), 0.5 + r(rng), r(rng) < 0.3 ? -1.0 : 1.0)));
  }
  RenderPlacements list;
  placementsOf(m, 7, &list);
  const double error = checkList(m, list);
  int full = 0;
  std::set<std::pair<uint32_t, uint32_t>> names;
  for (const RenderPlacements::Clump &c : list.clumps) {
    full += c.count == kMaxClumpCopies;
    names.insert({c.group, c.number});
  }
  printf("5000 copies in %zu groups and %zu clumps, %d of them full; corners off by at most %g\n", list.groups.size(),
         size_t(list.clumps.size()), full, error);
  CHECK(list.groups.size() == 4 && list.clumps.size() < 300 && names.size() == list.clumps.size());
  CHECK(error < 1e-5);

  /* Two copies at the ends of a line aren't one clump; 256 beside each other are, and the 257th starts another. */
  for (int n : {1, 256, 257}) {
    CopyModel near;
    near.addMesh(testing::makeBox(10, float3(0.02f, 0.02f, 0.02f)), {grey});
    near.addMesh(testing::makeBox(11, float3(0.02f, 0.02f, 0.02f)), {grey});
    for (int i = 0; i < n; i++) {
      near.add(0, at(0.05 * (i % 16), 0.05 * (i / 16), 0));
    }
    near.add(1, at(-10, 0, 0));
    near.add(1, at(10, 0, 0));
    placementsOf(near, 7, &list);
    checkList(near, list);
    CHECK(list.clumps.size() == size_t(n == 257 ? 4 : 3));
  }

  CopyModel none;
  placementsOf(none, 7, &list);
  CHECK(list.validate().ok() && list.copyCount() == 0 && list.clumps.size() == 0);
}

void testFar()
{
  /* Copies over 10 km of a list whose origin is 100 km away. A float at 100 km is right to 4 mm. */
  CopyModel m;
  m.addMesh(testing::makeBox(10, float3(0.5f, 0.5f, 0.5f)), {material(float3(0.5f, 0.5f, 0.5f), 0, 0.5f)});
  m.origin = double3(1e5, -1e5, 300.0);
  for (int i = 0; i < 1000; i++) {
    m.add(0, at(10.0 * i, 3.0 * (i % 7), 0.1 * i) * Mat4d::rotation(double3(0, 0, 1), 0.01 * i));
  }
  RenderPlacements list;
  placementsOf(m, 7, &list);
  /* The list's own floats, 0.5 mm at 10 km, are the caller's; so the wanted places come from them too. */
  for (CopyModel::Copy &c : m.copies) {
    for (int k = 0; k < 12; k++) {
      c.at.at(k / 4, k % 4) = double(float(c.at.at(k / 4, k % 4)));
    }
  }
  const double error = checkList(m, list);
  printf("100 km away: corners off by at most %g\n", error);
  CHECK(error < 1e-4);
}

/* A floor, and three boxes and a ball as copies of object 2. */
RenderWorld small()
{
  RenderWorld w = floorWorld(false);
  CopyModel m;
  const RenderMaterial grey = material(float3(0.5f, 0.5f, 0.5f), 0, 0.5f);
  m.addMesh(testing::makeBox(10, float3(0.5f, 0.5f, 0.5f)), {grey});
  m.addMesh(testing::makeUvSphere(11, 0.5f, 16, 8), {grey});
  for (int i = 0; i < 3; i++) {
    m.add(0, at(2.0 * i, 0, 0.5));
  }
  m.add(1, at(0, 9, 0.5));
  addCopies(&w, m, 2, Mat4d());
  return w;
}

void testRefused()
{
  const float rows[24] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 1, 0, 0, 5, 0, 1, 0, 0, 0, 0, 1, 0};
  float broken[24];
  memcpy(broken, rows, sizeof(rows));
  broken[17] = NAN;
  const int32_t meshes[2] = {0, 0}, bad[2] = {0, 1}, materials[1] = {0};
  Bounds3f unit;
  unit.add(float3(0, 0, 0));
  unit.add(float3(1, 1, 1));
  const CopiedMesh kinds[1] = {{5, 20, unit, 1}};
  RenderPlacements list;
  CHECK(makePlacements({rows, meshes, {}, kinds}, &list).ok() && list.copyCount() == 2);
  CHECK(!makePlacements({broken, meshes, {}, kinds}, &list).ok() && list.copyCount() == 0 && list.groups.size() == 0);
  CHECK(!makePlacements({rows, bad, {}, kinds}, &list).ok());
  CHECK(!makePlacements({rows, meshes, materials, kinds}, &list).ok());
  CHECK(!makePlacements({std::span<const float>(rows, 12), meshes, {}, kinds}, &list).ok());
  CHECK(!makePlacements({rows, meshes, {}, kinds, double3(0, INFINITY, 0)}, &list).ok());

  const auto refused = [](const char *what, auto &&change) {
    RenderWorld w = small();
    CHECK(w.validate().ok());
    change(w);
    const coredcc::Status s = w.validate();
    printf("%s: %s\n", what, s.ok() ? "accepted" : s.message());
    CHECK(!s.ok());
  };
  refused("a missing list", [](RenderWorld &w) { w.objects[1].placements = 9; });
  refused("a list twice", [](RenderWorld &w) { w.placements.append(RenderPlacements(w.placements[0])); });
  refused("the list id 0", [](RenderWorld &w) { w.placements[0].id = 0; });
  refused("a missing mesh", [](RenderWorld &w) { w.placements[0].groups[1].mesh = 99; });
  refused("materials past the end", [](RenderWorld &w) { w.objects[1].placementMaterials = 1; });
  refused("a transform that isn't finite", [](RenderWorld &w) { w.placements[0].rows[13] = INFINITY; });
  refused("too few rows", [](RenderWorld &w) { w.placements[0].rows.pop_back(); });
  refused("a clump that overlaps", [](RenderWorld &w) { w.placements[0].clumps[1].first = 0; });
  refused("a clump's number again", [](RenderWorld &w) { w.placements[0].clumps[1].number = 0; });
  refused("two groups with one key", [](RenderWorld &w) { w.placements[0].groups[1].key = w.placements[0].groups[0].key; });
  refused("neither a mesh nor copies", [](RenderWorld &w) { w.objects[1].placements = 0; });
  RenderWorld w = small();
  w.objects[1].placementMaterials = -1;
  w.placements[0].clumps[1].number += 5; /* a cut can leave out the clumps between */
  CHECK(w.validate().ok());
}

void testReaders()
{
  RenderWorld w = small();
  w.objects[1].world = at(0, 0, 3);
  const Bounds3d b = objectBounds(MeshIndex(w), w.objects[1]);
  CHECK(std::fabs(b.max[0] - 4.5) < 1e-5 && std::fabs(b.max[1] - 9.5) < 1e-5 && std::fabs(b.min[2] - 3.0) < 1e-5);
  CHECK(std::fabs(w.bounds().max[1] - 9.5) < 1e-5 && hasCopies(w));

  /* The cut view's list for the frame, on an object with only copies, one that also has a mesh, and one that is hidden.
   * restore() puts all back, however often. */
  RenderObject both = w.objects[1];
  both.id = 3;
  both.mesh = 10;
  both.world = Mat4d();
  w.objects.append(both);
  both.id = 4;
  both.visible = false;
  w.objects.append(both);
  const RenderWorld before = w;
  RenderCutSettings cs;
  cs.on = true;
  cs.normal = double3(0, 0, 1);
  SceneCut cut;
  for (const double z : {0.2, 3.5, 2.0, 0.2, -9.0, 20.0}) {
    for (const char *from : {"settings", "object"}) {
      cs.point = double3(0, 0, z);
      cs.colorFrom = from;
      CHECK(rtest::checkOk(cut.apply(cs, &w), "cutting") && rtest::checkOk(w.validate(), "the cut world"));
      CHECK(std::fabs(w.whole.max[1] - 9.5) < 1e-5 && !w.objects[3].visible);
      CHECK(w.wholeTriangles == tracedTriangles(before, MeshIndex(before)));
      /* The second object is 3 higher, and the third has a box of its own where its first copy is. */
      CHECK(w.objects[1].visible == (z > 3) && w.objects[2].visible == (z > 0));
      if (z == 0.2) {
        CHECK(w.objects[1].placements == 2 && w.objects[2].placements > 2 && w.objects[2].mesh != 10);
        CHECK(cut.lists().size() >= 2 && w.objects.size() > 5);
      }
      if (z == 3.5) {
        CHECK(w.objects[1].placements > 2 && w.objects[1].mesh == 0 && w.objects.size() == 5);
      }
      cut.restore(&w);
      CHECK(w.whole.empty() && w.wholeTriangles == 0);
      CHECK(w.validate().ok() && w.objects.size() == 4 && w.placements.size() == 1 && w.meshes.size() == before.meshes.size());
      CHECK(w.partMaterials.size() == before.partMaterials.size());
      for (int i = 0; i < 4; i++) {
        const RenderObject &a = w.objects[i], &was = before.objects[i];
        CHECK(a.visible == was.visible && a.placements == was.placements && a.mesh == was.mesh && a.partMaterials == was.partMaterials);
      }
    }
  }

  /* More copies in the plane than can be cut: a warning with the numbers. */
  CopyModel many;
  many.addMesh(testing::makeBox(10, float3(0.5f, 0.5f, 0.5f)), {material(float3(0.5f, 0.5f, 0.5f), 0, 0.5f)});
  for (int i = 0; i < 21000; i++) {
    many.add(0, at(1.5 * (i % 130), 1.5 * (i / 130), 0.5));
  }
  addCopies(&w, many, 5, Mat4d());
  cs.point = double3(0, 0, 0.2);
  CHECK(rtest::checkOk(cut.apply(cs, &w), "cutting") && w.objects[4].visible && w.objects[2].visible);
  bool said = false;
  for (const litestl::util::string &text : cutWarnings(cut.result, cut.plane, w.whole, false, [](int i) {
         return litestl::util::string(i == 4 ? "forest" : "gate");
       }))
  {
    printf("%s\n", text.c_str());
    said = said || std::string(text.c_str()).find("goes through 21004 copies, and at most 20480 can be cut. So 524 copies "
                                                  "of 'forest' in its plane are left out of the picture") != std::string::npos;
  }
  CHECK(said);
  cut.restore(&w);
  CHECK(w.validate().ok() && w.objects[4].visible);
  w.objects.pop_back();
  w.objects[1].visible = w.objects[2].visible = false;
  CHECK(!hasCopies(w) && w.bounds().max[1] < 7.0);
}

} // namespace

int main(int argc, char **argv)
{
  setvbuf(stdout, nullptr, _IONBF, 0);
  const std::string which = argc > 1 ? argv[1] : "";
  if (which == "groups") {
    testGroups();
  }
  else if (which == "clumps") {
    testClumps();
  }
  else if (which == "far") {
    testFar();
  }
  else if (which == "refused") {
    testRefused();
  }
  else if (which == "readers") {
    testReaders();
  }
  else {
    printf("usage: forgedcc_placements_tests groups|clumps|far|refused|readers\n");
    return 1;
  }
  printf(failures ? "%d failed\n" : "passed\n", failures);
  return failures ? 1 : 0;
}
