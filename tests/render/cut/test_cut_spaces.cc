/* What is known of a mesh's spaces, in the cut view (docs/plans/2026-12-20-cut-view-open-rooms.md): UberTopo's regions,
 * marked solid, empty or not at all. The answers come from what each shape was made of. No GPU.
 *
 *   forgedcc_cut_spaces_tests rooms|crossing|repeated|warnings|group|csg|bad */
#include "complex_mesh.h"

#include "support/csg_world.h"

#include <functional>

using namespace cuttest;

namespace {

using O = topo::Occupancy;
using ut::I3;
constexpr double kUnit = 256.0; /* GridBuilder's steps in one unit */

/* Axis-aligned boxes in one complex, each with its faces looking out. */
struct Boxes {
  struct One {
    I3 low, high;
  };
  std::vector<One> all;
  topo::Complex<double> k;

  explicit Boxes(const std::vector<One> &boxes) : all(boxes)
  {
    ut::GridBuilder<double> g;
    for (const One &b : boxes) {
      g.box(b.low, b.high);
    }
    topo::BuildReport built;
    topo::RegionReport regions;
    CHECK(g.b.build(k, built) && topo::build_regions(k, regions));
  }
  /* Marks the region just inside box @p i: behind its -x face (its first corner's), which looks out. */
  void mark(int i, O v)
  {
    int found = 0;
    topo::Skeleton<double> skeleton(k);
    topo::FaceTess<double> tess;
    k.faces.for_each_live([&](uint32_t f) {
      double low[3] = {1e30, 1e30, 1e30}, high[3] = {-1e30, -1e30, -1e30};
      CHECK(tess.build(k, topo::FaceRef(f), skeleton) == topo::TessStatus::Ok);
      for (const auto &q : tess.points().pts) {
        const double3 p = geom::to_double3<double>(q);
        for (int c = 0; c < 3; c++) {
          low[c] = std::fmin(low[c], p[c]);
          high[c] = std::fmax(high[c], p[c]);
        }
      }
      bool same = low[0] == high[0] && low[0] == double(all[size_t(i)].low[0]) / kUnit;
      for (int c = 1; c < 3; c++) {
        same = same && low[c] == double(all[size_t(i)].low[c]) / kUnit && high[c] == double(all[size_t(i)].high[c]) / kUnit;
      }
      if (same) {
        found++;
        CHECK(topo::set_occupancy(k, k.region(topo::FaceRef(f), 1), v));
      }
    });
    CHECK(found == 1);
  }
  bool in(int i, const double3 &p) const
  {
    const One &b = all[size_t(i)];
    bool r = true;
    for (int c = 0; c < 3; c++) {
      r = r && p[c] * kUnit > double(b.low[c]) && p[c] * kUnit < double(b.high[c]);
    }
    return r;
  }
};

double areaAt(const topo::Complex<double> &k, double z)
{
  return cutArea(meshOf(k), planeAt({0, 0, z}, {0, 0, 1}));
}

/* A block of 4 with rooms in it, cut through the middle of everything. */
void rooms()
{
  {
    Boxes b({{{0, 0, 0}, {1024, 1024, 1024}}, {{256, 256, 256}, {768, 768, 768}}});
    CHECK(meshOf(b.k).spaces.size() == 0);
    CHECK_NEAR(areaAt(b.k, 2), 16, 1e-5); /* the faces alone: filled */
    b.mark(1, O::Empty);
    CHECK(meshOf(b.k).spaces.size() > 0);
    CHECK_NEAR(areaAt(b.k, 2), 12, 1e-5); /* the walls by their faces, as they are unknown */
    b.mark(0, O::Solid);
    CHECK_NEAR(areaAt(b.k, 2), 12, 1e-5);
    CHECK_NEAR(areaAt(b.k, 0.5), 16, 1e-5);
    b.mark(0, O::Empty);
    CHECK_NEAR(areaAt(b.k, 2), 0, 1e-9);
    b.mark(1, O::Solid); /* a block floating in a thin shell */
    CHECK_NEAR(areaAt(b.k, 2), 4, 1e-5);
    b.mark(0, O::Solid); /* a solid in a solid */
    CHECK_NEAR(areaAt(b.k, 2), 16, 1e-5);
    b.mark(1, O::Unknown); /* taken back: as by its faces */
    CHECK_NEAR(areaAt(b.k, 2), 16, 1e-5);
    b.mark(1, O::Empty);
    b.k.regions_dirty = true;
    CHECK(meshOf(b.k).spaces.size() == 0);
    CHECK_NEAR(areaAt(b.k, 2), 16, 1e-5);
  }
  { /* Two rooms, one with a pillar that stands free in it. */
    Boxes b({{{0, 0, 0}, {1024, 1024, 1024}},
             {{100, 100, 100}, {500, 900, 900}},
             {{600, 100, 100}, {900, 900, 900}},
             {{200, 200, 200}, {300, 300, 800}}});
    const double second = 300.0 * 800 / (kUnit * kUnit), first = 400.0 * 800 / (kUnit * kUnit), pillar = 1e4 / (kUnit * kUnit);
    b.mark(2, O::Empty);
    CHECK_NEAR(areaAt(b.k, 2), 16 - second, 1e-5);
    b.mark(1, O::Empty);
    b.mark(3, O::Solid);
    CHECK_NEAR(areaAt(b.k, 2), 16 - first - second + pillar, 1e-5);
  }
  { /* Rooms that share a wall of one face. */
    Boxes b({{{0, 0, 0}, {256, 256, 256}}, {{256, 0, 0}, {512, 256, 256}}});
    CHECK_NEAR(areaAt(b.k, 0.5), 2, 1e-5);
    b.mark(0, O::Empty);
    CHECK_NEAR(areaAt(b.k, 0.5), 1, 1e-5);
    /* The second box's -x face is the first one's +x face, so its own side of it is the front. */
    b.k.faces.for_each_live([&](uint32_t f) {
      for (uint32_t s = 0; s < 2; s++) {
        const topo::RegionRef r = b.k.region(topo::FaceRef(f), s);
        if (r.i != 0 && topo::occupancy(b.k, r) == O::Unknown) {
          CHECK(topo::set_occupancy(b.k, r, O::Empty));
        }
      }
    });
    Scene s;
    s.add(meshOf(b.k));
    const Cut c(s.world, planeAt({0, 0, 0.5}, {0, 0, 1}));
    CHECK(c.r.objects[0].state == CutState::Cut && c.r.objects[0].face == 0 && !c.r.objects[0].open);
  }
}

/* Asks about points of random planes through @p b. @p expected: 1 filled, 0 not. */
void checkBoxes(const Boxes &b, Random &r, long *checked, long *wrong, const std::function<bool(const double3 &)> &expected)
{
  Scene s;
  s.add(meshOf(b.k));
  for (int n = 0; n < 8; n++) {
    const double3 at(r.between(0.5, 3.5), r.between(0.5, 3.5), r.between(0.5, 3.5));
    const CutPlane plane = planeAt(at, n < 4 ? r.direction() : double3(n == 4, n == 5, n >= 6));
    const Cut c(s.world, plane);
    CHECK(!c.r.objects[0].crossing && !c.r.objects[0].open);
    Cover cover(plane, at);
    if (c.r.objects[0].face != 0) {
      cover.add(*c.cut.find(c.r.objects[0].face), Mat4d());
    }
    for (int i = 0; i < 60; i++) {
      const double2 p(r.between(-3, 3), r.between(-3, 3));
      ++*checked;
      *wrong += cover.covers(p) != expected(cover.point(p));
    }
  }
}

/* Solids that pass through each other in one complex, without edges where they cross. */
void crossing()
{
  { /* A bar with one end in a block, both ways round: UberTopo asks one corner whether it is inside. */
    for (const bool flip : {false, true}) {
      const Boxes::One bar = flip ? Boxes::One{{-512, 300, 300}, {512, 500, 500}} : Boxes::One{{512, 300, 300}, {1536, 500, 500}};
      Boxes b({{{0, 0, 0}, {1024, 1024, 1024}}, bar});
      const double out = 512.0 * 200 / (kUnit * kUnit);
      CHECK_NEAR(areaAt(b.k, 1.5), 16 + out, 1e-5);
      b.mark(0, O::Solid);
      CHECK_NEAR(areaAt(b.k, 1.5), 16 + out, 1e-5);
      b.mark(1, O::Solid);
      CHECK_NEAR(areaAt(b.k, 1.5), 16 + out, 1e-5);
    }
  }
  Random r(11);
  long checked = 0, wrong = 0;
  int made = 0;
  for (int n = 0; n < 200; n++) {
    /* No two share a coordinate, so no faces touch. */
    const int count = 2 + r.below(5);
    std::vector<Boxes::One> boxes;
    for (int i = 0; i < count; i++) {
      Boxes::One o;
      for (int c = 0; c < 3; c++) {
        o.low[size_t(c)] = r.below(90) * 8 + i;
        o.high[size_t(c)] = o.low[size_t(c)] + 100 + r.below(50) * 8;
      }
      boxes.push_back(o);
    }
    Boxes b(boxes);
    for (int i = 0; i < count; i++) {
      if (r.below(3) != 0) { /* the others stay unknown */
        b.mark(i, O::Solid);
      }
    }
    made++;
    checkBoxes(b, r, &checked, &wrong, [&](const double3 &p) {
      bool in = false;
      for (int i = 0; i < count; i++) {
        in = in || b.in(i, p);
      }
      return in;
    });
  }
  printf("%d models of crossing solids: %ld points, %ld wrong\n", made, checked, wrong);
  CHECK(checked > 50000 && wrong == 0);
}

/* A box as a soup of two triangles a side; its inside is space 1 with @p inside, and around it is space 0. */
RenderMesh marked(const double3 &low, const double3 &high, SpaceMark inside, bool turned = false)
{
  Solids s;
  s.box(low, high, turned);
  RenderMesh m = s.mesh();
  m.spaces.append(SpaceMark::Empty);
  m.spaces.append(inside);
  for (uint32_t v = 0; v < m.vertexCount(); v++) {
    m.sides.append(turned ? 0 : 1);
    m.sides.append(turned ? 1 : 0);
  }
  return m;
}

RenderMesh together(const RenderMesh &a, const RenderMesh &b)
{
  RenderMesh m = joined(a, b);
  m.sides = a.sides;
  m.spaces = a.spaces;
  for (uint32_t s : b.sides) {
    m.sides.append(s + uint32_t(a.spaces.size()));
  }
  for (SpaceMark s : b.spaces) {
    m.spaces.append(s);
  }
  return m;
}

/* Two boxes side by side, each with a face of its own between them: one of the two is dropped. */
void repeated()
{
  const CutPlane middle = planeAt({0, 0, 0.5}, {0, 0, 1});
  const SpaceMark all[3] = {SpaceMark::Unknown, SpaceMark::Solid, SpaceMark::Empty};
  for (const bool ta : {false, true}) {
    for (const bool tb : {false, true}) {
      for (SpaceMark a : all) {
        for (SpaceMark b : all) {
          /* By its faces, the smaller box isn't filled when it alone is inside out. */
          const bool first = a == SpaceMark::Solid || (a == SpaceMark::Unknown && ta == tb);
          const double expected = (first ? 1 : 0) + (b != SpaceMark::Empty ? 2 : 0);
          const RenderMesh one = marked({0, 0, 0}, {1, 1, 1}, a, ta);
          CHECK_NEAR(cutArea(together(one, marked({1, 0, 0}, {3, 1, 1}, b, tb)), middle), expected, 1e-6);
          /* A higher neighbour: T-junctions, so the faces are split, and none is the same as another. */
          CHECK_NEAR(cutArea(together(one, marked({1, 0, 0}, {3, 1, 2}, b, tb)), middle), expected, 1e-6);
        }
      }
    }
  }
}

void warnings()
{
  const CutPlane middle = planeAt({0, 0, 0.5}, {0, 0, 1});
  auto openAt = [&](const RenderMesh &m) {
    Scene s;
    s.add(m);
    const Cut c(s.world, middle);
    return c.r.objects[0].open;
  };
  auto sheet = [](Solids s) { /* its spaces are all the outside */
    RenderMesh m = s.mesh();
    m.spaces.append(SpaceMark::Empty);
    m.sides.resize(size_t(m.vertexCount()) * 2);
    return m;
  };
  Solids lidless, fin;
  lidless.box({3, 0, 0}, {4, 1, 1}, false, 5);
  fin.quad({{2, 0, 0}, {2, 1, 0}, {2, 1, 1}, {2, 0, 1}});
  const RenderMesh room = marked({0, 0, 0}, {1, 1, 1}, SpaceMark::Empty);
  CHECK(openAt(sheet(lidless)));
  CHECK(openAt(together(room, sheet(lidless))));
  CHECK(openAt(sheet(fin)));
  CHECK(!openAt(together(room, sheet(fin))));
  /* A solid that lost a wall isn't closed: judged by what is left of its faces, which is nothing. */
  Solids lost;
  lost.box({0, 0, 0}, {1, 1, 1}, false, 1);
  RenderMesh m = lost.mesh();
  m.spaces = marked({0, 0, 0}, {1, 1, 1}, SpaceMark::Solid).spaces;
  for (uint32_t v = 0; v < m.vertexCount(); v++) {
    m.sides.append(1);
    m.sides.append(0);
  }
  CHECK(openAt(m) && cutArea(m, middle) == 0.0);
}

/* A block with an empty room, cut together with a box that overlaps its walls and its room. */
void group()
{
  Boxes b({{{0, 0, 0}, {1024, 1024, 1024}}, {{256, 256, 256}, {768, 768, 768}}});
  b.mark(0, O::Solid);
  b.mark(1, O::Empty);
  const RenderMesh house = meshOf(b.k), box = boxMesh({-1, 1.5, 0}, {2, 2.5, 4});
  const Mat4d turned = Mat4d::rotation({0, 0, 1}, 0.7);
  for (const Mat4d &w : {Mat4d(), Mat4d::translation({3, -2, 0}) * turned, Mat4d::scaling({-1, 1, 1})}) {
    Scene s;
    s.add(house, w);
    s.add(box, w);
    const CutPlane plane = planeAt({0, 0, 2}, {0, 0, 1});
    const Cut c(s.world, plane);
    CHECK(c.r.overlaps.size() == 1 && !c.r.objects[0].overlapsUnknown);
    CHECK_NEAR(c.r.overlaps[0].area, 1, 1e-4); /* only the wall: x from 0 to 1 */
    CHECK_NEAR(c.ownArea(s.world, 0), 11, 1e-4);
    CHECK_NEAR(c.ownArea(s.world, 1), 2, 1e-4);
  }
}

/* Random Booleans, whose spaces are all known: every point right, also in the spaces between solids. */
struct Tree {
  int op = -1; /* -1: a box; else union, intersection, difference */
  I3 low{}, high{};
  std::vector<Tree> kids;

  bool has(const double3 &p) const
  {
    if (op < 0) {
      return p[0] > double(low[0]) && p[0] < double(high[0]) && p[1] > double(low[1]) && p[1] < double(high[1]) &&
             p[2] > double(low[2]) && p[2] < double(high[2]);
    }
    bool in = kids[0].has(p);
    for (size_t i = 1; i < kids.size(); i++) {
      const bool x = kids[i].has(p);
      in = op == 0 ? in || x : op == 1 ? in && x : in && !x;
    }
    return in;
  }
  void put(ut::World &w, uint64_t parent, uint64_t *next) const
  {
    const uint64_t me = (*next)++;
    if (op < 0) {
      w.put(me, parent, w.leaf(w.box(low, high)));
      return;
    }
    w.op(me, parent, op == 0 ? ut::Op::Union : op == 1 ? ut::Op::Intersection : ut::Op::Difference);
    for (const Tree &k : kids) {
      k.put(w, me, next);
    }
  }
};

Tree randomTree(Random &r, int depth)
{
  Tree t;
  if (depth == 0) {
    for (int i = 0; i < 3; i++) {
      t.low[size_t(i)] = r.below(14);
      t.high[size_t(i)] = t.low[size_t(i)] + 2 + r.below(12);
    }
    return t;
  }
  const int k = r.below(6);
  t.op = k < 3 ? 0 : k < 5 ? 2 : 1;
  const int kids = 2 + r.below(3);
  for (int i = 0; i < kids; i++) {
    t.kids.push_back(randomTree(r, depth > 1 && r.below(2) == 0 ? 0 : depth - 1));
  }
  return t;
}

void csg()
{
  Random r(77);
  long points = 0, missed = 0, extra = 0, withoutMarks = 0;
  int results = 0, unknown = 0;
  for (int n = 0; n < 1500; n++) {
    const Tree t = randomTree(r, 1 + r.below(2));
    ut::World w;
    uint64_t next = 1;
    t.put(w, 0, &next);
    ut::LComplex k;
    ut::BoolReport made;
    CHECK(ubertopo::csg::evaluate(w.t, w.store, {}, k, made) == ut::CsgCode::Ok);
    const RenderMesh m = meshOf(k);
    if (m.triangleCount() == 0) {
      continue;
    }
    results++;
    CHECK(m.spaces.size() > 0);
    k.regions.for_each_live(
        [&](uint32_t i) { unknown += topo::occupancy(k, topo::RegionRef(i)) == O::Unknown ? 1 : 0; });
    RenderMesh plain = m;
    plain.sides.clear();
    plain.spaces.clear();
    Scene s;
    s.add(m);
    Scene without;
    without.add(plain);
    for (int c = 0; c < 6; c++) {
      const double3 at(r.between(2, 18), r.between(2, 18), r.between(2, 18));
      const CutPlane plane = planeAt(at, c < 3 ? r.direction() : double3(c == 3, c == 4, c == 5));
      const Cut cut(s.world, plane), other(without.world, plane);
      CHECK(!cut.r.objects[0].open && !cut.r.objects[0].crossing);
      Cover cover(plane, at), covered(plane, at);
      if (cut.r.objects[0].face != 0) {
        cover.add(*cut.cut.find(cut.r.objects[0].face), Mat4d());
      }
      if (other.r.objects[0].face != 0) {
        covered.add(*other.cut.find(other.r.objects[0].face), Mat4d());
      }
      for (int q = 0; q < 60; q++) {
        const double2 p(r.between(-12, 12), r.between(-12, 12));
        const bool solid = t.has(cover.point(p)), filled = cover.covers(p);
        points++;
        missed += solid && !filled;
        extra += filled && !solid;
        withoutMarks += covered.covers(p) != solid;
      }
    }
  }
  printf("%d results of CSG, %d unknown spaces: %ld points, %ld solid but empty, %ld filled but empty; %ld wrong without "
         "what is known\n",
         results, unknown, points, missed, extra, withoutMarks);
  CHECK(results > 1000 && points > 400000 && missed == 0 && extra == 0);
}

void bad()
{
  RenderMesh m = marked({0, 0, 0}, {1, 1, 1}, SpaceMark::Solid);
  m.id = m.version = 1;
  CHECK(m.validate().ok());
  m.sides[3] = 2;
  CHECK(!m.validate().ok());
  m.sides[3] = 0;
  m.sides.append(0);
  CHECK(!m.validate().ok());
  m.sides.clear();
  CHECK(!m.validate().ok());
  m.spaces.clear();
  CHECK(m.validate().ok());
}

} // namespace

int main(int argc, char **argv)
{
  const Case cases[] = {{"rooms", rooms}, {"crossing", crossing}, {"repeated", repeated}, {"warnings", warnings},
                        {"group", group}, {"csg", csg},           {"bad", bad}};
  return runCase(argc, argv, cases, int(sizeof(cases) / sizeof(cases[0])));
}
