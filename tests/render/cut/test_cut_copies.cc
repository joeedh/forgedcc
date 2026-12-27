/* An object's copies in the cut (render/cut/copies.h; docs/renderer/copies.md), against an object for each copy. No GPU.
 *
 *   forgedcc_cut_copies_tests objects|touching|attached|empty|limit|kept|bad
 *
 * - `objects`: random copies, turned, scaled, mirrored and flat, of three meshes, beside an ordinary object: which are kept,
 *   left out and cut, their areas, the overlaps, and the faces drawn.
 * - `touching`: boxes side by side don't overlap, also far from the list's origin; boxes that overlap a little do.
 * - `attached`: what attached copies share with their object's mesh and with each other isn't an overlap, and is drawn once.
 * - `empty`: an object's own mesh without triangles counts for nothing beside its copies.
 * - `limit`: kMaxCutCopies are cut, and one more isn't.
 * - `kept`: the ids and versions of the lists while the plane moves and the copies change, and the way back to the places. */
#include "copied.h"

#include <algorithm>
#include <cstring>
#include <map>
#include <set>

using namespace cuttest;
using forgedcc::render::cut::CutCopy;
using forgedcc::render::cut::CutLists;
using forgedcc::render::cut::CutShared;
using forgedcc::render::cut::kMaxCutCopies;

namespace {

/* The places of the copies that are drawn as they are. */
std::set<uint32_t> keptPlaces(const RenderWorld &w, const Cut &c, int object)
{
  std::set<uint32_t> kept;
  const uint64_t id = c.r.objects[object].placements;
  const RenderPlacements *list = id == w.objects[object].placements ? MeshIndex(w).placements(id) : listOf(c.cut, id);
  CHECK(id == 0 || list != nullptr);
  for (int k = 0; list != nullptr && k < int(list->clumps.size()); k++) {
    const RenderPlacements::Clump &clump = list->clumps[k];
    const bool own = w.findMesh(list->groups[int(clump.group)].mesh) != nullptr;
    for (uint32_t row = clump.first; own && row < clump.first + clump.count; row++) {
      kept.insert(list->places[int(row)]);
    }
  }
  return kept;
}

/* The world as it would be drawn: the lists and meshes of the cut in it, and each object with its new list. */
void checkDrawn(const RenderWorld &w, const Cut &c)
{
  RenderWorld drawn = w;
  for (const RenderMesh &m : c.cut.meshes) {
    drawn.meshes.append(m);
  }
  for (const RenderPlacements &p : c.cut.copies.lists) {
    drawn.placements.append(p);
  }
  for (int i = 0; i < int(w.objects.size()); i++) {
    RenderObject &o = drawn.objects[i];
    o.placements = c.r.objects[i].placements;
    o.mesh = c.r.objects[i].own == CutState::Cut ? c.r.objects[i].mesh : o.mesh;
    o.visible = o.mesh != 0 || o.placements != 0;
    if (!o.visible) {
      o.placements = w.objects[i].placements;
    }
  }
  const coredcc::Status s = drawn.validate();
  if (!s.ok()) {
    printf("%s\n", s.message());
  }
  CHECK(s.ok());
}

/* Cuts both worlds: in each the first object is ordinary, and then come the copies. Returns how many copies are cut. */
int compare(const Copied &m, const RenderMesh &first, const CutPlane &plane)
{
  RenderWorld listed, apart;
  for (RenderWorld *w : {&listed, &apart}) {
    w->meshes.append(first);
    w->meshes.last().id = w->meshes.last().version = 1;
    RenderObject o;
    o.id = 1;
    o.mesh = 1;
    w->objects.append(o);
  }
  m.addList(&listed, 2);
  m.addObjects(&apart, 2);
  const Cut a(listed, plane), b(apart, plane);
  checkDrawn(listed, a);
  std::map<uint32_t, int> cutAt; /* place -> row of a.r.copies */
  for (int i = 0; i < int(a.r.copies.size()); i++) {
    CHECK(a.r.copies[i].object == 1);
    cutAt[a.r.copies[i].place] = i;
  }
  CHECK(cutAt.size() == a.r.copies.size());
  const std::set<uint32_t> kept = keptPlaces(listed, a, 1);
  double area = 0.0, most = 1.0;
  bool any = false;
  for (uint32_t i = 0; i < uint32_t(m.copies.size()); i++) {
    const CutObject &o = b.r.objects[int(i) + 1];
    CHECK((o.state == CutState::Cut) == (cutAt.count(i) == 1));
    CHECK((o.state == CutState::Whole) == (kept.count(i) == 1));
    any = any || o.state == CutState::Cut;
    area += o.area;
    if (cutAt.count(i) == 1 && o.state == CutState::Cut) {
      const CutCopy &c = a.r.copies[cutAt[i]];
      CHECK_NEAR(c.area, o.area, 1e-5 * std::fmax(1.0, o.area));
      CHECK(c.open == o.open && c.wallLost == o.wallLost && c.overlapsUnknown == o.overlapsUnknown);
      CHECK(!!a.cut.find(c.face) == !!b.cut.find(o.face));
    }
  }
  most = std::fmax(1.0, area);
  const CutObject &all = a.r.objects[1];
  CHECK((all.state == CutState::Cut) == any && all.tooMany == 0 && all.own == CutState::Hidden);
  CHECK_NEAR(all.area, area, 1e-5 * most);
  CHECK_NEAR(a.r.objects[0].area, b.r.objects[0].area, 1e-5 * std::fmax(1.0, b.r.objects[0].area));

  /* The copies' overlaps, summed: those with the first object, and those with each other. */
  double shared = 0.0, others = 0.0;
  for (const cut::Overlap &o : b.r.overlaps) {
    (o.first == 0 ? others : shared) += o.area;
  }
  double withFirst = 0.0, among = 0.0;
  for (const cut::Overlap &o : a.r.overlaps) {
    CHECK(o.first <= o.second);
    (o.first == 0 ? withFirst : among) += o.area;
  }
  CHECK(a.r.overlaps.size() <= 2);
  CHECK_NEAR(withFirst, others, 2e-5 * most);
  CHECK_NEAR(among, shared, 2e-5 * std::fmax(most, shared));

  /* What is drawn. */
  double facesA = a.ownArea(listed, 0) + a.sharedArea(listed, 0) + drawnArea(a.cut, all.faces, m.object), facesB = 0.0;
  for (const CutShared &s : a.r.shared) {
    facesA += s.object == 1 ? drawnArea(a.cut, s.placements, m.object) : 0.0;
  }
  for (int i = 0; i < int(apart.objects.size()); i++) {
    facesB += b.ownArea(apart, i) + b.sharedArea(apart, i);
  }
  CHECK_NEAR(facesA, facesB, 2e-5 * std::fmax(1.0, facesB));
  return int(a.r.copies.size());
}

void objects()
{
  Random r(31);
  Solids open; /* no lid */
  open.box({-0.5, -0.5, -0.5}, {0.5, 0.5, 0.5}, false, 5);
  int cut = 0, pairs = 0;
  for (int k = 0; k < 100; k++) {
    Copied m;
    m.meshes = {boxMesh({-0.5, -0.4, -0.3}, {0.5, 0.4, 0.3}), ball(5), open.mesh()};
    m.origin = double3(r.between(-5, 5), r.between(-5, 5), 0);
    m.object = Mat4d::translation({1, 2, 3}) * r.turn() * Mat4d::scaling({r.between(0.5, 2), k % 3 == 0 ? -1.0 : 1.0, 1});
    const int n = 1 + r.below(k % 10 == 0 ? 600 : 40);
    const double side = std::cbrt(double(n)) * 1.4;
    for (int i = 0; i < n; i++) {
      double3 scale(r.between(0.3, 1.5), r.between(0.3, 1.5), r.between(0.3, 1.5));
      const int kind = r.below(12);
      scale[0] *= kind < 4 ? -1.0 : 1.0;
      scale[2] = kind == 5 ? 0.0 : scale[2];
      m.add(r.below(3), Mat4d::translation({r.between(-side, side), r.between(-side, side), r.between(-side, side)}) *
                            r.turn() * Mat4d::scaling(scale));
    }
    const double3 middle = m.object.point(m.origin);
    const RenderMesh first = baked(boxMesh({-1, -1, -1}, {1, 1, 1}), Mat4d::translation(middle));
    cut += compare(m, first, planeAt(middle + r.direction() * r.between(0, 0.6 * side), r.direction()));
    pairs++;
  }
  printf("%d copies cut in %d scenes\n", cut, pairs);
  CHECK(cut > 500);
}

/* A row of boxes along x that touch, @p by of each in the next, @p at from the origin of the list. */
Copied row(double at, double by)
{
  Copied m;
  m.meshes = {boxMesh({0, 0, 0}, {1, 1, 1})};
  m.object = Mat4d::rotation({0, 0, 1}, 0.3);
  for (int i = 0; i < 40; i++) {
    m.add(0, Mat4d::translation({at + 0.7 * i, at, 0}) * Mat4d::scaling({0.7 + by, 1, 1}));
  }
  return m;
}

void touching()
{
  for (const double at : {0.0, 100.0, 8000.0}) {
    for (const double by : {0.0, 0.05}) {
      RenderWorld w;
      row(at, by).addList(&w, 2);
      const Cut c(w, planeAt({0, 0, 0.5}, {0, 0, 1}));
      CHECK(c.r.copies.size() == 40);
      CHECK(c.r.overlaps.size() == (by > 0 ? 1 : 0));
      if (c.r.overlaps.size() == 1) {
        CHECK(c.r.overlaps[0].first == 0 && c.r.overlaps[0].second == 0);
        CHECK_NEAR(c.r.overlaps[0].area, 39 * by, 39 * 4e-3);
      }
      CHECK_NEAR(c.r.objects[0].area, 40 * (0.7 + by), 1e-4);
    }
  }
}

/* Two boxes, one on the other, beside an own mesh without triangles, and beside none. */
void emptyOwn()
{
  Copied m;
  m.meshes = {boxMesh({0, 0, 0}, {1, 1, 1})};
  m.add(0, Mat4d());
  m.add(0, Mat4d::translation({0, 0, 2}));
  const CutState expected[] = {CutState::LeftOut, CutState::Cut, CutState::Parted, CutState::Cut, CutState::Whole};
  for (const bool empty : {true, false}) {
    RenderWorld w;
    m.addList(&w, 2);
    if (empty) {
      w.meshes.append(RenderMesh());
      w.meshes.last().id = w.meshes.last().version = 1;
      w.objects[0].mesh = 1;
    }
    for (int i = 0; i < 5; i++) {
      const Cut c(w, planeAt({0, 0, i - 0.5}, {0, 0, 1}));
      CHECK(c.r.objects[0].state == expected[i] && c.r.objects[0].own == CutState::Hidden);
      CHECK_NEAR(c.r.objects[0].area, i % 2 == 1 ? 1.0 : 0.0, 1e-6);
    }
  }
}

/* A block with two bars that stick out of it, 0.5 in it: 0.1 of each bar's face is the block's too. And a bar that goes on
 * where the first ends, 0.1 in that one, which is 0.02 of both faces. */
void attached()
{
  Copied bars;
  bars.meshes = {boxMesh({0.5, -0.1, -0.1}, {3.0, 0.1, 0.1})};
  bars.add(0, Mat4d());
  bars.add(0, Mat4d::rotation({0, 0, 1}, 0.5 * 3.14159265358979323846));
  bars.add(0, Mat4d::translation({2.4, 0, 0}));
  const RenderMesh block = boxMesh({-1, -1, -1}, {1, 1, 1});
  const CutPlane plane = planeAt({0, 0, 0.05}, {0, 0, 1});
  const auto worldWith = [&](bool attached, bool oneObject) {
    RenderWorld w;
    w.meshes.append(block);
    w.meshes.last().id = w.meshes.last().version = 1;
    if (!oneObject) {
      RenderObject o;
      o.id = 1;
      o.mesh = 1;
      w.objects.append(o);
    }
    bars.addList(&w, 2);
    w.objects.last().mesh = oneObject ? 1 : 0;
    w.placements[0].attached = attached;
    return w;
  };
  /* All that is drawn in the plane: 4 of the block, 0.4 of each bar beside it, and 0.48 of the third. */
  const auto drawn = [&](const Cut &c, const RenderWorld &w) {
    double sum = 0.0;
    for (int i = 0; i < int(w.objects.size()); i++) {
      sum += c.ownArea(w, i) + drawnArea(c.cut, c.r.objects[i].faces, bars.object);
    }
    return sum;
  };
  const RenderWorld wires = worldWith(true, true), loose = worldWith(false, true), apart = worldWith(true, false);
  Cut c(wires, plane);
  CHECK(c.r.overlaps.size() == 0 && c.r.shared.size() == 0 && c.r.copies.size() == 3);
  CHECK_NEAR(drawn(c, wires), 5.28, 1e-5);
  CHECK_NEAR(c.ownArea(wires, 0), 4.0, 1e-5);
  /* The same faces at the same places again, so what was kept of the last cut must not be used. */
  for (int k = 0; k < 2; k++) {
    c.again(loose, plane);
    CHECK(c.r.overlaps.size() == 1 && c.r.overlaps[0].first == 0 && c.r.overlaps[0].second == 0);
    CHECK_NEAR(c.r.overlaps.size() == 1 ? c.r.overlaps[0].area : 0.0, 0.22, 1e-5);
    CHECK_NEAR(drawn(c, loose), 5.06, 1e-5); /* less the overlaps, which are drawn on their own */
    c.again(wires, plane);
    CHECK(c.r.overlaps.size() == 0 && c.r.shared.size() == 0);
    CHECK_NEAR(drawn(c, wires), 5.28, 1e-5);
    /* The block is another object's. */
    c.again(apart, plane);
    CHECK(c.r.overlaps.size() == 1 && c.r.overlaps[0].first == 0 && c.r.overlaps[0].second == 1);
    CHECK_NEAR(c.r.overlaps.size() == 1 ? c.r.overlaps[0].area : 0.0, 0.2, 1e-5);
    c.again(wires, plane);
    CHECK(c.r.overlaps.size() == 0);
  }

  /* An object that a bar goes through, away from the block, and one that has part of what both share. */
  RenderWorld crossed = wires;
  for (const RenderMesh &m : {boxMesh({2, -1, -1}, {2.5, 1, 1}), boxMesh({0.75, -0.05, -1}, {0.9, 0.05, 1})}) {
    crossed.meshes.append(m);
    crossed.meshes.last().id = crossed.meshes.last().version = uint64_t(crossed.objects.size()) + 1;
    RenderObject o;
    o.id = uint32_t(crossed.objects.size()) + 10;
    o.mesh = crossed.meshes.last().id;
    crossed.objects.append(o);
  }
  c.again(crossed, plane);
  CHECK(c.r.overlaps.size() == 2);
  for (const cut::Overlap &o : c.r.overlaps) {
    CHECK(o.first == 0 && o.second > 0);
    CHECK_NEAR(o.area, o.second == 1 ? 0.5 * 0.2 : 2 * 0.15 * 0.1, 1e-5); /* the last one with the block and with the bar */
  }
}

void limit()
{
  Copied m;
  m.meshes = {boxMesh({0, 0, 0}, {1, 1, 1})};
  for (int i = 0; i < int(kMaxCutCopies); i++) {
    m.add(0, Mat4d::translation({1.5 * (i % 64), 1.5 * (i / 64), 0}));
  }
  m.add(0, Mat4d::translation({0, 0, 10})); /* above the plane, where it is left out, and below it */
  m.add(0, Mat4d::translation({0, 0, -10}));
  const CutPlane plane = planeAt({0, 0, 0.5}, {0, 0, 1});
  RenderWorld w;
  m.addList(&w, 2);
  Cut c(w, plane);
  CHECK(c.r.copiesInPlane == kMaxCutCopies && c.r.copies.size() == kMaxCutCopies && c.r.objects[0].tooMany == 0);
  CHECK_NEAR(c.r.objects[0].area, double(kMaxCutCopies), 1e-2);
  CHECK(keptPlaces(w, c, 0) == std::set<uint32_t>{kMaxCutCopies + 1});

  /* Another object has one more. The first has all of its copies cut, and the second none. */
  Copied one;
  one.meshes = m.meshes;
  one.add(0, Mat4d::translation({-3, 0, 0}));
  one.add(0, Mat4d::translation({-3, 0, -10}));
  one.addList(&w, 3);
  c.again(w, plane);
  CHECK(c.r.copiesInPlane == kMaxCutCopies + 1 && c.r.copies.size() == kMaxCutCopies);
  CHECK(c.r.objects[0].tooMany == 0 && c.r.objects[1].tooMany == 1);
  CHECK(c.r.objects[1].state == CutState::Parted && c.r.objects[1].area == 0.0 && c.r.objects[1].faces == 0);
  CHECK(keptPlaces(w, c, 1) == std::set<uint32_t>{1});
  checkDrawn(w, c);

  /* The other way round, the small one is cut, and the large one has too many. */
  std::swap(w.objects[0], w.objects[1]);
  c.again(w, plane);
  CHECK(c.r.copies.size() == 1 && c.r.objects[0].state == CutState::Cut && c.r.objects[1].tooMany == kMaxCutCopies);
  CHECK(keptPlaces(w, c, 1) == std::set<uint32_t>{kMaxCutCopies + 1});
  checkDrawn(w, c);
}

void kept()
{
  Copied m;
  m.meshes = {ball(6)};
  for (int i = 0; i < 300; i++) {
    m.add(0, Mat4d::translation({2.5 * (i % 20), 2.5 * (i / 20), 0.1 * (i % 20)}));
  }
  RenderWorld w;
  m.addList(&w, 2);
  const RenderPlacements before = w.placements[0];
  const auto planeOf = [](double z) { return planeAt({0, 0, z}, {0, 0, 1}); };
  Cut c(w, planeOf(0.53));
  const uint64_t list = c.r.objects[0].placements, faces = c.r.objects[0].faces;
  CHECK(list != 0 && list != 2 && faces != 0 && faces != list && c.r.shared.size() == 0);
  RenderPlacements a = *listOf(c.cut, list), f = *listOf(c.cut, faces);
  CHECK(a.source == 2 && f.source == 2 && c.r.copies.size() > 100);
  checkDrawn(w, c);

  /* The way back: each row has the transform that its place has in the block's list. */
  for (const RenderPlacements *p : {&a, &f}) {
    for (int k = 0; k < int(p->clumps.size()); k++) {
      const RenderPlacements::Clump &clump = p->clumps[k];
      for (uint32_t row = clump.first; row < clump.first + clump.count; row++) {
        const Mat4d is = Mat4d::translation(clump.centre) * copyMatrix(&p->rows[int(row * 12)]);
        const double3 off = is.point({0, 0, 0}) - m.worldOf(p->places[int(row)]).point({0, 0, 0});
        CHECK(off.dot(off) < 1e-8);
      }
    }
  }

  c.again(w, planeOf(0.53));
  CHECK(c.r.objects[0].placements == list && c.r.objects[0].faces == faces);
  CHECK(listOf(c.cut, list)->version == a.version && listOf(c.cut, list)->meshVersion == a.meshVersion);
  CHECK(listOf(c.cut, faces)->version == f.version && listOf(c.cut, faces)->meshVersion == f.meshVersion);

  /* The same copies are cut a little higher: other meshes, and the same transforms. */
  c.again(w, planeOf(0.5301));
  CHECK(c.r.objects[0].placements == list && c.r.objects[0].faces == faces);
  CHECK(listOf(c.cut, list)->version == a.version && listOf(c.cut, list)->meshVersion != a.meshVersion);
  CHECK(listOf(c.cut, faces)->version == f.version && listOf(c.cut, faces)->meshVersion != f.meshVersion);
  /* And then others. */
  c.again(w, planeOf(1.45));
  CHECK(c.r.objects[0].placements == list && listOf(c.cut, list)->version != a.version);
  const uint64_t version = listOf(c.cut, list)->version;

  /* A copy that is kept moves. */
  m.copies[19].at.at(2, 3) = 7.0;
  m.place(&w.placements[0]);
  w.placements[0].version = 2;
  c.again(w, planeOf(1.45));
  CHECK(listOf(c.cut, list)->version > version);

  /* All are kept, none is, and then the first cut again: never a version from before with other copies. */
  c.again(w, planeOf(20));
  CHECK(c.r.objects[0].state == CutState::Whole && c.r.objects[0].placements == 2 && c.cut.copies.lists.size() == 0);
  c.again(w, planeOf(-5));
  CHECK(c.r.objects[0].state == CutState::LeftOut && c.r.objects[0].placements == 0 && c.cut.copies.lists.size() == 0);
  w.placements[0] = before;
  c.again(w, planeOf(0.53));
  CHECK(c.r.objects[0].placements != list && listOf(c.cut, c.r.objects[0].placements)->version > version);
  CHECK(memcmp(before.rows.data(), w.placements[0].rows.data(), before.rows.size() * 4) == 0);

  /* An object with a mesh of its own and copies on both sides of the plane, but none in it. */
  Copied two;
  two.meshes = m.meshes;
  two.add(0, Mat4d::translation({0, 0, 5}));
  two.add(0, Mat4d::translation({0, 0, -5}));
  RenderWorld v;
  two.addList(&v, 2);
  Cut d(v, planeOf(0));
  CHECK(d.r.objects[0].state == CutState::Parted && d.r.copies.size() == 0 && d.r.objects[0].faces == 0);
  v.objects[0].mesh = 100;
  d.again(v, planeOf(0));
  CHECK(d.r.objects[0].state == CutState::Cut && d.r.objects[0].own == CutState::Cut);
  CHECK_NEAR(d.r.objects[0].area, 3.0, 1e-5); /* a regular polygon with 12 corners */
}

/* Lists and meshes that aren't there. The last cut stays as it was. */
void bad()
{
  Copied m;
  m.meshes = {ball(4)};
  m.add(0, Mat4d());
  RenderWorld w;
  m.addList(&w, 2);
  const CutPlane plane = planeAt({0, 0, 0.1}, {0, 0, 1});
  Cut c(w, plane);
  const uint64_t list = c.r.objects[0].placements;
  CutResult r;
  RenderWorld none = w;
  none.objects[0].placements = 9;
  CHECK(!c.cut.cut(none, plane, &r).ok());
  none = w;
  none.placements[0].groups[0].mesh = 9;
  CHECK(!c.cut.cut(none, plane, &r).ok());
  none.objects[0].visible = false;
  CHECK(listOf(c.cut, list) != nullptr);
  CHECK(c.cut.cut(none, plane, &r).ok() && r.objects[0].state == CutState::Hidden);
}

} // namespace

int main(int argc, char **argv)
{
  const Case cases[] = {{"objects", objects}, {"touching", touching}, {"attached", attached}, {"empty", emptyOwn}, {"limit", limit}, {"kept", kept}, {"bad", bad}};
  return runCase(argc, argv, cases, int(sizeof(cases) / sizeof(cases[0])));
}
