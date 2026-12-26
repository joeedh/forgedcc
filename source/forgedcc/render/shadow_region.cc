#include "forgedcc/render/shadow_region.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <vector>

namespace forgedcc::render {

using litestl::util::Vector;

namespace {

/* A convex polygon while it is clipped: a triangle or a box's side by at most 6 planes. */
struct Polygon {
  double3 p[16];
  int n = 0;
};

template <typename Inside> void clipBy(Polygon *a, Inside &&inside)
{
  Polygon out;
  for (int i = 0; i < a->n; i++) {
    const double3 &p = a->p[i], &q = a->p[(i + 1) % a->n];
    const double dp = inside(p), dq = inside(q);
    if (dp >= 0.0) {
      out.p[out.n++] = p;
    }
    if ((dp >= 0.0) != (dq >= 0.0)) {
      out.p[out.n++] = p + (q - p) * (dp / (dp - dq));
    }
  }
  *a = out;
}

constexpr int kSides[6][4] = {{0, 2, 6, 4}, {1, 3, 7, 5}, {0, 1, 5, 4}, {2, 3, 7, 6}, {0, 1, 3, 2}, {4, 5, 7, 6}};

void clipPolygon(const ViewSlice &s, Polygon *q, Vector<double3> *out)
{
  for (int k = 0; k < 6 && q->n > 0; k++) {
    clipBy(q, [&](const double3 &p) { return s.inside(k, p); });
  }
  for (int i = 0; i < q->n; i++) {
    out->append(q->p[i]);
  }
}

/* A mesh's triangles in groups of neighbours, each with its box, so that most are settled 64 at a time. */
struct Clusters {
  uint64_t mesh = 0, version = 0;
  const void *data = nullptr;
  std::vector<uint32_t> triangles;
  std::vector<Bounds3f> boxes;
};
constexpr uint32_t kCluster = 64;

uint32_t spread(uint32_t v)
{
  v = (v * 0x00010001u) & 0xFF0000FFu;
  v = (v * 0x00000101u) & 0x0F00F00Fu;
  v = (v * 0x00000011u) & 0xC30C30C3u;
  return (v * 0x00000005u) & 0x49249249u;
}

/* CLAUDENOTE: the prototype keeps the last 16 meshes' groups for the process; the real thing keeps them in RenderCache. */
const Clusters &clustersOf(const RenderMesh &m)
{
  static std::vector<Clusters> kept;
  for (const Clusters &c : kept) {
    if (c.mesh == m.id && c.version == m.version && c.data == m.indices.data()) {
      return c;
    }
  }
  if (kept.size() >= 16) {
    kept.erase(kept.begin());
  }
  Clusters c;
  c.mesh = m.id;
  c.version = m.version;
  c.data = m.indices.data();
  const uint32_t n = m.triangleCount();
  const float3 size = m.bounds.max - m.bounds.min;
  const float most = std::max(size[0], std::max(size[1], size[2]));
  /* CLAUDENOTE: the pressure test's: without this the groups are the triangles in the mesh's own order. */
  static const bool sorted = getenv("FORGEDCC_SUN_UNSORTED") == nullptr;
  std::vector<std::pair<uint32_t, uint32_t>> order(sorted ? n : 0);
  for (uint32_t t = 0; t < uint32_t(order.size()); t++) {
    uint32_t code = 0;
    for (int k = 0; k < 3; k++) {
      float x = 0.0f;
      for (int i = 0; i < 3; i++) {
        x += m.positions[int(m.indices[int(t * 3 + uint32_t(i))] * 3 + uint32_t(k))];
      }
      const float at = most > 0.0f ? (x / 3.0f - m.bounds.min[k]) / most : 0.0f;
      code |= spread(uint32_t(std::min(1023.0f, std::max(0.0f, at * 1023.0f)))) << k;
    }
    order[t] = {code, t};
  }
  std::sort(order.begin(), order.end());
  c.triangles.resize(n);
  c.boxes.resize((n + kCluster - 1) / kCluster);
  for (uint32_t i = 0; i < n; i++) {
    const uint32_t t = sorted ? order[i].second : i;
    c.triangles[i] = t;
    for (uint32_t k = 0; k < 3; k++) {
      c.boxes[i / kCluster].add(m.position(m.indices[int(t * 3 + k)]));
    }
  }
  kept.push_back(std::move(c));
  return kept.back();
}

} // namespace

int place(const ViewSlice &s, const double3 c[8])
{
  bool whole = true;
  for (int k = 0; k < 6; k++) {
    int in = 0;
    for (int i = 0; i < 8; i++) {
      in += s.inside(k, c[i]) >= 0.0 ? 1 : 0;
    }
    if (in == 0) {
      return -1;
    }
    whole = whole && in == 8;
  }
  return whole ? 1 : 0;
}

ViewSlice::ViewSlice(const ViewMatrices &v, double from, double to)
{
  const Mat4d &m = v.viewProjection;
  for (int k = 0; k < 4; k++) {
    const double sign = k & 1 ? 1.0 : -1.0;
    const int row = k >> 1;
    for (int c = 0; c < 3; c++) {
      normals_[k][c] = m.at(3, c) + sign * m.at(row, c);
    }
    offsets_[k] = m.at(3, 3) + sign * m.at(row, 3);
  }
  forward_ = double3(-v.view.at(2, 0), -v.view.at(2, 1), -v.view.at(2, 2));
  back_ = -v.view.at(2, 3);
  normals_[4] = forward_;
  offsets_[4] = back_ - from;
  normals_[5] = forward_ * -1.0;
  offsets_[5] = to - back_;
  /* The corners at each distance: on the view's axes, clip x and y are ±w there. */
  const Mat4d &p = v.projection;
  const double3 right(v.view.at(0, 0), v.view.at(0, 1), v.view.at(0, 2));
  const double3 up(v.view.at(1, 0), v.view.at(1, 1), v.view.at(1, 2));
  const double3 eye = forward_ * v.view.at(2, 3) - right * v.view.at(0, 3) - up * v.view.at(1, 3);
  for (int i = 0; i < 8; i++) {
    const double d = i & 4 ? to : from;
    const double w = -p.at(3, 2) * d + p.at(3, 3);
    const double x = ((i & 1 ? 1.0 : -1.0) * w + p.at(0, 2) * d - p.at(0, 3)) / p.at(0, 0);
    const double y = ((i & 2 ? 1.0 : -1.0) * w + p.at(1, 2) * d - p.at(1, 3)) / p.at(1, 1);
    corners_[i] = eye + right * x + up * y + forward_ * d;
  }
  pixelSlope_ = -p.at(3, 2) * 2.0 / (p.at(1, 1) * 1024.0);
  pixelConstant_ = p.at(3, 3) * 2.0 / (p.at(1, 1) * 1024.0);
}

double ViewSlice::pixelAt(double depth) const
{
  return pixelSlope_ * depth + pixelConstant_;
}

namespace {

/* The corners of a box cut by the view are the corners of its sides cut by the view and of the view's sides cut by the box. */
void clipBox(const ViewSlice &slice, const double3 c[8], Vector<double3> *out)
{
  double3 normals[3];
  double lows[3], highs[3];
  for (int k = 0; k < 3; k++) {
    normals[k] = c[1 << k] - c[0];
    lows[k] = normals[k].dot(c[0]);
    highs[k] = normals[k].dot(c[1 << k]);
  }
  for (const auto &side : kSides) {
    Polygon q, r;
    for (int i = 0; i < 4; i++) {
      q.p[q.n++] = c[side[i]];
      r.p[r.n++] = slice.corner(side[i]);
    }
    clipPolygon(slice, &q, out);
    for (int k = 0; k < 6 && r.n > 0; k++) {
      const int axis = k >> 1;
      clipBy(&r, [&](const double3 &a) {
        const double at = normals[axis].dot(a);
        return k & 1 ? highs[axis] - at : at - lows[axis];
      });
    }
    for (int i = 0; i < r.n; i++) {
      out->append(r.p[i]);
    }
  }
}

/* The triangles of group @p g, clipped. */
void clipTriangles(const ViewSlice &slice, const Placed &p, const double3 &origin, const Clusters &groups, size_t g,
                   Vector<double3> *out)
{
  const size_t last = std::min(groups.triangles.size(), (g + 1) * kCluster);
  for (size_t t = g * kCluster; t < last; t++) {
    Polygon q;
    for (uint32_t k = 0; k < 3; k++) {
      const float3 a = p.mesh->position(p.mesh->indices[int(groups.triangles[t] * 3 + k)]);
      q.p[q.n++] = p.world.point(double3(a[0], a[1], a[2])) - origin;
    }
    clipPolygon(slice, &q, out);
  }
}

} // namespace

double nearestSeen(const ViewSlice &slice, const Placed &p, const Bounds3d &world, const double3 &origin, double best)
{
  Vector<double3> region;
  if (p.clump != nullptr) {
    regionSeen(slice, p, world, origin, ClipTo::Boxes, &region);
    for (const double3 &q : region) {
      best = std::min(best, slice.depth(q));
    }
    return best;
  }
  const Clusters &groups = clustersOf(*p.mesh);
  for (size_t g = 0; g < groups.boxes.size(); g++) {
    const Bounds3f &b = groups.boxes[g];
    double3 c[8];
    double from = INFINITY;
    for (int i = 0; i < 8; i++) {
      c[i] = p.world.point(double3(i & 1 ? b.max[0] : b.min[0], i & 2 ? b.max[1] : b.min[1], i & 4 ? b.max[2] : b.min[2])) -
             origin;
      from = std::min(from, slice.depth(c[i]));
    }
    if (from >= best || place(slice, c) < 0) {
      continue;
    }
    region.clear();
    clipTriangles(slice, p, origin, groups, g, &region);
    for (const double3 &q : region) {
      best = std::min(best, slice.depth(q));
    }
  }
  return best;
}

void regionSeen(const ViewSlice &slice, const Placed &p, const Bounds3d &world, const double3 &origin, ClipTo clipTo,
                Vector<double3> *out)
{
  double3 c[8];
  const Bounds3d bounds{world.min - origin, world.max - origin};
  for (int i = 0; i < 8; i++) {
    c[i] = double3(i & 1 ? bounds.max[0] : bounds.min[0], i & 2 ? bounds.max[1] : bounds.min[1],
                   i & 4 ? bounds.max[2] : bounds.min[2]);
  }
  const int where = place(slice, c);
  if (where != 0) {
    for (int i = 0; where > 0 && i < 8; i++) {
      out->append(c[i]);
    }
    return;
  }
  /* A small mesh's one group is its whole box, which may be turned: then its own box fits closer than the world's. */
  if (clipTo == ClipTo::Boxes || p.clump != nullptr) {
    clipBox(slice, c, out);
    return;
  }
  const Clusters &groups = clustersOf(*p.mesh);
  for (size_t g = 0; g < groups.boxes.size(); g++) {
    const Bounds3f &b = groups.boxes[g];
    for (int i = 0; i < 8; i++) {
      c[i] = p.world.point(double3(i & 1 ? b.max[0] : b.min[0], i & 2 ? b.max[1] : b.min[1], i & 4 ? b.max[2] : b.min[2])) -
             origin;
    }
    const int at = place(slice, c);
    if (at < 0) {
      continue;
    }
    if (at > 0) {
      for (const double3 &q : c) {
        out->append(q);
      }
      continue;
    }
    if (clipTo == ClipTo::Groups) {
      clipBox(slice, c, out);
      continue;
    }
    clipTriangles(slice, p, origin, groups, g, out);
  }
}

} // namespace forgedcc::render
