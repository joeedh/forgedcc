#include "forgedcc/render/cut/arrange.h"

#include "forgedcc/render/cut/blocks.h"
#include "forgedcc/render/cut/key_table.h"
#include "forgedcc/render/cut/sweep.h"

#include "litestl/math/predicates.h"
#include "ubertopo/geom/cdt/cdt.h"

#include <algorithm>
#include <bit>
#include <cmath>

namespace forgedcc::render::cut {

using litestl::math::pred::orient2d;
using litestl::util::Vector;
namespace cdt = ubertopo::geom::cdt;

namespace {

class Arranger {
public:
  Arranger(std::span<const Piece> pieces, int sweep) : sweep_(sweep), welded_(pieces.size())
  {
    r.ends.ensure_capacity(pieces.size() * 2);
    for (const Piece &p : pieces) {
      const uint32_t a = pointAt(p.a), b = pointAt(p.b);
      r.ends.append(a);
      r.ends.append(b);
      if (!p.spacesOnly) {
        addWall({a, b, p.object, 0, 1, 0, p.limit, {}, 0});
      }
      if (p.spaces.any()) {
        addWall({a, b, p.object, 0, 0, 0, p.limit, p.spaces, 1});
      }
    }
    r.givenPoints = uint32_t(r.points.size());
  }
  Arrangement run(int maxRounds)
  {
    mergeWalls();
    r.parts = splitIntoParts(&r.walls);
    mergeWalls();
    while (splitCrossings()) {
      if (r.rounds == maxRounds || tooMany_) {
        r.ok = false;
        return static_cast<Arrangement &&>(r);
      }
      if (r.rounds == kExactRounds) { /* and they still cross */
        near_ = nearDistance();
      }
      r.rounds++;
      mergeWalls();
    }
    r.ok = triangulate();
    return static_cast<Arrangement &&>(r);
  }

private:
  Arrangement r;
  int sweep_;
  /* Not 0 when kExactRounds weren't enough: a point that is no further from a border than this splits it. */
  double near_ = 0.0;
  bool tooMany_ = false;
  KeyTable<2> welded_;

  uint32_t pointAt(double2 p)
  {
    p = p + double2(0.0, 0.0); /* -0 as 0 */
    const uint32_t i = welded_.add({{std::bit_cast<uint64_t>(p[0]), std::bit_cast<uint64_t>(p[1])}});
    if (i == r.points.size()) {
      r.points.append(p);
    }
    return i;
  }
  void addWall(Wall w)
  {
    if (w.a > w.b) {
      std::swap(w.a, w.b);
      std::swap(w.left, w.right);
      w.spaces = w.spaces.turned();
    }
    if (w.a != w.b) {
      r.walls.append(w);
    }
  }
  /* Sorts the walls, makes one of those with the same ends, object and part, and lists the borders. */
  void mergeWalls()
  {
    auto same = [](const Wall &x, const Wall &y) {
      return x.a == y.a && x.b == y.b && x.object == y.object && x.part == y.part && x.spaces == y.spaces;
    };
    std::sort(r.walls.begin(), r.walls.end(), [](const Wall &x, const Wall &y) {
      return x.a != y.a ? x.a < y.a : x.b != y.b ? x.b < y.b : x.object != y.object ? x.object < y.object :
             x.part != y.part ? x.part < y.part :
             x.spaces.behind != y.spaces.behind ? x.spaces.behind < y.spaces.behind : x.spaces.front < y.spaces.front;
    });
    size_t kept = 0;
    Wall *w = r.walls.data();
    for (size_t i = 0; i < r.walls.size(); i++) {
      if (kept > 0 && same(w[kept - 1], w[i])) {
        w[kept - 1].left += w[i].left;
        w[kept - 1].right += w[i].right;
        w[kept - 1].times += w[i].times;
        w[kept - 1].limit = std::fmax(w[kept - 1].limit, w[i].limit);
      }
      else {
        w[kept++] = w[i];
      }
    }
    r.walls.resize(kept);
    r.borders.clear();
    for (uint32_t i = 0; i < uint32_t(kept); i++) {
      if (i == 0 || w[i - 1].a != w[i].a || w[i - 1].b != w[i].b) {
        r.borders.append({w[i].a, w[i].b, i, 0, 0, 0});
      }
      r.borders.last().count++;
    }
  }
  double nearDistance() const
  {
    double most = 0.0;
    for (const double2 &p : r.points) {
      most = std::fmax(most, std::fmax(std::fabs(p[0] - r.points[0][0]), std::fabs(p[1] - r.points[0][1])));
    }
    return most * kNear;
  }
  /* Splits borders where they cross or where one ends on another. False when none did. With tooMany_ set it hasn't. */
  bool splitCrossings();
  bool triangulate();
};

bool Arranger::splitCrossings()
{
  struct Box : Box2 {
    uint32_t border;
  };
  struct Crossing {
    uint32_t first, second; /* borders */
  };
  struct Split {
    uint32_t border;
    double along;
    uint32_t point;
  };
  const uint32_t n = uint32_t(r.borders.size());
  Vector<Box> boxes;
  Vector<Split> splits;
  boxes.ensure_capacity(n);
  for (uint32_t i = 0; i < n; i++) {
    const double2 a = r.points[r.borders[i].a], b = r.points[r.borders[i].b];
    boxes.append({{double2(std::fmin(a[0], b[0]) - near_, std::fmin(a[1], b[1]) - near_),
                   double2(std::fmax(a[0], b[0]) + near_, std::fmax(a[1], b[1]) + near_)},
                  i});
  }
  const int axis = sweep_ < 0 ? sweepAxis(boxes) : sweep_, across = 1 - axis;
  const auto sortAlong = [&boxes](int k) {
    std::sort(boxes.begin(), boxes.end(), [k](const Box &a, const Box &b) { return a.low[k] < b.low[k]; });
  };
  sortAlong(axis);
  Vector<Crossing> crossings;
  auto put = [&](uint32_t border, uint32_t point) {
    const Border &e = r.borders[border];
    if (point != e.a && point != e.b) {
      const double2 a = r.points[e.a], d = r.points[e.b] - a;
      splits.append({border, (r.points[point] - a).dot(d), point});
    }
  };
  /* Whether @p p lies on the segment from a to b, with the box @p box and with @p side as its orientation there. Once near_
   * is set, also when it is near it, but not near an end: a split there would make a longer segment again. */
  const double near = near_;
  auto on = [near](const Box &box, const double2 &a, const double2 &b, const double2 &p, int side) {
    if (side != 0 && near == 0.0) {
      return false;
    }
    if (near == 0.0) {
      return box.low[0] <= p[0] && p[0] <= box.high[0] && box.low[1] <= p[1] && p[1] <= box.high[1];
    }
    const double2 d = b - a, x = p - a, y = p - b;
    const double along = x.dot(d), length = d.dot(d), most = near * near;
    if (!(along > 0.0 && along < length)) {
      return false;
    }
    const double off = x[0] * d[1] - x[1] * d[0];
    return side == 0 || (off * off <= most * length && x.dot(x) > most && y.dot(y) > most);
  };
  for (uint32_t i = 0; i < n; i++) {
    if (splits.size() + 2 * crossings.size() > kMaxSplits) {
      tooMany_ = true;
      return true;
    }
    const Box &s = boxes.data()[i];
    for (uint32_t j = i + 1; j < n && boxes.data()[j].low[axis] <= s.high[axis]; j++) {
      const Box &t = boxes.data()[j];
      r.compared++;
      if (s.low[across] > t.high[across] || t.low[across] > s.high[across]) {
        continue;
      }
      const Border es = r.borders[s.border], et = r.borders[t.border];
      const double2 a = r.points[es.a], b = r.points[es.b], c = r.points[et.a], d = r.points[et.b];
      const int oc = orient2d(a, b, c), od = orient2d(a, b, d), oa = orient2d(c, d, a), ob = orient2d(c, d, b);
      const size_t before = splits.size();
      if (on(s, a, b, c, oc)) {
        put(s.border, et.a);
      }
      if (on(s, a, b, d, od)) {
        put(s.border, et.b);
      }
      if (on(t, c, d, a, oa)) {
        put(t.border, es.a);
      }
      if (on(t, c, d, b, ob)) {
        put(t.border, es.b);
      }
      if (oc * od < 0 && oa * ob < 0 && splits.size() == before) {
        crossings.append({s.border, t.border});
      }
    }
  }
  /* A crossing's point is rounded along the first of the two, and later rounds depend on the points' numbers. So they are
   * made in the order along x whatever the axis is, and the axis changes no result. */
  if (axis == 1 && crossings.size() > 0) {
    std::sort(boxes.begin(), boxes.end(), [](const Box &a, const Box &b) { return a.border < b.border; });
    sortAlong(0);
    Vector<uint32_t> rank; /* by border */
    rank.resize(n);
    for (uint32_t i = 0; i < n; i++) {
      rank[boxes[i].border] = i;
    }
    for (Crossing &x : crossings) {
      if (rank[x.second] < rank[x.first]) {
        std::swap(x.first, x.second);
      }
    }
    std::sort(crossings.begin(), crossings.end(), [&rank](const Crossing &x, const Crossing &y) {
      return x.first != y.first ? rank[x.first] < rank[y.first] : rank[x.second] < rank[y.second];
    });
  }
  r.crossings += int(crossings.size());
  for (const Crossing &x : crossings) {
    const uint32_t s = x.first, t = x.second;
    const double2 a = r.points[r.borders[s].a], c = r.points[r.borders[t].a];
    const double2 e = r.points[r.borders[s].b] - a, f = r.points[r.borders[t].b] - c, w = c - a;
    double k = (w[0] * f[1] - w[1] * f[0]) / (e[0] * f[1] - e[1] * f[0]);
    k = std::isfinite(k) ? std::fmin(std::fmax(k, 0.0), 1.0) : 0.5;
    const double2 p = a + e * k;
    uint32_t at = kNoIndex; /* an end that is near */
    for (const uint32_t end : {r.borders[s].a, r.borders[s].b, r.borders[t].a, r.borders[t].b}) {
      const double2 off = r.points[end] - p;
      if (at == kNoIndex && near_ > 0.0 && off.dot(off) <= near_ * near_) {
        at = end;
      }
    }
    at = at == kNoIndex ? pointAt(p) : at;
    put(s, at);
    put(t, at);
  }
  if (splits.size() == 0) {
    return false;
  }
  size_t walls = r.walls.size();
  for (const Split &s : splits) {
    walls += r.borders[s.border].count;
  }
  if (walls > kMaxWalls) {
    tooMany_ = true;
    return true;
  }
  std::sort(splits.begin(), splits.end(), [](const Split &x, const Split &y) {
    return x.border != y.border ? x.border < y.border : x.along != y.along ? x.along < y.along : x.point < y.point;
  });
  Vector<Wall> old = static_cast<Vector<Wall> &&>(r.walls);
  r.walls = Vector<Wall>();
  int next = 0;
  for (uint32_t i = 0; i < n; i++) {
    const Border e = r.borders[i];
    int last = next;
    while (last < int(splits.size()) && splits[last].border == i) {
      last++;
    }
    for (uint32_t k = e.first; k < e.first + e.count; k++) {
      Wall w = old[k];
      uint32_t from = e.a;
      for (int s = next; s <= last; s++) {
        w.a = from;
        w.b = s < last ? splits[s].point : e.b;
        from = w.b;
        addWall(w);
      }
    }
    next = last;
  }
  return true;
}

bool Arranger::triangulate()
{
  const uint32_t n = uint32_t(r.points.size());
  if (n < 3) {
    r.borders.clear();
    return true;
  }
  Vector<uint32_t> rank, sorted;
  rank.resize(n);
  sorted.resize(n);
  for (uint32_t i = 0; i < n; i++) {
    sorted.data()[i] = i;
  }
  const double2 *p = r.points.data();
  std::sort(sorted.begin(), sorted.end(), [&](uint32_t a, uint32_t b) {
    return p[a][0] != p[b][0] ? p[a][0] < p[b][0] : p[a][1] < p[b][1];
  });
  for (uint32_t i = 0; i < n; i++) {
    rank.data()[sorted.data()[i]] = i;
  }
  const Vector<uint32_t> order = insertionOrder(std::span<const double2>(p, n));
  cdt::Triangulation<double> tr(std::span<const double2>(p, n), std::span<const uint32_t>(rank.data(), n));
  const uint32_t used = tr.init(std::span<const uint32_t>(order.data(), n));
  if (used == 0) {
    r.borders.clear(); /* all on one line */
    return true;
  }
  for (uint32_t k = used; k < n; k++) {
    if (!tr.insert(order.data()[k], order.data()[k - 1])) {
      return false;
    }
  }
  cdt::Constrainer<double> constrainer(tr);
  for (const Border &e : r.borders) {
    if (constrainer.insert(e.a, e.b) != cdt::ConstrainResult::Ok) {
      return false;
    }
  }
  const uint32_t count = uint32_t(tr.tris.size());
  Vector<int> cell;
  Vector<uint32_t> stack;
  cell.resize(count);
  for (int &c : cell) {
    c = -1;
  }
  for (uint32_t t = 0; t < count; t++) {
    if (tr.tris[t].dead || cell[t] >= 0) {
      continue;
    }
    cell[t] = r.cells;
    stack.append(t);
    while (stack.size() > 0) {
      const uint32_t x = stack.pop_back();
      const cdt::Tri &tri = tr.tris[x];
      if (tr.is_ghost(tri)) {
        r.outer = r.cells;
      }
      else {
        for (uint32_t v : tri.v) {
          r.triangles.append(v);
        }
        r.cellOf.append(r.cells);
      }
      for (int i = 0; i < 3; i++) {
        const uint32_t nb = tri.n[i];
        if (nb != cdt::kNone && !(tri.cons & (1u << i)) && cell[nb] < 0) {
          cell[nb] = r.cells;
          stack.append(nb);
        }
      }
    }
    r.cells++;
  }
  for (Border &e : r.borders) {
    uint32_t slot;
    e.left = cell[constrainer.find_edge(e.a, e.b, &slot)];
    e.right = cell[constrainer.find_edge(e.b, e.a, &slot)];
  }
  return true;
}

/* About how many points the first round of insertionOrder has. With 1,000, a sphere's section of 674 points
 * took five times as long. */
constexpr uint32_t kFirstRound = 16;

/* A number that looks random, always the same for the same point. */
uint64_t scrambled(uint32_t point)
{
  uint64_t h = (uint64_t(point) + 1) * 0x9E3779B97F4A7C15ull;
  h = (h ^ h >> 32) * 0xD6E8FEB86659FD93ull;
  return h ^ h >> 32;
}

} // namespace

Vector<uint32_t> insertionOrder(std::span<const double2> points)
{
  const uint32_t n = uint32_t(points.size());
  Vector<uint32_t> order;
  if (n == 0) {
    return order;
  }
  struct Keyed {
    uint32_t code, point;
  };
  double2 low = points[0], high = points[0];
  for (const double2 &p : points) {
    low = double2(std::fmin(low[0], p[0]), std::fmin(low[1], p[1]));
    high = double2(std::fmax(high[0], p[0]), std::fmax(high[1], p[1]));
  }
  const double side = std::fmax(high[0] - low[0], high[1] - low[1]);
  auto spread = [](uint32_t v) {
    v = (v | v << 8) & 0x00ff00ffu;
    v = (v | v << 4) & 0x0f0f0f0fu;
    v = (v | v << 2) & 0x33333333u;
    return (v | v << 1) & 0x55555555u;
  };
  Vector<Keyed> keyed;
  keyed.ensure_capacity(n);
  for (uint32_t i = 0; i < n; i++) {
    const double2 q = side > 0.0 ? (points[i] - low) * (65535.0 / side) : double2(0.0, 0.0);
    keyed.append({spread(uint32_t(q[0])) | spread(uint32_t(q[1])) << 1, i});
  }
  std::sort(keyed.begin(), keyed.end(), [](const Keyed &a, const Keyed &b) {
    return a.code != b.code ? a.code < b.code : a.point < b.point;
  });
  /* Half of the points are in the last round, a quarter in the one before, and so on. Few points are one round. */
  int last = 0;
  while (n >> (last + 1) >= kFirstRound) {
    last++;
  }
  const auto roundOf = [last](uint32_t point) { return last - std::min(last, std::countr_zero(scrambled(point))); };
  Vector<uint32_t> next; /* by round, where its next point goes */
  next.resize(size_t(last) + 2);
  for (uint32_t i = 0; i < n && last > 0; i++) {
    next[roundOf(i) + 1]++;
  }
  for (int k = 0; k < last; k++) {
    next[k + 1] += next[k];
  }
  order.resize(n);
  for (const Keyed &k : keyed) {
    order.data()[next[last > 0 ? roundOf(k.point) : 0]++] = k.point;
  }
  return order;
}

Arrangement arrange(std::span<const Piece> pieces, int maxRounds, int sweep)
{
  return Arranger(pieces, sweep).run(maxRounds);
}

} // namespace forgedcc::render::cut
