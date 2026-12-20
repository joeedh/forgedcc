#include "forgedcc/render/cut/closed.h"

#include "forgedcc/render/cut/key_table.h"

#include "litestl/math/predicates.h"

#include <algorithm>
#include <bit>
#include <cmath>

namespace forgedcc::render::cut {

using litestl::math::double2;
using litestl::util::Vector;

namespace {

double3 wide(const float3 &p)
{
  return double3(p[0], p[1], p[2]);
}

/* Triangles and their edges. Each edge keeps how many triangles it has and the XOR of their numbers, so that the last
 * one left is known without a list. */
struct Edges {
  KeyTable<1> table;
  Vector<uint32_t> count, triangles, of; /* of: three edges per triangle */

  explicit Edges(const Vector<uint32_t> &tris) : table(tris.size() / 2)
  {
    of.ensure_capacity(tris.size());
    const uint32_t *v = tris.data();
    for (uint32_t t = 0; t < uint32_t(tris.size() / 3); t++) {
      for (int i = 0; i < 3; i++) {
        const uint32_t e = table.add(edgeKey(v[t * 3 + i], v[t * 3 + (i + 1) % 3]));
        if (e == count.size()) {
          count.append(0);
          triangles.append(0);
        }
        count.data()[e]++;
        triangles.data()[e] ^= t;
        of.append(e);
      }
    }
  }
};

/* Splits triangles where an unshared edge has the end of another one on it. */
class JunctionSplitter {
public:
  JunctionSplitter(const Vector<float3> &points, const Edges &edges, double tolerance)
      : points_(points), edges_(edges), tolerance_(tolerance)
  {
    Vector<uint8_t> isEnd;
    isEnd.resize(points.size());
    for (uint32_t e = 0; e < edges.table.size(); e++) {
      if (edges.count[int(e)] == 1) {
        const uint64_t k = edges.table.key(e).word[0];
        isEnd.data()[uint32_t(k >> 32)] = 1;
        isEnd.data()[uint32_t(k)] = 1;
      }
    }
    Bounds3f bounds;
    for (uint32_t i = 0; i < uint32_t(points.size()); i++) {
      if (isEnd.data()[i]) {
        ends_.append(i);
        bounds.add(points.data()[i]);
      }
    }
    for (int i = 1; i < 3 && ends_.size() > 0; i++) {
      axis_ = bounds.max[i] - bounds.min[i] > bounds.max[axis_] - bounds.min[axis_] ? i : axis_;
    }
    std::sort(ends_.begin(), ends_.end(), [&](uint32_t a, uint32_t b) {
      return points_.data()[a][axis_] < points_.data()[b][axis_];
    });
  }
  bool any() const
  {
    return ends_.size() > 0;
  }
  /* Appends the triangle's pieces to out. Returns how often it was split. */
  uint32_t split(uint32_t triangle, const uint32_t v[3], Vector<uint32_t> *out)
  {
    Vector<uint32_t> on[3];
    uint32_t splits = 0;
    for (int i = 0; i < 3; i++) {
      if (edges_.count[edges_.of[triangle * 3 + i]] == 1) {
        pointsOn(v[i], v[(i + 1) % 3], &on[i]);
        splits += uint32_t(on[i].size());
      }
    }
    put(v[0], v[1], v[2], on[0], on[1], on[2], out);
    return splits;
  }

private:
  const Vector<float3> &points_;
  const Edges &edges_;
  double tolerance_;
  int axis_ = 0;
  Vector<uint32_t> ends_; /* of unshared edges, along axis_ */

  /* The ends strictly inside the edge from a to b, from a on. */
  void pointsOn(uint32_t a, uint32_t b, Vector<uint32_t> *out) const
  {
    const double3 p = wide(points_.data()[a]), d = wide(points_.data()[b]) - p;
    const double length = std::sqrt(d.dot(d));
    const double low = std::fmin(p[axis_], p[axis_] + d[axis_]) - tolerance_;
    const double high = std::fmax(p[axis_], p[axis_] + d[axis_]) + tolerance_;
    struct On {
      double along;
      uint32_t point;
    };
    Vector<On> found;
    const uint32_t *end = ends_.data() + ends_.size();
    const uint32_t *it = std::lower_bound(ends_.data(), end, low,
                                          [&](uint32_t e, double x) { return points_.data()[e][axis_] < x; });
    for (; it != end && points_.data()[*it][axis_] <= high; ++it) {
      const double3 e = wide(points_.data()[*it]) - p;
      const double along = e.dot(d) / length;
      const double3 off = e - d * (along / length);
      if (along > tolerance_ && length - along > tolerance_ && off.dot(off) <= tolerance_ * tolerance_) {
        found.append({along, *it});
      }
    }
    std::sort(found.begin(), found.end(), [](const On &x, const On &y) { return x.along < y.along; });
    for (const On &x : found) {
      out->append(x.point);
    }
  }
  /* A fan from the corner opposite the first edge with points on it. Its first and last pieces keep the other edges. */
  static void put(uint32_t a, uint32_t b, uint32_t c, const Vector<uint32_t> &ab, const Vector<uint32_t> &bc,
                  const Vector<uint32_t> &ca, Vector<uint32_t> *out)
  {
    if (ab.size() + bc.size() + ca.size() == 0) {
      out->append(a);
      out->append(b);
      out->append(c);
      return;
    }
    if (ab.size() == 0) {
      put(b, c, a, bc, ca, ab, out);
      return;
    }
    const Vector<uint32_t> none;
    uint32_t from = a;
    for (int i = 0; i <= int(ab.size()); i++) {
      const bool last = i == int(ab.size());
      const uint32_t to = last ? b : ab[i];
      put(from, to, c, none, last ? bc : none, i == 0 ? ca : none, out);
      from = to;
    }
  }
};

/* The spaces of a vertex's face, in a marked mesh. */
WallSpaces spacesOf(const RenderMesh &mesh, uint32_t vertex)
{
  auto code = [&](uint32_t space) {
    const SpaceMark m = mesh.spaces.data()[space];
    return m == SpaceMark::Empty ? -1 : int(space * 2 + (m == SpaceMark::Unknown ? 1 : 0));
  };
  const WallSpaces w{code(mesh.sides.data()[vertex * 2]), code(mesh.sides.data()[vertex * 2 + 1])};
  return w.behind == w.front ? WallSpaces() : w;
}

/* Whether two triangles of the same three points go round the same way. */
bool sameWay(const uint32_t a[3], const uint32_t b[3])
{
  const int at = b[0] == a[0] ? 0 : b[1] == a[0] ? 1 : 2;
  return b[(at + 1) % 3] == a[1];
}

/* Peels triangles with an edge of their own. Returns 1 for each that stays. */
Vector<uint8_t> peel(Edges &edges, uint32_t count)
{
  Vector<uint8_t> stays;
  Vector<uint32_t> stack;
  stays.resize(count);
  for (uint32_t t = 0; t < count; t++) {
    stays.data()[t] = 1;
  }
  for (uint32_t e = 0; e < edges.table.size(); e++) {
    if (edges.count[int(e)] == 1) {
      stack.append(edges.triangles[int(e)]);
    }
  }
  while (stack.size() > 0) {
    const uint32_t t = stack.pop_back();
    if (!stays.data()[t]) {
      continue;
    }
    stays.data()[t] = 0;
    for (int i = 0; i < 3; i++) {
      const uint32_t e = edges.of.data()[t * 3 + i];
      edges.triangles.data()[e] ^= t;
      if (--edges.count.data()[e] == 1) {
        stack.append(edges.triangles.data()[e]);
      }
    }
  }
  return stays;
}

} // namespace

ClosedMesh closedPart(const RenderMesh &mesh, double tolerance)
{
  ClosedMesh r;
  const uint32_t n = mesh.vertexCount();
  KeyTable<2> welded(n);
  Vector<uint32_t> same;
  same.resize(n);
  r.points.ensure_capacity(n);
  for (uint32_t v = 0; v < n; v++) {
    /* + 0 makes -0 the same as 0. */
    const float3 p = mesh.position(v) + float3(0.0f, 0.0f, 0.0f);
    const uint64_t x = std::bit_cast<uint32_t>(p[0]), y = std::bit_cast<uint32_t>(p[1]);
    same.data()[v] = welded.add({{x << 32 | y, std::bit_cast<uint32_t>(p[2])}});
    if (same.data()[v] == r.points.size()) {
      r.points.append(p);
    }
  }
  KeyTable<2> seen(mesh.triangleCount());
  Vector<uint32_t> triangles;
  Vector<WallSpaces> spaces;
  Vector<ClosedMesh::Repeated> repeats;
  r.marked = mesh.spaces.size() > 0;
  triangles.ensure_capacity(mesh.indices.size());
  for (uint32_t t = 0; t < mesh.triangleCount(); t++) {
    uint32_t v[3], s[3];
    for (int i = 0; i < 3; i++) {
      v[i] = s[i] = same.data()[mesh.indices.data()[t * 3 + i]];
    }
    std::sort(s, s + 3);
    if (s[0] == s[1] || s[1] == s[2]) {
      continue; /* no area: it joins nothing */
    }
    const uint32_t before = seen.size();
    const uint32_t kept = seen.add({{uint64_t(s[0]) << 32 | s[1], s[2]}});
    const WallSpaces w = r.marked ? spacesOf(mesh, mesh.indices.data()[t * 3]) : WallSpaces();
    if (kept != before) {
      r.repeated++;
      if (w.any()) {
        repeats.append({kept, sameWay(triangles.data() + size_t(kept) * 3, v) ? w : w.turned()});
      }
      continue;
    }
    for (uint32_t x : v) {
      triangles.append(x);
    }
    if (r.marked) {
      spaces.append(w);
    }
  }
  std::stable_sort(repeats.begin(), repeats.end(),
                   [](const auto &a, const auto &b) { return a.triangle < b.triangle; });
  /* Moves the spaces along when triangle t becomes the triangles from first[t] to first[t + 1]. */
  auto carry = [&](const Vector<uint32_t> &first) {
    Vector<WallSpaces> of;
    Vector<ClosedMesh::Repeated> again;
    int next = 0;
    for (uint32_t t = 0; t < uint32_t(spaces.size()); t++) {
      int end = next;
      while (end < int(repeats.size()) && repeats[end].triangle == t) {
        end++;
      }
      for (uint32_t p = first.data()[t]; p < first.data()[t + 1]; p++) {
        of.append(spaces.data()[t]);
        for (int i = next; i < end; i++) {
          again.append({p, repeats[i].spaces});
        }
      }
      next = end;
    }
    spaces = static_cast<Vector<WallSpaces> &&>(of);
    repeats = static_cast<Vector<ClosedMesh::Repeated> &&>(again);
  };
  Edges edges(triangles);
  JunctionSplitter splitter(r.points, edges, tolerance);
  if (splitter.any()) {
    Vector<uint32_t> pieces, first;
    first.append(0);
    for (uint32_t t = 0; t < uint32_t(triangles.size() / 3); t++) {
      r.splits += splitter.split(t, triangles.data() + t * 3, &pieces);
      first.append(uint32_t(pieces.size() / 3));
    }
    if (r.splits > 0) {
      carry(first);
      triangles = static_cast<Vector<uint32_t> &&>(pieces);
      edges = Edges(triangles);
    }
  }
  const Vector<uint8_t> stays = peel(edges, uint32_t(triangles.size() / 3));
  for (uint32_t i = 0; i < uint32_t(triangles.size()); i++) {
    (stays.data()[i / 3] ? r.triangles : r.open).append(triangles.data()[i]);
  }
  if (r.marked) {
    Vector<uint32_t> first;
    first.append(0);
    for (uint32_t t = 0; t < uint32_t(stays.size()); t++) {
      first.append(first.last() + stays.data()[t]);
    }
    carry(first);
    r.spaces = static_cast<Vector<WallSpaces> &&>(spaces);
    r.repeats = static_cast<Vector<ClosedMesh::Repeated> &&>(repeats);
  }
  return r;
}

void planeAxes(const double3 &n, double3 *u, double3 *v)
{
  int least = 0;
  for (int i = 1; i < 3; i++) {
    least = std::fabs(n[i]) < std::fabs(n[least]) ? i : least;
  }
  double3 e(0.0, 0.0, 0.0);
  e[least] = 1.0;
  const double3 c = e.cross(n);
  *u = c * (1.0 / std::sqrt(c.dot(c)));
  *v = n.cross(*u);
}

void openToOutside(const ClosedMesh &mesh, const CutPlane &plane, std::span<const double3> from, Vector<uint8_t> *out)
{
  /* All rays have one direction, so each triangle is looked at once, with the points sorted along an axis of the plane. */
  double3 u, v;
  planeAxes(plane.normal, &u, &v);
  auto flat = [&](const double3 &p) { return double2(p.dot(u), p.dot(v)); };
  struct Query {
    double2 at;
    uint32_t index;
    uint8_t hit; /* bit 0: above the plane, bit 1: below */
  };
  Vector<Query> queries;
  out->clear();
  for (const double3 &p : from) {
    queries.append({flat(p), uint32_t(queries.size()), 0});
    out->append(0);
  }
  std::sort(queries.begin(), queries.end(), [](const Query &a, const Query &b) { return a.at[0] < b.at[0]; });
  Query *end = queries.data() + queries.size();
  for (int t = 0; t < int(mesh.triangles.size()); t += 3) {
    double2 p[3];
    double depth[3];
    for (int i = 0; i < 3; i++) {
      const double3 q = wide(mesh.points.data()[mesh.triangles[t + i]]);
      p[i] = flat(q);
      depth[i] = plane.depth(q);
    }
    const double low = std::fmin(p[0][0], std::fmin(p[1][0], p[2][0]));
    const double high = std::fmax(p[0][0], std::fmax(p[1][0], p[2][0]));
    Query *q = std::lower_bound(queries.data(), end, low, [](const Query &a, double x) { return a.at[0] < x; });
    for (; q != end && q->at[0] <= high; ++q) {
      using litestl::math::pred::orient2d;
      const int side = orient2d(p[0], p[1], p[2]);
      if (side == 0) {
        break; /* along the rays */
      }
      if (orient2d(p[0], p[1], q->at) * side < 0 || orient2d(p[1], p[2], q->at) * side < 0 ||
          orient2d(p[2], p[0], q->at) * side < 0)
      {
        continue;
      }
      /* The triangle's depth over the point, by its areas. */
      const double2 a = p[1] - p[0], b = p[2] - p[0], c = q->at - p[0];
      const double whole = a[0] * b[1] - a[1] * b[0];
      const double s = (c[0] * b[1] - c[1] * b[0]) / whole, w = (a[0] * c[1] - a[1] * c[0]) / whole;
      const double at = depth[0] + s * (depth[1] - depth[0]) + w * (depth[2] - depth[0]);
      q->hit |= at < 0.0 ? 1 : 2;
    }
  }
  for (const Query &q : queries) {
    (*out)[int(q.index)] = q.hit != 3;
  }
}

} // namespace forgedcc::render::cut
