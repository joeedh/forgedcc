/* An object's copies in the cut (render/cut/copies.h; docs/renderer/copies.md), against an object for each copy. No GPU.
 *
 *   forgedcc_cut_copies_tests objects|touching|attached|once|first|empty|limit|triangles|
 *     dense|kept|bad
 *
 * - `objects`: random copies, turned, scaled, mirrored and flat, of three meshes, beside an ordinary object: which are kept,
 *   left out and cut, their areas, the overlaps, and the faces drawn. What copies share is in the area of the list once.
 * - `touching`: boxes side by side don't overlap, also far from the list's origin; boxes that overlap a little do.
 * - `attached`: what attached copies share with their object's mesh and with each other isn't an overlap, and is drawn once.
 * - `once`: boxes of one to three objects, own meshes, copies, mirrored and attached ones, whose areas are counted on a grid:
 *   each part of the plane counts once for an object, once for a pair, and is drawn by the first piece that has it.
 * - `first`: that piece is the first in the document's list, whatever is far away and whatever was cut before.
 * - `empty`: an object's own mesh without triangles counts for nothing beside its copies.
 * - `limit`: kMaxCutCopies are cut, and one more isn't. The first in the document's list are cut.
 * - `triangles`: the same for the limit of the triangles, and pieces that copies share count once.
 * - `dense`: with thousands of copies in nearly one spot the overlaps aren't known, and the cut ends soon.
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

/* All that is drawn in the plane, and what of it is overlaps, for a world without lists. No two faces lie on each other, so
 * the first is the area of what the objects fill together. */
struct Plain {
  double all = 0.0, shared = 0.0;
  Plain(const RenderWorld &w, const Cut &c)
  {
    for (int i = 0; i < int(w.objects.size()); i++) {
      shared += c.sharedArea(w, i);
      all += c.ownArea(w, i);
    }
    all += shared;
  }
};

/* Cuts both worlds: in each the first object is ordinary, and then come the copies. Returns how many copies are cut. */
int compare(const Copied &m, const RenderMesh &first, const CutPlane &plane)
{
  RenderWorld listed, apart, alone; /* the last one has the copies' objects without the first */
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
  m.addObjects(&alone, 2);
  const Cut a(listed, plane), b(apart, plane), d(alone, plane);
  checkDrawn(listed, a);
  std::map<uint32_t, int> cutAt; /* place -> row of a.r.copies */
  for (int i = 0; i < int(a.r.copies.size()); i++) {
    CHECK(a.r.copies[i].object == 1);
    cutAt[a.r.copies[i].place] = i;
  }
  CHECK(cutAt.size() == a.r.copies.size());
  const std::set<uint32_t> kept = keptPlaces(listed, a, 1);
  double area = 0.0, once = 0.0, most = 1.0;
  bool any = false;
  for (uint32_t i = 0; i < uint32_t(m.copies.size()); i++) {
    const CutObject &o = b.r.objects[int(i) + 1];
    CHECK((o.state == CutState::Cut) == (cutAt.count(i) == 1));
    CHECK((o.state == CutState::Whole) == (kept.count(i) == 1));
    any = any || o.state == CutState::Cut;
    area += o.area;
    if (cutAt.count(i) == 1 && o.state == CutState::Cut) {
      const CutCopy &c = a.r.copies[cutAt[i]];
      CHECK(c.area >= 0.0 && c.area <= o.area + 1e-5 * std::fmax(1.0, o.area));
      once += c.area;
      CHECK(c.open == o.open && c.wallLost == o.wallLost && c.overlapsUnknown == o.overlapsUnknown);
      CHECK(!!a.cut.find(c.face) == !!b.cut.find(o.face));
    }
  }
  most = std::fmax(1.0, area);
  const CutObject &all = a.r.objects[1];
  CHECK((all.state == CutState::Cut) == any && all.tooMany == 0 && all.own == CutState::Hidden);
  const Plain filled(alone, d);
  CHECK_NEAR(all.area, once, 1e-9 * most);
  CHECK_NEAR(all.area, filled.all, 2e-5 * most);
  CHECK_NEAR(a.r.objects[0].area, b.r.objects[0].area, 1e-5 * std::fmax(1.0, b.r.objects[0].area));

  /* What the copies share with the first object, and with each other. */
  const Plain both(apart, b);
  double withFirst = 0.0, among = 0.0;
  for (const cut::Overlap &o : a.r.overlaps) {
    CHECK(o.first <= o.second);
    (o.first == 0 ? withFirst : among) += o.area;
  }
  CHECK(a.r.overlaps.size() <= 2);
  CHECK_NEAR(withFirst, filled.all + b.r.objects[0].area - both.all, 4e-5 * most);
  CHECK_NEAR(among, filled.shared, 2e-5 * most);

  /* What is drawn. */
  double facesA = a.ownArea(listed, 0) + a.sharedArea(listed, 0) + drawnArea(a.cut, all.faces, m.object), facesB = both.all;
  for (const CutShared &s : a.r.shared) {
    facesA += s.object == 1 ? drawnArea(a.cut, s.placements, m.object) : 0.0;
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
      CHECK_NEAR(c.r.objects[0].area, 40 * 0.7 + by, by > 0 ? 39 * 4e-3 : 1e-4);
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
  CHECK_NEAR(c.r.objects[0].area, 5.28, 1e-5);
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
    CHECK_NEAR(o.area, o.second == 1 ? 0.5 * 0.2 : 0.15 * 0.1, 1e-5); /* the block and the bar have the last one both */
  }
}

/* Boxes with sides on a grid, as pieces of objects. The plane goes through all of them, and counting the grid's squares says
 * what each piece and each pair has. */
struct Squares {
  static constexpr int kSide = 16;
  static constexpr double kSquare = 0.25;
  struct Rect {
    int from[2], to[2];
    bool mirrored = false;
    bool has(int x, int y) const
    {
      return from[0] <= x && x < to[0] && from[1] <= y && y < to[1];
    }
  };
  struct Object {
    std::vector<Rect> pieces; /* its own mesh first, when it has one */
    bool own = false, attached = false, mirrored = false;
  };
  std::vector<Object> objects;
  Mat4d turn;
  uint64_t version = 1; /* of the objects' own meshes, for a cut that keeps what it made for other squares */

  static Rect random(Random *r)
  {
    Rect x;
    for (int k = 0; k < 2; k++) {
      x.from[k] = r->below(kSide - 1);
      x.to[k] = x.from[k] + 1 + r->below(std::min(8, kSide - x.from[k]));
    }
    x.mirrored = r->below(3) == 0;
    return x;
  }
  /* The matrix that makes the box of side 1 that sits on the origin into @p x. */
  static Mat4d placed(const Rect &x)
  {
    const double3 size((x.to[0] - x.from[0]) * kSquare, (x.to[1] - x.from[1]) * kSquare, 1);
    return Mat4d::translation({(x.mirrored ? x.to[0] : x.from[0]) * kSquare, x.from[1] * kSquare, 0}) *
           Mat4d::scaling({x.mirrored ? -size[0] : size[0], size[1], 1});
  }
  /* @p far: a copy at the end of each list, 10 km away. */
  RenderWorld world(bool far = false) const
  {
    RenderWorld w;
    for (int i = 0; i < int(objects.size()); i++) {
      const Object &x = objects[size_t(i)];
      const Mat4d flip = Mat4d::scaling({x.mirrored ? -1.0 : 1.0, 1, 1});
      Copied m;
      m.meshes = {boxMesh({0, 0, 0}, {1, 1, 1})};
      m.object = turn * flip;
      for (size_t k = x.own ? 1 : 0; k < x.pieces.size(); k++) {
        m.add(0, flip * placed(x.pieces[k]));
      }
      if (far) {
        m.add(0, Mat4d::translation({(x.mirrored ? 1.0 : -1.0) * (7000 + 5 * i), 7000, 0}));
      }
      m.addList(&w, uint32_t(i) + 2);
      w.placements.last().attached = x.attached;
      if (x.own) {
        w.meshes.append(baked(m.meshes[0], flip * placed(x.pieces[0])));
        w.meshes.last().id = uint64_t(i) + 1;
        w.meshes.last().version = version;
        w.objects.last().mesh = uint64_t(i) + 1;
      }
    }
    return w;
  }
  CutPlane plane() const
  {
    return planeAt(turn.point({0, 0, 0.5}), turn.direction({0, 0, 1}));
  }
  /* Checks the areas, and which piece draws what. @p far as for world(). */
  void check(const Cut &c, bool far) const
  {
    using Piece = std::pair<int, int>; /* object, and -1 or the copy's place */
    std::map<Piece, double> area, shared;
    std::map<std::pair<int, int>, double> pairs;
    const double one = kSquare * kSquare;
    for (int at = 0; at < kSide * kSide; at++) {
      std::vector<Piece> in; /* the first piece of each object */
      int found = 0;
      for (int i = 0; i < int(objects.size()); i++) {
        const Object &x = objects[size_t(i)];
        int count = 0;
        for (int k = 0; k < int(x.pieces.size()); k++) {
          if (x.pieces[size_t(k)].has(at % kSide, at / kSide)) {
            const Piece p(i, k - (x.own ? 1 : 0));
            if (count++ == 0) {
              in.push_back(p);
            }
          }
        }
        if (count > 1 && !x.attached) {
          pairs[{i, i}] += one;
          found++;
        }
      }
      for (size_t j = 0; j < in.size(); j++) {
        area[in[j]] += one;
        for (size_t i = 0; i < j; i++) {
          pairs[{in[i].first, in[j].first}] += one;
          found++;
        }
      }
      if (found > 0) {
        shared[in[0]] += one;
      }
    }
    CHECK(c.r.overlaps.size() == pairs.size());
    for (const cut::Overlap &o : c.r.overlaps) {
      CHECK_NEAR(o.area, (pairs[{o.first, o.second}]), 2e-5);
    }
    const double kFar = far ? 1.0 : 0.0; /* what the copy that is far away adds */
    for (int i = 0; i < int(objects.size()); i++) {
      double sum = kFar;
      for (const auto &[piece, its] : area) {
        sum += piece.first == i ? its : 0.0;
      }
      CHECK_NEAR(c.r.objects[i].area, sum, 2e-5);
      CHECK(!c.r.objects[i].overlapsUnknown);
    }
    for (const CutCopy &p : c.r.copies) {
      const Object &x = objects[size_t(p.object)];
      if (p.place + (x.own ? 1 : 0) < x.pieces.size()) {
        CHECK_NEAR(p.area, (area[{p.object, int(p.place)}]), 2e-5);
      }
    }
    std::map<Piece, double> drawn;
    for (const CutShared &s : c.r.shared) {
      const Mat4d object = turn * Mat4d::scaling({objects[size_t(s.object)].mirrored ? -1.0 : 1.0, 1, 1});
      if (s.mesh != 0) {
        drawn[{s.object, -1}] += areaOf(c.cut, s.mesh, object);
      }
      drawnAreas(c.cut, s.placements, object, [&](uint32_t place, double its) { drawn[{s.object, int(place)}] += its; });
    }
    /* A piece can also have a gap between two others that is as wide as a double's rounding. */
    for (const auto &[piece, its] : shared) {
      drawn[piece] += 0.0;
    }
    for (const auto &[piece, its] : drawn) {
      CHECK_NEAR(its, shared[piece], 2e-5);
    }
  }
};

/* Some objects, not all of whose pieces touch. */
Squares randomSquares(Random *r, int most)
{
  Squares s;
  s.turn = Mat4d::translation({3, -2, 1}) * r->turn();
  s.version = r->state;
  const int n = 1 + r->below(3);
  for (int i = 0; i < n; i++) {
    Squares::Object o;
    o.own = r->below(2) == 0;
    o.attached = o.own && r->below(3) == 0;
    o.mirrored = r->below(3) == 0;
    for (int k = 1 + r->below(most); k >= 0; k--) {
      o.pieces.push_back(Squares::random(r));
    }
    s.objects.push_back(o);
  }
  return s;
}

void once()
{
  /* Three crates, each a step of 0.5 along both sides from the last, and a block of another object over all of them. */
  Squares crates;
  Squares::Object three, block;
  for (int k = 0; k < 3; k++) {
    three.pieces.push_back({{2 * k, 2 * k}, {2 * k + 8, 2 * k + 8}, false});
  }
  block.own = true;
  block.pieces.push_back({{0, 5}, {12, 7}, false});
  crates.objects = {three, block};
  const Cut c(crates.world(), crates.plane());
  CHECK_NEAR(c.r.objects[0].area, 4 + 1.75 + 1.75, 1e-5);
  CHECK_NEAR(c.r.objects[1].area, 1.5, 1e-5);
  CHECK(c.r.overlaps.size() == 2);
  crates.check(c, false);

  Random r(77);
  for (int k = 0; k < 150; k++) {
    const Squares s = randomSquares(&r, 8);
    const RenderWorld w = s.world();
    Cut each(w, s.plane());
    s.check(each, false);
    each.again(w, s.plane()); /* from what was kept */
    CHECK(each.r.made == 0);
    s.check(each, false);
  }
}

void first()
{
  Random r(78);
  int moved = 0;
  Cut kept(randomSquares(&r, 4).world(), planeAt({0, 0, 0}, {0, 0, 1}));
  for (int k = 0; k < 40; k++) {
    const Squares s = randomSquares(&r, 30);
    const RenderWorld near = s.world(), far = s.world(true);
    for (int i = 0; i < int(near.placements.size()); i++) {
      const auto &a = near.placements[i].places, &b = far.placements[i].places;
      moved += !std::is_sorted(a.begin(), a.end()) || !std::is_sorted(b.begin(), b.end());
    }
    kept.again(near, s.plane());
    s.check(kept, false);
    kept.again(far, s.plane());    s.check(kept, true);
  }
  CHECK(moved > 20); /* else the lists' rows are in the document's order anyway */
}

/* The most copies, in one object and in the second of two, and in the document's order. */
void limit()
{
  Copied m;
  m.meshes = {boxMesh({0, 0, 0}, {1, 1, 1})};
  const uint32_t most = kMaxCutCopies;
  for (int i = 0; i < int(most); i++) {
    m.add(0, Mat4d::translation({1.5 * (i % 128), 1.5 * (i / 128), 0}));
  }
  m.add(0, Mat4d::translation({0, 0, 10})); /* above the plane, where it is left out, and below it */
  m.add(0, Mat4d::translation({0, 0, -10}));
  const CutPlane plane = planeAt({0, 0, 0.5}, {0, 0, 1});
  RenderWorld w;
  m.addList(&w, 2);
  Cut c(w, plane);
  CHECK(c.r.copiesInPlane == most && c.r.copies.size() == most && c.r.objects[0].tooMany == 0);
  CHECK_NEAR(c.r.objects[0].area, double(most), 1e-2);
  CHECK(keptPlaces(w, c, 0) == std::set<uint32_t>{most + 1});

  /* Another object has one more. The first has all of its copies cut, and the second none. */
  Copied one;
  one.meshes = m.meshes;
  one.add(0, Mat4d::translation({-3, 0, 0}));
  one.add(0, Mat4d::translation({-3, 0, -10}));
  one.addList(&w, 3);
  c.again(w, plane);
  CHECK(c.r.copiesInPlane == most + 1 && c.r.copies.size() == most && !c.r.tooManyTriangles);
  CHECK(c.r.objects[0].tooMany == 0 && c.r.objects[1].tooMany == 1);
  CHECK(c.r.objects[1].state == CutState::Parted && c.r.objects[1].area == 0.0 && c.r.objects[1].faces == 0);
  CHECK(keptPlaces(w, c, 1) == std::set<uint32_t>{1});
  checkDrawn(w, c);

  /* The other way round, the small one is cut, and the last copy of the large one is too many. */
  std::swap(w.objects[0], w.objects[1]);
  c.again(w, plane);
  CHECK(c.r.copies.size() == most && c.r.objects[0].state == CutState::Cut && c.r.objects[0].area > 0.9);
  const CutObject &large = c.r.objects[1];
  CHECK(large.tooMany == 1 && large.state == CutState::Cut && large.area == 0.0 && large.faces != 0);
  for (const CutCopy &copy : c.r.copies) {
    CHECK(copy.object == 0 || copy.place != most - 1);
  }
  CHECK(keptPlaces(w, c, 1) == std::set<uint32_t>{most + 1});
  checkDrawn(w, c);
}

/* The most triangles, and which copies are left out when they are given in any order. The limits are low here. */
void limitTriangles()
{
  Random r(91);
  Copied m;
  m.meshes = {boxMesh({0, 0, 0}, {1, 1, 1})};
  std::vector<int> spots;
  for (int i = 0; i < 40; i++) {
    spots.insert(spots.begin() + r.below(i + 1), i);
  }
  for (int i : spots) { /* each at a height of its own, so that no two are cut alike */
    m.add(0, Mat4d::translation({1.5 * (i % 8), 1.5 * (i / 8), 0.01 * i}));
  }
  const CutPlane plane = planeAt({0, 0, 0.5}, {0, 0, 1});
  RenderWorld w;
  w.meshes.append(boxMesh({-5, 0, 0}, {-4, 1, 1}));
  w.meshes.last().id = w.meshes.last().version = 1;
  m.addList(&w, 2);
  w.objects[0].mesh = 1;
  Cut c(w, plane);
  CHECK(c.r.copies.size() == 40 && c.r.objects[0].tooMany == 0 && !std::is_sorted(w.placements[0].places.begin(), w.placements[0].places.end()));
  CHECK_NEAR(c.r.objects[0].area, 41.0, 1e-4);
  const auto trianglesOf = [&c](const CutCopy &copy) {
    return (c.cut.find(copy.mesh)->indices.size() + c.cut.find(copy.face)->indices.size()) / 3;
  };
  const uint64_t each = trianglesOf(c.r.copies[0]);
  for (const CutCopy &copy : c.r.copies) {
    CHECK(trianglesOf(copy) == each);
  }
  const auto firstOnes = [&](uint32_t count, bool byTriangles) {
    c.again(w, plane);
    CHECK(c.r.copies.size() == count && c.r.objects[0].tooMany == 40 - count && c.r.copiesInPlane == 40);
    CHECK(c.r.tooManyTriangles == byTriangles && c.r.objects[0].state == CutState::Cut);
    CHECK((c.r.objects[0].area == 0.0) == (count < 40));
    for (const CutCopy &copy : c.r.copies) {
      CHECK(copy.place < count);
    }
    checkDrawn(w, c);
  };
  c.cut.limits.triangles = 7 * each; /* the seventh reaches it */
  firstOnes(7, true);
  CHECK(c.r.made == 0);
  c.cut.limits.triangles = 7 * each + 1;
  firstOnes(8, true);
  c.cut.limits.triangles = 40 * each;
  firstOnes(40, false);
  c.cut.limits = {5, 7 * each};
  firstOnes(5, false);
  c.cut.limits = {8, 7 * each};
  firstOnes(7, true);

  /* Copies that are cut alike share a piece, which counts once, and so do those of two objects. */
  Copied alike;
  alike.meshes = m.meshes;
  for (int i = 0; i < 30; i++) {
    alike.add(0, Mat4d::translation({1.5 * i, 0, 0}));
  }
  RenderWorld two;
  alike.addList(&two, 2);
  alike.object = Mat4d::translation({0, 20, 0});
  alike.addList(&two, 3);
  c.cut.limits = {60, each + 1};
  c.again(two, plane);
  CHECK(c.r.copies.size() == 60 && c.r.objects[0].tooMany == 0 && c.r.objects[1].tooMany == 0);
  c.cut.limits = {60, each};
  c.again(two, plane);
  CHECK(c.r.copies.size() == 1 && c.r.objects[0].tooMany == 29 && c.r.objects[1].tooMany == 30);
}

/* Too many outlines in one spot: the cut gives up on their overlaps, before it needs much time or memory. Each bound is
 * reached alone, and what is just as large but below it is still known. */
void dense()
{
  const CutPlane plane = planeAt({0, 0, 0.5}, {0, 0, 1});
  const auto nearly = [&](int count) {
    Copied m;
    m.meshes = {boxMesh({0, 0, 0}, {1, 1, 1})};
    for (int i = 0; i < count; i++) {
      m.add(0, Mat4d::translation({0.0012 * i, 0.0012 * i, 0}));
    }
    RenderWorld w;
    m.addList(&w, 2);
    return w;
  };
  Cut c(nearly(100), plane);
  CHECK(!c.r.objects[0].overlapsUnknown && c.r.overlaps.size() == 1);
  CHECK_NEAR(c.r.objects[0].area, 1.0 + 99 * (1.0 - 0.9988 * 0.9988), 1e-5);
  /* 2 million crossings (kMaxSplits). The areas are then each copy's whole face. */
  const RenderWorld many = nearly(2000);
  c.again(many, plane);
  CHECK(c.r.objects[0].overlapsUnknown && c.r.overlaps.size() == 0 && c.r.shared.size() == 0 && c.r.copies.size() == 2000);
  CHECK_NEAR(c.r.objects[0].area, 2000.0, 2e-2);
  for (const CutCopy &copy : c.r.copies) {
    CHECK(copy.overlapsUnknown && copy.face != 0 && copy.area > 0.999);
  }
  checkDrawn(many, c);

  /* Copies that lie on each other, beside small ones: `small` boxes in them, or bars across them. */
  const auto piled = [&](int count, int small, const double3 &low, const double3 &high) {
    Copied m;
    m.meshes = {boxMesh({0, 0, 0}, {1, 1, 1}), boxMesh(low, high)};
    for (int i = 0; i < count; i++) {
      m.add(0, Mat4d());
    }
    for (int i = 0; i < small; i++) {
      m.add(1, high[0] > 1.0 ? Mat4d::translation({0, 0.009 * i, 0})
                             : Mat4d::translation({0.0135 * (i % 70), 0.0135 * (i / 70), 0}));
    }
    RenderWorld w;
    m.addList(&w, 2);
    w.meshes.last().version = high[0] > 1.0 ? 3 : 2; /* the cut keeps meshes by version */
    return w;
  };
  const double3 low(0.02, 0.02, 0), high(0.03, 0.03, 1), barLow(-0.5, 0.05, 0), barHigh(1.5, 0.055, 1);
  c.again(piled(4000, 100, low, high), plane);
  CHECK(!c.r.objects[0].overlapsUnknown);
  CHECK_NEAR(c.r.objects[0].area, 1.0, 1e-5);
  c.again(piled(12000, 3600, low, high), plane); /* 32 million entries in cells (kMaxOwners) */
  CHECK(c.r.objects[0].overlapsUnknown);
  c.again(piled(4000, 100, barLow, barHigh), plane);
  CHECK(!c.r.objects[0].overlapsUnknown);
  CHECK_NEAR(c.r.objects[0].area, 1.0 + 100 * 0.005, 1e-5);
  c.again(piled(16000, 100, barLow, barHigh), plane); /* 6 million walls (kMaxWalls) */
  CHECK(c.r.objects[0].overlapsUnknown);

  /* Objects in one spot, and more than 8 million pairs of them (kMaxPairs). */
  for (const int count : {200, 4200}) {
    Copied m;
    m.meshes = {boxMesh({0, 0, 0}, {1, 1, 1})};
    for (int i = 0; i < count; i++) {
      m.add(0, Mat4d());
    }
    RenderWorld w;
    m.addObjects(&w, 1);
    c.again(w, plane);
    CHECK(c.r.objects[0].overlapsUnknown == (count > 200));
    CHECK(int(c.r.overlaps.size()) == (count > 200 ? 0 : count * (count - 1) / 2));
  }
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
  const Case cases[] = {{"objects", objects}, {"touching", touching}, {"attached", attached},
                        {"once", once}, {"first", first}, {"empty", emptyOwn}, {"limit", limit}, {"triangles", limitTriangles}, {"dense", dense}, {"kept", kept}, {"bad", bad}};
  return runCase(argc, argv, cases, int(sizeof(cases) / sizeof(cases[0])));
}
