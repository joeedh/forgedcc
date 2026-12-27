/* Arranging outlines in the plane (render/cut/arrange.h), and what it costs with many of them, without a clock. No GPU.
 *
 *   forgedcc_cut_arrange_tests outlines|order|frame|corners|sweeps|crossings|rounds
 *
 * - `outlines`: random outlines, against a triangulation of the same points in plain order: the same triangles, cells, owners
 *   and filled parts.
 * - `order`: how many triangles each new point replaces, for a large outline around many small ones.
 * - `frame`: faces that overlap are split at the same points, whatever the order of the faces' triangles.
 * - `corners`: a face's corners become vertices in the order they come, and large corner numbers cost nothing.
 * - `sweeps`: how many boxes are compared with each other, for rows of bodies along each axis and a diagonal.
 * - `crossings`: outlines that cross give the same result whichever axis the sweep goes along.
 * - `rounds`: segments that nearly lie on each other, whose halves cross again after a split. */
#include "cut_cases.h"

#include "forgedcc/render/cut/arrange.h"
#include "forgedcc/render/cut/cells.h"
#include "forgedcc/render/cut/overlap.h"

#include "ubertopo/geom/cdt/constrain.h"

#include <algorithm>
#include <cmath>
#include <set>

using namespace cuttest;
using forgedcc::render::cut::arrange;
using forgedcc::render::cut::Arrangement;
using forgedcc::render::cut::Border;
using forgedcc::render::cut::insertionOrder;
using forgedcc::render::cut::kMaxRounds;
using forgedcc::render::cut::Piece;
namespace cdt = ubertopo::geom::cdt;

namespace {

/* An outline through @p points, the solid on its left, or on its right with @p turned. */
void addOutline(Vector<Piece> *pieces, const std::vector<double2> &points, int object = 0, bool turned = false)
{
  for (size_t i = 0; i < points.size(); i++) {
    const double2 a = points[i], b = points[(i + 1) % points.size()];
    Piece p{double2(float(a[0]), float(a[1])), double2(float(b[0]), float(b[1])), object};
    if (turned) {
      std::swap(p.a, p.b);
    }
    pieces->append(p);
  }
}

std::vector<double2> circle(const double2 &middle, double radius, int corners, double turn = 0.0)
{
  std::vector<double2> p;
  for (int i = 0; i < corners; i++) {
    const double a = 2 * 3.14159265358979 * i / corners + turn;
    p.push_back(middle + double2(std::cos(a), std::sin(a)) * radius);
  }
  return p;
}

std::vector<double2> rectangle(const double2 &low, const double2 &size)
{
  return {low, low + double2(size[0], 0), low + size, low + double2(0, size[1])};
}

/* Each point's rank among all, by x and then y. */
std::vector<uint32_t> ranksOf(std::span<const double2> p)
{
  std::vector<uint32_t> sorted(p.size()), rank(p.size());
  for (uint32_t i = 0; i < uint32_t(p.size()); i++) {
    sorted[i] = i;
  }
  std::sort(sorted.begin(), sorted.end(), [&](uint32_t a, uint32_t b) {
    return p[a][0] != p[b][0] ? p[a][0] < p[b][0] : p[a][1] < p[b][1];
  });
  for (uint32_t i = 0; i < uint32_t(p.size()); i++) {
    rank[sorted[i]] = i;
  }
  return rank;
}

/* @p r with its triangles and cells made again, the points inserted by their numbers. False when no triangle exists. */
bool inPlainOrder(Arrangement *r)
{
  const uint32_t n = uint32_t(r->points.size());
  const std::span<const double2> points(r->points.data(), n);
  const std::vector<uint32_t> rank = ranksOf(points);
  std::vector<uint32_t> order(n);
  for (uint32_t i = 0; i < n; i++) {
    order[i] = i;
  }
  cdt::Triangulation<double> tr(points, rank);
  const uint32_t used = tr.init(order);
  for (uint32_t k = used; k < n && used > 0; k++) {
    CHECK(tr.insert(k, k - 1));
  }
  if (used == 0) {
    return false;
  }
  cdt::Constrainer<double> constrainer(tr);
  for (const Border &e : r->borders) {
    CHECK(constrainer.insert(e.a, e.b) == cdt::ConstrainResult::Ok);
  }
  r->triangles.clear();
  r->cellOf.clear();
  r->cells = 0;
  std::vector<int> cell(tr.tris.size(), -1);
  std::vector<uint32_t> stack;
  for (uint32_t t = 0; t < uint32_t(tr.tris.size()); t++) {
    if (tr.tris[t].dead || cell[t] >= 0) {
      continue;
    }
    cell[t] = r->cells;
    stack.push_back(t);
    while (!stack.empty()) {
      const cdt::Tri &x = tr.tris[stack.back()];
      stack.pop_back();
      if (tr.is_ghost(x)) {
        r->outer = r->cells;
      }
      else {
        for (const uint32_t v : x.v) {
          r->triangles.append(v);
        }
        r->cellOf.append(r->cells);
      }
      for (int i = 0; i < 3; i++) {
        if (x.n[i] != cdt::kNone && (x.cons & (1u << i)) == 0 && cell[x.n[i]] < 0) {
          cell[x.n[i]] = r->cells;
          stack.push_back(x.n[i]);
        }
      }
    }
    r->cells++;
  }
  for (Border &e : r->borders) {
    uint32_t slot;
    e.left = cell[constrainer.find_edge(e.a, e.b, &slot)];
    e.right = cell[constrainer.find_edge(e.b, e.a, &slot)];
  }
  return true;
}

/* What an arrangement says, whatever the order of its triangles and the numbers of its cells: each triangle, from its
 * lowest corner, with the objects that fill it, and for each border how many fill its left and its right. */
struct Filled {
  std::set<std::vector<uint32_t>> triangles;
  std::vector<size_t> sides;
  int cells = 0;
  size_t full = 0;

  Filled(const Arrangement &r, int objects) : cells(r.cells)
  {
    const auto closed = [](int, std::span<const double2> points, Vector<uint8_t> *open) {
      open->clear();
      open->resize(points.size());
    };
    const auto owners = forgedcc::render::cut::ownersOf(r, objects, closed);
    for (int t = 0; t < int(r.cellOf.size()); t++) {
      const uint32_t *p = r.triangles.data() + t * 3;
      std::vector<uint32_t> x(p, p + 3);
      std::rotate(x.begin(), std::min_element(x.begin(), x.end()), x.end());
      const std::span<const int> of = owners.of(r.cellOf[t]);
      full += of.empty() ? 0 : 1;
      x.insert(x.end(), of.begin(), of.end());
      CHECK(triangles.insert(x).second);
    }
    for (const Border &e : r.borders) {
      sides.push_back(owners.of(e.left).size());
      sides.push_back(owners.of(e.right).size());
    }
  }
};

/* Clusters of outlines that cross, nest, or touch at points and along edges, far apart or near, some open or flat. */
Vector<Piece> randomOutlines(Random &r, int objects, bool many)
{
  Vector<Piece> pieces;
  const bool lattice = r.below(5) < 2;
  const double span = std::pow(10.0, r.between(0, 5));
  for (int g = 0, groups = 1 + r.below(5); g < groups; g++) {
    const double2 middle(r.between(-span, span), r.between(-span, span));
    for (int i = 0, n = many ? 40 : 1 + r.below(6); i < n; i++) {
      double2 at = middle + double2(r.between(-2, 2), r.between(-2, 2));
      if (lattice) {
        at = double2(std::round(at[0]), std::round(at[1]));
      }
      const int kind = r.below(8), object = r.below(objects);
      const bool turned = r.below(3) == 0;
      if (kind < 3) {
        const int corners = many ? 40 : 3 + r.below(30);
        addOutline(&pieces, circle(at, lattice ? 1.0 : r.between(0.05, 2.5), corners, lattice ? 0.0 : r.between(0, 6)), object, turned);
      }
      else if (kind < 5) {
        const double2 size = lattice ? double2(1 + r.below(3), 1) : double2(r.between(0.01, 4), r.between(0.001, 3));
        addOutline(&pieces, rectangle(at, size), object, turned);
      }
      else if (kind == 5) { /* crosses itself */
        std::vector<double2> p;
        for (int k = 0, corners = 3 + r.below(8); k < corners; k++) {
          p.push_back(at + double2(r.between(-2, 2), r.between(-2, 2)));
        }
        addOutline(&pieces, p, object, turned);
      }
      else if (kind == 6) { /* open */
        addOutline(&pieces, circle(at, 1.0, 8), object, turned);
        pieces.pop_back();
      }
      else { /* a flat one */
        addOutline(&pieces, {at, at + double2(1, 1)}, object, turned);
      }
    }
  }
  return pieces;
}

void outlines()
{
  size_t full = 0, most = 0;
  int large = 0, crossed = 0;
  for (int k = 0; k < 1500; k++) {
    Random r(uint64_t(k) + 400);
    const int objects = 1 + r.below(4);
    const Vector<Piece> pieces = randomOutlines(r, objects, k % 50 == 0);
    const Arrangement have = arrange(std::span<const Piece>(pieces.data(), pieces.size()));
    CHECK(have.ok);
    Arrangement plain = have;
    if (!have.ok || !inPlainOrder(&plain)) {
      CHECK(have.cells == 0);
      continue;
    }
    const Filled a(have, objects), b(plain, objects);
    CHECK(a.triangles == b.triangles && a.sides == b.sides && a.cells == b.cells);
    full += a.full;
    crossed += have.crossings > 0;
    large += have.points.size() > 4096;
    most = std::max(most, size_t(have.points.size()));
  }
  printf("%zu filled triangles, %d with crossings, %d with over 4,096 points, at most %zu\n", full, crossed, large, most);
  CHECK(full > 10000 && crossed > 300 && large > 5);
}

/* The number of triangles that each point replaces when it is inserted, on average, in the order arrange() has. */
double replacedByEach(std::span<const double2> points)
{
  const Vector<uint32_t> order = insertionOrder(points);
  const uint32_t n = uint32_t(points.size());
  CHECK(order.size() == n);
  const std::vector<uint32_t> rank = ranksOf(points);
  cdt::Triangulation<double> tr(points, rank);
  const uint32_t used = tr.init(std::span<const uint32_t>(order.data(), n));
  CHECK(used > 0);
  uint64_t replaced = 0;
  for (uint32_t k = used; k < n; k++) {
    const uint32_t p = order.data()[k];
    if (!tr.insert(p, order.data()[k - 1])) {
      CHECK(!"a point twice");
      return 0.0;
    }
    /* The hole that the replaced triangles leave has two sides more than them, and each has a new triangle at the point. */
    const uint32_t start = tr.vertex_tri(p);
    uint32_t t = start, around = 0;
    do {
      t = tr.tris[t].n[(tr.index_of(t, p) + 1) % 3];
      around++;
    } while (t != start);
    replaced += around - 2;
  }
  return double(replaced) / (n - used);
}

void order()
{
  /* Ground with 5,000 points on top, and 500 squares below them. */
  std::vector<double2> ground = {{0, -20}, {1500, -20}};
  for (int i = 5000; i >= 0; i--) {
    ground.push_back({1500.0 * i / 5000, 3 * std::sin(i * 0.012)});
  }
  for (int i = 0; i < 500; i++) {
    const std::vector<double2> pole = rectangle(double2(i * 3 + 1.0, -6), double2(0.3, 1));
    ground.insert(ground.end(), pole.begin(), pole.end());
  }
  /* A circle of 2,000 points round 2,000 small ones. */
  std::vector<double2> round = circle({0, 0}, 100, 2000);
  for (int i = 0; i < 2000; i++) {
    const std::vector<double2> small = circle(double2((i % 45 - 22) * 3.0, (i / 45 - 22) * 3.0), 1.0, 5, i);
    round.insert(round.end(), small.begin(), small.end());
  }
  /* One outline that goes to and fro. */
  std::vector<double2> comb;
  for (int i = 0; i < 4000; i++) {
    comb.push_back({i * 0.5, (i / 2) % 2 == 0 ? 0.0 : 50.0});
  }
  std::vector<double2> ring = circle({3, 1}, 1, 674);
  for (const std::vector<double2> *points : {&ground, &round, &comb, &ring}) {
    const double each = replacedByEach(std::span<const double2>(points->data(), points->size()));
    printf("%zu points: each replaces %.1f triangles\n", points->size(), each);
    CHECK(each < 8.0); /* 4 in an order that is random throughout */
  }
  /* Every point once, for few and for many, and also when all are in one place. */
  for (const int n : {0, 1, 2, 31, 32, 2048, 9000}) {
    std::vector<double2> points;
    for (int i = 0; i < n; i++) {
      points.push_back(n == 2048 ? double2(1, 1) : double2(i % 90, i / 90));
    }
    const Vector<uint32_t> given = insertionOrder(points);
    std::set<uint32_t> seen(given.begin(), given.end());
    CHECK(int(given.size()) == n && int(seen.size()) == n && (n == 0 || *seen.rbegin() == uint32_t(n) - 1));
  }
}

/* The faces of a group are placed in a frame near one of them. Were that at the face's first vertex, another order of its
 * triangles would move every corner by a rounding error. */
void frame()
{
  Random r(31);
  for (int k = 0; k < 200; k++) {
    const CutPlane plane = planeAt({0, 0, 0}, r.direction());
    const RenderMesh meshes[2] = {ball(5), boxMesh({-1, -1, -1}, {1, 1, 1})};
    forgedcc::render::cut::ClosedMesh closed[2];
    forgedcc::render::cut::Section sections[2];
    RenderMesh faces[2], turned[2];
    std::vector<forgedcc::render::cut::FaceInput> group, other;
    for (int i = 0; i < 2; i++) {
      forgedcc::render::cut::FaceInput f;
      f.object = f.body = i;
      f.world = Mat4d::translation(r.direction() * 0.3) * r.turn();
      CHECK(forgedcc::render::cut::planeInFrame(plane, f.world, &f.plane));
      const double tolerance = forgedcc::render::cut::snapTolerance(meshes[i]);
      closed[i] = forgedcc::render::cut::closedPart(meshes[i], tolerance);
      sections[i] = forgedcc::render::cut::traceSection(closed[i], f.plane, tolerance);
      CHECK(forgedcc::render::cut::fillSection(sections[i], closed[i], f.plane, &faces[i]));
      /* the same triangles, the last one first, with a vertex for each corner */
      for (int c = 0; c < int(faces[i].indices.size()); c++) {
        const int at = int(faces[i].indices.size()) - 3 - c / 3 * 3 + c % 3;
        const float3 p = faces[i].position(faces[i].indices[at]);
        for (int x = 0; x < 3; x++) {
          turned[i].positions.append(p[x]);
        }
        turned[i].indices.append(uint32_t(c));
      }
      f.section = &sections[i];
      f.closed = &closed[i];
      f.face = &faces[i];
      group.push_back(f);
      f.face = &turned[i];
      other.push_back(f);
    }
    const auto a = forgedcc::render::cut::splitOverlaps(group, plane);
    const auto b = forgedcc::render::cut::splitOverlaps(other, plane);
    CHECK(a.ok && b.ok && a.overlaps.size() == 1 && b.overlaps.size() == 1 && a.faces.size() == b.faces.size());
    CHECK(a.shared.size() == 1 && b.shared.size() == 1);
    for (int i = 0; i < int(a.faces.size()) && i < int(b.faces.size()); i++) {
      const auto &p = a.faces[i].mesh.positions, &q = b.faces[i].mesh.positions;
      CHECK(p.size() == q.size() && std::equal(p.begin(), p.end(), q.begin()));
    }
    CHECK(a.overlaps[0].area == b.overlaps[0].area);
  }
}

void corners()
{
  RenderMesh m;
  for (int face = 0; face < 1000; face++) {
    const double3 normal(0, 0, face % 2 == 0 ? 1 : -1);
    forgedcc::render::cut::FaceBuilder builder(&m, normal, size_t(face % 7));
    const uint32_t first = m.vertexCount();
    for (int i = 0; i < 40; i++) {
      /* Each corner twice. A small group's numbers, one after the other, or those of a group with 4 billion, whose table has
       * no room for one entry each. */
      const uint32_t far = 0xffffffffu - uint32_t(face) * 1000003u, n = uint32_t(i % 20);
      const uint32_t key = face % 3 == 0 ? n : face % 3 == 1 ? far - n : far - n * 65536u;
      const uint32_t v = builder.corner(key, [&] { return float3(float(i), float(face), 0.0f); });
      CHECK(v == first + uint32_t(i % 20));
    }
    CHECK(m.vertexCount() == first + 20 && m.position(first + 7)[0] == 7.0f && m.position(first + 7)[1] == float(face));
  }
}

void sweeps()
{
  const CutPlane plane = planeAt({0, 0, 0.5}, {0, 0, 1});
  double3 u, v;
  forgedcc::render::cut::planeAxes(plane.normal, &u, &v);
  const RenderMesh box = boxMesh({0, 0, 0}, {1, 1, 1});
  const double tolerance = forgedcc::render::cut::snapTolerance(box);
  const auto closed = forgedcc::render::cut::closedPart(box, tolerance);
  const auto section = forgedcc::render::cut::traceSection(closed, plane, tolerance);
  RenderMesh face;
  CHECK(forgedcc::render::cut::fillSection(section, closed, plane, &face));
  const int n = 2000;
  const double3 ways[] = {u, v, u + v, u - v};
  for (const double3 &way : ways) {
    for (const bool one : {false, true}) {
      Vector<Piece> pieces;
      std::vector<forgedcc::render::cut::FaceInput> faces;
      for (int i = 0; i < n; i++) {
        /* They overlap their neighbours; with `one`, a long one lies across all. */
        Mat4d world = Mat4d::translation(way * (i * 0.75));
        if (one && i == 0) {
          world = Mat4d::translation(way * (n * 0.375)) * Mat4d::scaling({1 + n * std::fabs(way[0]), 1 + n * std::fabs(way[1]), 1}) *
                  Mat4d::translation({-0.5, -0.5, 0});
        }
        const double3 corners[4] = {{0, 0, 0}, {1, 0, 0}, {1, 1, 0}, {0, 1, 0}};
        for (int k = 0; k < 4; k++) {
          const double3 a = world.point(corners[k]), b = world.point(corners[(k + 1) % 4]);
          pieces.append({double2(a.dot(u), a.dot(v)), double2(b.dot(u), b.dot(v)), i});
        }
        forgedcc::render::cut::FaceInput f;
        f.object = f.body = i;
        f.world = world;
        CHECK(forgedcc::render::cut::planeInFrame(plane, world, &f.plane));
        f.section = &section;
        f.closed = &closed;
        f.face = &face;
        faces.push_back(f);
      }
      uint64_t compared = 0;
      const auto groups = forgedcc::render::cut::facesThatMeet(faces, plane, &compared);
      CHECK(groups.size() == 1 && int(groups[0].size()) == n);
      const Arrangement r = arrange(std::span<const Piece>(pieces.data(), pieces.size()));
      CHECK(r.ok);
      const double perFace = double(compared) / n, perBorder = double(r.compared) / double(pieces.size());
      printf("along (%g, %g)%s: %.1f boxes compared for each face, %.1f for each border\n", way.dot(u), way.dot(v),
             one ? " with a long one" : "", perFace, perBorder);
      CHECK(perFace < 4 && perBorder < 40);
    }
  }
}

/* Outlines that cross give the same whichever axis the sweep goes along, down to the last digit. */
void crossings()
{
  int crossed = 0, failed = 0;
  for (int k = 0; k < 1000; k++) {
    Random r(uint64_t(k) + 9000);
    const Vector<Piece> pieces = randomOutlines(r, 1 + r.below(4), k % 20 == 0);
    const std::span<const Piece> all(pieces.data(), pieces.size());
    const Arrangement x = arrange(all, kMaxRounds, 0), y = arrange(all, kMaxRounds, 1);
    CHECK(x.ok == y.ok && x.rounds == y.rounds && x.crossings == y.crossings && x.cells == y.cells);
    CHECK(x.points.size() == y.points.size() && x.borders.size() == y.borders.size());
    CHECK(std::equal(x.points.begin(), x.points.end(), y.points.begin(), y.points.end(),
                     [](const double2 &a, const double2 &b) { return a[0] == b[0] && a[1] == b[1]; }));
    CHECK(std::equal(x.triangles.begin(), x.triangles.end(), y.triangles.begin(), y.triangles.end()));
    crossed += x.crossings;
    failed += !x.ok;
  }
  printf("%d crossings, %d not arranged\n", crossed, failed);
  CHECK(crossed > 10000);
}

/* Four segments of a mesh of 400 crossing bodies, whose cut face stayed open with 4 rounds. */
void rounds()
{
  const float ends[4][4] = {{-1.57601981e-16f, -0.857945204f, 0.0129651753f, -0.857605696f},
                            {-0.0371390581f, -0.827121556f, 0.000208452475f, -0.85000813f},
                            {0.0f, -1.0f, 0.0f, -0.71989435f},
                            {0.0f, -0.237861499f, 0.0f, -1.0f}};
  Vector<Piece> pieces;
  for (const float(&e)[4] : ends) {
    pieces.append({double2(e[0], e[1]), double2(e[2], e[3])});
  }
  const std::span<const Piece> all(pieces.data(), pieces.size());
  const Arrangement r = arrange(all);
  printf("%d rounds, %d crossings\n", r.rounds, r.crossings);
  CHECK(r.ok && r.rounds > 4 && r.crossings > 0 && r.cells > 0);
  CHECK(!arrange(all, r.rounds - 1).ok);

  /* Boxes on a grid, turned together: many of their sides nearly lie on each other. */
  Random random(5);
  int most = 0;
  for (int k = 0; k < 20; k++) {
    pieces.clear();
    const double turn = random.between(0, 6), c = std::cos(turn), s = std::sin(turn);
    for (int i = 0; i < 90; i++) {
      const double x = 0.25 * random.below(16), y = 0.25 * random.below(16);
      const double w = 0.25 * (1 + random.below(8)), h = 0.25 * (1 + random.below(8));
      double2 p[4] = {double2(x, y), double2(x + w, y), double2(x + w, y + h), double2(x, y + h)};
      for (double2 &q : p) {
        q = double2(c * q[0] - s * q[1] + 3.0, s * q[0] + c * q[1] - 2.0);
      }
      for (int j = 0; j < 4; j++) {
        pieces.append({p[j], p[(j + 1) % 4], i});
      }
    }
    const Arrangement grid = arrange(std::span<const Piece>(pieces.data(), pieces.size()));
    CHECK(grid.ok);
    most = std::max(most, grid.rounds);
  }
  printf("at most %d rounds for boxes on a grid\n", most);
  CHECK(most > 4);
}

} // namespace

int main(int argc, char **argv)
{
  const Case cases[] = {{"outlines", outlines}, {"order", order}, {"frame", frame}, {"corners", corners}, {"sweeps", sweeps},
                        {"crossings", crossings}, {"rounds", rounds}};
  return runCase(argc, argv, cases, int(sizeof(cases) / sizeof(cases[0])));
}
