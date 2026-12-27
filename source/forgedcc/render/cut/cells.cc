#include "forgedcc/render/cut/cells.h"

#include "forgedcc/render/cut/key_table.h"

#include "litestl/math/predicates.h"

#include <algorithm>

namespace forgedcc::render::cut {

using litestl::math::pred::orient2d;
using litestl::util::Vector;

namespace {

/* What an object's count is in a cell, or changes by: from balanced components, and how many uneven ones hold it. */
struct Count {
  int object = 0;
  int balanced = 0;
  int enclosed = 0;
};

/* How often one of an object's spaces (WallSpaces' number) holds a cell, or what that changes by. */
struct Held {
  int object = 0;
  int space = 0;
  int times = 0;

  bool before(const Held &o) const
  {
    return object != o.object ? object < o.object : space < o.space;
  }
};

double2 pointOf(const Arrangement &r, uint32_t i)
{
  return r.points.data()[i];
}

/* A component's walls, and for each whether the outline passes it from a to b (bit 0) and from b to a (bit 1). */
class Outline {
public:
  Outline(const Arrangement &r, std::span<const uint32_t> walls, Vector<uint8_t> *passed) : r_(r), passed_(passed)
  {
    for (uint32_t w : walls) {
      half_.append({r.walls[w].a, r.walls[w].b, w});
      half_.append({r.walls[w].b, r.walls[w].a, w});
    }
    std::sort(half_.begin(), half_.end(), [](const Half &x, const Half &y) {
      return x.from != y.from ? x.from < y.from : x.to < y.to;
    });
  }
  /* Walks round the component with the outside on the right, from its leftmost (then lowest) point. */
  void walk()
  {
    uint32_t start = half_[0].from;
    for (const Half &h : half_) {
      const double2 p = pointOf(r_, h.from), q = pointOf(r_, start);
      start = p[0] < q[0] || (p[0] == q[0] && p[1] < q[1]) ? h.from : start;
    }
    const std::span<const Half> out = from(start);
    Half first = out[0];
    for (const Half &h : out) {
      first = orient2d(pointOf(r_, start), pointOf(r_, h.to), pointOf(r_, first.to)) > 0 ? h : first;
    }
    Half at = first;
    for (size_t guard = 0; guard <= half_.size(); guard++) {
      (*passed_)[int(at.wall)] |= at.from < at.to ? 1 : 2;
      at = next(at);
      if (at.from == first.from && at.to == first.to) {
        break;
      }
    }
  }

private:
  struct Half {
    uint32_t from, to, wall;
  };
  const Arrangement &r_;
  Vector<uint8_t> *passed_;
  Vector<Half> half_;

  std::span<const Half> from(uint32_t point) const
  {
    const Half *end = half_.data() + half_.size();
    const Half *low = std::lower_bound(half_.data(), end, point, [](const Half &h, uint32_t p) { return h.from < p; });
    const Half *high = low;
    while (high != end && high->from == point) {
      high++;
    }
    return std::span<const Half>(low, size_t(high - low));
  }
  /* The first wall counter-clockwise from the way back. */
  Half next(const Half &h) const
  {
    const double2 at = pointOf(r_, h.to), back = pointOf(r_, h.from);
    auto quarter = [&](const Half &x) {
      if (x.to == h.from) {
        return 3;
      }
      const int o = orient2d(at, back, pointOf(r_, x.to));
      return o > 0 ? 0 : o == 0 ? 1 : 2;
    };
    const std::span<const Half> out = from(h.to);
    Half best = out[0];
    int bestQuarter = quarter(best);
    for (const Half &x : out) {
      const int q = quarter(x);
      if (q < bestQuarter || (q == bestQuarter && orient2d(at, pointOf(r_, x.to), pointOf(r_, best.to)) > 0)) {
        best = x;
        bestQuarter = q;
      }
    }
    return best;
  }
};

/* For each wall, how its object's count changes on going from its right to its left. */
Vector<Count> stepsOf(const Arrangement &r, int objects, Vector<int> *signs)
{
  const uint32_t n = uint32_t(r.walls.size());
  /* Uneven components: some point has more segments going out than coming in. */
  KeyTable<1> nodes(n);
  Vector<int> flow;
  auto add = [&](const Wall &w, uint32_t point, int by) {
    const uint32_t i = nodes.add({{uint64_t(uint32_t(w.part)) << 32 | point}});
    if (i == flow.size()) {
      flow.append(0);
    }
    flow.data()[i] += by;
  };
  for (const Wall &w : r.walls) {
    if (!w.spaces.any()) {
      add(w, w.a, w.left - w.right);
      add(w, w.b, w.right - w.left);
    }
  }
  Vector<uint8_t> uneven, hasUneven, passed;
  uneven.resize(size_t(r.parts));
  hasUneven.resize(size_t(objects));
  passed.resize(n);
  for (uint32_t i = 0; i < nodes.size(); i++) {
    if (flow.data()[i] != 0) {
      uneven[int(nodes.key(i).word[0] >> 32)] = 1;
    }
  }
  Vector<uint32_t> byPart;
  Vector<double> area;
  area.resize(size_t(objects));
  for (uint32_t i = 0; i < n; i++) {
    const Wall &w = r.walls[i];
    if (w.spaces.any()) {
      continue;
    }
    const double2 a = pointOf(r, w.a), b = pointOf(r, w.b);
    area[w.object] += (w.left - w.right) * (a[0] * b[1] - a[1] * b[0]);
    if (uneven[w.part]) {
      hasUneven[w.object] = 1;
      byPart.append(i);
    }
  }
  std::sort(byPart.begin(), byPart.end(), [&](uint32_t a, uint32_t b) {
    return r.walls[a].part != r.walls[b].part ? r.walls[a].part < r.walls[b].part : a < b;
  });
  for (uint32_t i = 0, end; i < uint32_t(byPart.size()); i = end) {
    for (end = i; end < byPart.size() && r.walls[byPart[end]].part == r.walls[byPart[i]].part; end++) {
    }
    Outline(r, std::span<const uint32_t>(byPart.data() + i, end - i), &passed).walk();
  }
  for (int o = 0; o < objects; o++) {
    signs->append(!hasUneven[o] && area[o] < 0.0 ? -1 : 1);
  }
  Vector<Count> steps;
  steps.ensure_capacity(n);
  for (uint32_t i = 0; i < n; i++) {
    const Wall &w = r.walls[i];
    const int p = passed[i];
    const bool balanced = !w.spaces.any() && !uneven[w.part];
    steps.append({w.object, balanced ? w.left - w.right : 0, (p & 1) - (p >> 1)});
  }
  return steps;
}

/* For each border, what its marked objects' spaces change by from its right to its left, in order. Spaces that aren't
 * closed along the section are left out, and their objects are in `lost`. */
struct HeldSteps {
  Vector<Held> all;
  Vector<uint32_t> first; /* by border, and one more */
};

HeldSteps heldStepsOf(const Arrangement &r, const Vector<uint8_t> &marked, Vector<uint8_t> *lost)
{
  HeldSteps s;
  KeyTable<1> lostSpaces;
  auto spaceKey = [](int object, int space) {
    return KeyTable<1>::Key{{uint64_t(uint32_t(object)) << 32 | uint32_t(space)}};
  };
  KeyTable<2> nodes(r.walls.size());
  Vector<int> flow;
  auto add = [&](const Wall &w, uint32_t point, int space, int by) {
    const uint32_t i = nodes.add({{uint64_t(uint32_t(w.object)) << 32 | point, uint64_t(uint32_t(space))}});
    if (i == flow.size()) {
      flow.append(0);
    }
    flow.data()[i] += by;
  };
  for (const Wall &w : r.walls) {
    for (const int side : {1, -1}) {
      const int space = side > 0 ? w.spaces.behind : w.spaces.front;
      if (space >= 0 && marked[w.object]) {
        add(w, w.a, space, side * w.times);
        add(w, w.b, space, -side * w.times);
      }
    }
  }
  for (uint32_t i = 0; i < nodes.size(); i++) {
    if (flow.data()[i] != 0) {
      const int object = int(nodes.key(i).word[0] >> 32);
      (*lost)[object] = 1;
      lostSpaces.add(spaceKey(object, int(nodes.key(i).word[1])));
    }
  }
  Vector<Held> here;
  for (const Border &e : r.borders) {
    s.first.append(uint32_t(s.all.size()));
    here.clear();
    for (uint32_t i = e.first; i < e.first + e.count; i++) {
      const Wall &w = r.walls[i];
      for (const int side : {1, -1}) {
        const int space = side > 0 ? w.spaces.behind : w.spaces.front;
        if (space >= 0 && marked[w.object] &&
            (lostSpaces.size() == 0 || lostSpaces.lookup(spaceKey(w.object, space)) == kNoIndex))
        {
          here.append({w.object, space, side * w.times});
        }
      }
    }
    std::sort(here.begin(), here.end(), [](const Held &a, const Held &b) { return a.before(b); });
    for (int i = 0, end; i < int(here.size()); i = end) {
      Held h = here[i];
      for (end = i + 1; end < int(here.size()) && !here[i].before(here[end]); end++) {
        h.times += here[end].times;
      }
      if (h.times != 0) {
        s.all.append(h);
      }
    }
  }
  s.first.append(uint32_t(s.all.size()));
  return s;
}

/* The counts of every cell, each cell's in ascending order of object. */
struct Counts {
  bool ok = true; /* false: more than kMaxOwners, and the rest isn't whole */
  Vector<Count> all;
  Vector<uint32_t> first, count; /* by cell */
  /* The same for the marked objects' spaces; empty when there are none. */
  Vector<Held> held;
  Vector<uint32_t> heldFirst, heldCount;
  Vector<uint8_t> marked, lost; /* by object */

  /* What is known of the object's spaces says about a cell (cells.h). */
  enum class Says { Open, Filled, AsFaces };
  Says says(int cell, int object) const
  {
    if (!marked[object]) {
      return Says::AsFaces;
    }
    bool solid = false, empty = false, unknown = false;
    for (uint32_t i = heldFirst[cell]; i < heldFirst[cell] + heldCount[cell]; i++) {
      const Held &h = held[i];
      if (h.object == object) {
        const SpaceMark m = SpaceMark(h.space & 3);
        const bool in = h.times > 0;
        solid = solid || (in && m == SpaceMark::Solid);
        empty = empty || (in && m == SpaceMark::Empty);
        unknown = unknown || (in && m == SpaceMark::Unknown);
      }
    }
    return solid ? Says::Filled : unknown || (lost[object] && !empty) ? Says::AsFaces : Says::Open;
  }
};

/* Appends to k's held the spaces that hold cell @p to, reached from @p from over border @p border. */
void carryHeld(const HeldSteps &steps, int from, int to, uint32_t border, int way, Counts *k)
{
  const uint32_t begin = uint32_t(k->held.size());
  uint32_t a = k->heldFirst[from], s = steps.first[border];
  const uint32_t aEnd = a + k->heldCount[from], sEnd = steps.first[border + 1];
  while (a < aEnd || s < sEnd) {
    Held x;
    if (s == sEnd || (a < aEnd && !steps.all[s].before(k->held[a]))) {
      x = k->held[a++];
      if (s < sEnd && !x.before(steps.all[s])) {
        x.times += way * steps.all[s++].times;
      }
    }
    else {
      x = steps.all[s++];
      x.times *= way;
    }
    if (x.times != 0) {
      k->held.append(x);
    }
  }
  k->heldFirst[to] = begin;
  k->heldCount[to] = uint32_t(k->held.size()) - begin;
}

Counts countsOf(const Arrangement &r, const Vector<Count> &steps, const HeldSteps &held)
{
  Vector<uint32_t> first, at; /* each cell's borders */
  first.resize(size_t(r.cells) + 1);
  at.resize(r.borders.size() * 2);
  for (const Border &e : r.borders) {
    first[e.left + 1]++;
    first[e.right + 1]++;
  }
  for (int c = 0; c < r.cells; c++) {
    first[c + 1] += first[c];
  }
  Vector<uint32_t> fill = first;
  for (uint32_t i = 0; i < uint32_t(r.borders.size()); i++) {
    at[fill[r.borders[i].left]++] = i;
    at[fill[r.borders[i].right]++] = i;
  }
  Counts k;
  Vector<uint8_t> seen;
  Vector<int> stack;
  seen.resize(size_t(r.cells));
  k.first.resize(size_t(r.cells));
  k.count.resize(size_t(r.cells));
  k.heldFirst.resize(size_t(r.cells));
  k.heldCount.resize(size_t(r.cells));
  seen[r.outer] = 1;
  stack.append(r.outer);
  while (stack.size() > 0) {
    const int c = stack.pop_back();
    for (uint32_t i = first[c]; i < first[c + 1]; i++) {
      const Border &e = r.borders[at[i]];
      const int to = e.left == c ? e.right : e.left;
      if (seen[to]) {
        continue;
      }
      seen[to] = 1;
      stack.append(to);
      const int way = e.left == to ? 1 : -1;
      if (k.all.size() + k.count[c] + e.count > kMaxOwners || k.held.size() + k.heldCount[c] + 2 * size_t(e.count) > kMaxOwners) {
        k.ok = false;
        return k;
      }
      const uint32_t begin = uint32_t(k.all.size());
      uint32_t a = k.first[c], s = e.first;
      const uint32_t aEnd = a + k.count[c], sEnd = e.first + e.count;
      while (a < aEnd || s < sEnd) {
        Count x;
        x.object = std::min(a < aEnd ? k.all[a].object : INT32_MAX, s < sEnd ? steps[s].object : INT32_MAX);
        for (; a < aEnd && k.all[a].object == x.object; a++) {
          x.balanced += k.all[a].balanced;
          x.enclosed += k.all[a].enclosed;
        }
        for (; s < sEnd && steps[s].object == x.object; s++) {
          x.balanced += way * steps[s].balanced;
          x.enclosed += way * steps[s].enclosed;
        }
        if (x.balanced != 0 || x.enclosed != 0) {
          k.all.append(x);
        }
      }
      k.first[to] = begin;
      k.count[to] = uint32_t(k.all.size()) - begin;
      if (held.all.size() > 0) {
        carryHeld(held, c, to, at[i], way, &k);
      }
    }
  }
  return k;
}

/* Clears `enclosed` where a ray from the cell meets nothing of the object. Not asked where its spaces decide. */
void openCells(const Arrangement &r, const Vector<int> &signs, const OutsideTest &outside, Counts *k)
{
  struct Query {
    int object;
    uint32_t at; /* in k->all */
    double2 point;
  };
  Vector<Query> queries;
  Vector<double> most;
  Vector<int> triangle;
  for (int c = 0; c < r.cells; c++) {
    for (uint32_t i = k->first[c]; i < k->first[c] + k->count[c]; i++) {
      const Count &x = k->all[i];
      const int rest = signs[x.object] * x.balanced;
      if (x.enclosed > 0 && rest <= 0 && rest + x.enclosed > 0 &&
          k->says(c, x.object) == Counts::Says::AsFaces)
      {
        queries.append({x.object, i, double2(double(c), 0.0)});
      }
    }
  }
  if (queries.size() == 0 || !outside) {
    return;
  }
  /* From the middle of each cell's largest triangle. */
  most.resize(size_t(r.cells));
  triangle.resize(size_t(r.cells));
  auto corner = [&](int t, int i) { return pointOf(r, r.triangles.data()[t * 3 + i]); };
  for (int t = 0; t < int(r.cellOf.size()); t++) {
    const double2 a = corner(t, 1) - corner(t, 0), b = corner(t, 2) - corner(t, 0);
    const double area = a[0] * b[1] - a[1] * b[0];
    if (area > most[r.cellOf[t]]) {
      most[r.cellOf[t]] = area;
      triangle[r.cellOf[t]] = t;
    }
  }
  for (Query &q : queries) {
    const int t = triangle[int(q.point[0])];
    q.point = (corner(t, 0) + corner(t, 1) + corner(t, 2)) * (1.0 / 3.0);
  }
  std::sort(queries.begin(), queries.end(), [](const Query &a, const Query &b) {
    return a.object != b.object ? a.object < b.object : a.at < b.at;
  });
  Vector<double2> points;
  Vector<uint8_t> open;
  for (int i = 0, end; i < int(queries.size()); i = end) {
    points.clear();
    for (end = i; end < int(queries.size()) && queries[end].object == queries[i].object; end++) {
      points.append(queries[end].point);
    }
    outside(queries[i].object, std::span<const double2>(points.data(), points.size()), &open);
    for (int q = i; q < end; q++) {
      if (open[q - i]) {
        k->all[queries[q].at].enclosed = 0;
      }
    }
  }
}

} // namespace

CellOwners ownersOf(const Arrangement &r, int objects, const OutsideTest &outside, std::span<const uint8_t> given)
{
  CellOwners owners;
  if (r.cells == 0) {
    owners.first.append(0);
    return owners;
  }
  Vector<int> signs;
  const Vector<Count> steps = stepsOf(r, objects, &signs);
  Vector<uint8_t> marked;
  marked.resize(size_t(objects));
  owners.lost.resize(size_t(objects));
  bool any = false;
  for (int o = 0; o < int(given.size()); o++) {
    marked[o] = given[size_t(o)];
    any = any || marked[o] != 0;
  }
  const HeldSteps held = any ? heldStepsOf(r, marked, &owners.lost) : HeldSteps();
  Counts k = countsOf(r, steps, held);
  if (!k.ok) {
    owners = CellOwners();
    owners.ok = false;
    return owners;
  }
  k.marked = marked;
  k.lost = owners.lost;
  openCells(r, signs, outside, &k);
  for (int c = 0; c < r.cells; c++) {
    owners.first.append(uint32_t(owners.objects.size()));
    /* Both lists are in ascending order of object. A solid space also fills cells where the faces' counts cancel. */
    uint32_t i = k.first[c], h = k.heldFirst[c];
    const uint32_t end = i + k.count[c], heldEnd = h + k.heldCount[c];
    while (i < end || h < heldEnd) {
      const int object = std::min(i < end ? k.all[i].object : INT32_MAX, h < heldEnd ? k.held[h].object : INT32_MAX);
      bool byFaces = false;
      if (i < end && k.all[i].object == object) {
        byFaces = signs[object] * k.all[i].balanced + k.all[i].enclosed > 0;
        i++;
      }
      while (h < heldEnd && k.held[h].object == object) {
        h++;
      }
      const Counts::Says s = k.says(c, object);
      if (s == Counts::Says::Filled || (s == Counts::Says::AsFaces && byFaces)) {
        owners.objects.append(object);
      }
    }
  }
  owners.first.append(uint32_t(owners.objects.size()));
  return owners;
}

} // namespace forgedcc::render::cut
