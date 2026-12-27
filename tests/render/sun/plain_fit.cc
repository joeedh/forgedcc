/* Stage 2's fit of the sun's maps (plain_fit.h), but every triangle is looked at, not groups, and boxes are always turned
 * corner by corner. */
#include "plain_fit.h"

#include "forgedcc/render/lights/light_frame.h"
#include "forgedcc/render/lights/sun_maps.h"
#include "forgedcc/render/lights/view_slice.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace sunTests {

using namespace forgedcc::render;
using litestl::util::Vector;

namespace {

/* The distance of the nearest corner of @p b, in the world, along the view direction. */
double nearestCorner(const ViewMatrices &v, const Bounds3d &b)
{
  double d = -v.view.at(2, 3);
  for (int k = 0; k < 3; k++) {
    const double along = -v.view.at(2, k);
    d += along * ((along > 0.0 ? b.min[k] : b.max[k]) - v.origin[k]);
  }
  return d;
}

/* The corners of a box, by bits: 1 is its far x, 2 its far y and 4 its far z. */
double3 cornerOf(const Bounds3d &b, int i)
{
  return double3(i & 1 ? b.max[0] : b.min[0], i & 2 ? b.max[1] : b.min[1], i & 4 ? b.max[2] : b.min[2]);
}

/* The six sides of a box or a slice, by such corners. */
constexpr int kSides[6][4] = {{0, 2, 6, 4}, {1, 3, 7, 5}, {0, 1, 5, 4}, {2, 3, 7, 6}, {0, 1, 3, 2}, {4, 5, 7, 6}};

/* The least and the largest value of normal · p over a box. */
template <typename T> void spread(const double3 &normal, const Bounds<T> &b, double *least, double *most)
{
  *least = *most = 0.0;
  for (int k = 0; k < 3; k++) {
    const double low = normal[k] * double(b.min[k]), high = normal[k] * double(b.max[k]);
    *least += low < high ? low : high;
    *most += low < high ? high : low;
  }
}

class PlainSlice {
public:
  PlainSlice(const ViewMatrices &v, double from, double to);
  double depth(const double3 &p) const
  {
    return forward_.dot(p) + back_;
  }
  void depths(const Bounds3d &box, double *from, double *to) const;
  enum class Place { Outside, Across, Inside };
  Place place(const Bounds3d &box) const;
  void clip(const Bounds3d &box, Vector<double3> *out) const;
  double nearest(const RenderMesh &m, const Mat4d &world, double best) const;

private:
  struct Plane {
    double3 normal;
    double offset = 0.0;
    double at(const double3 &p) const
    {
      return normal.dot(p) + offset;
    }
  };
  struct Polygon;
  static void cut(Polygon *polygon, const Plane &plane);

  Plane planes_[6];
  double3 corners_[8];
  double3 forward_;
  double back_ = 0.0;
};

struct PlainSlice::Polygon {
  double3 p[16];
  int n = 0;
};

void PlainSlice::cut(Polygon *polygon, const Plane &plane)
{
  Polygon out;
  for (int i = 0; i < polygon->n; i++) {
    const double3 &p = polygon->p[i], &q = polygon->p[(i + 1) % polygon->n];
    const double dp = plane.at(p), dq = plane.at(q);
    if (dp >= 0.0) {
      out.p[out.n++] = p;
    }
    if ((dp >= 0.0) != (dq >= 0.0)) {
      out.p[out.n++] = p + (q - p) * (dp / (dp - dq));
    }
  }
  *polygon = out;
}

PlainSlice::PlainSlice(const ViewMatrices &v, double from, double to)
{
  constexpr double wider = 1.0 + kSliceMargin;
  const Mat4d &m = v.viewProjection;
  for (int k = 0; k < 4; k++) {
    /* Clip x or y within ±w, and a little more. */
    const double sign = k & 1 ? 1.0 : -1.0;
    const int row = k >> 1;
    for (int c = 0; c < 3; c++) {
      planes_[k].normal[c] = wider * m.at(3, c) + sign * m.at(row, c);
    }
    planes_[k].offset = wider * m.at(3, 3) + sign * m.at(row, 3);
  }
  forward_ = double3(-v.view.at(2, 0), -v.view.at(2, 1), -v.view.at(2, 2));
  back_ = -v.view.at(2, 3);
  planes_[4] = {forward_, back_ - from};
  planes_[5] = {forward_ * -1.0, to - back_};
  /* The corners at each distance, on the view's axes: clip x and y are ±w there. */
  const Mat4d &p = v.projection;
  const double3 right(v.view.at(0, 0), v.view.at(0, 1), v.view.at(0, 2));
  const double3 up(v.view.at(1, 0), v.view.at(1, 1), v.view.at(1, 2));
  const double3 eye = forward_ * v.view.at(2, 3) - right * v.view.at(0, 3) - up * v.view.at(1, 3);
  for (int i = 0; i < 8; i++) {
    const double d = i & 4 ? to : from;
    const double w = wider * (-p.at(3, 2) * d + p.at(3, 3));
    const double x = ((i & 1 ? 1.0 : -1.0) * w + p.at(0, 2) * d - p.at(0, 3)) / p.at(0, 0);
    const double y = ((i & 2 ? 1.0 : -1.0) * w + p.at(1, 2) * d - p.at(1, 3)) / p.at(1, 1);
    corners_[i] = eye + right * x + up * y + forward_ * d;
  }
}

void PlainSlice::depths(const Bounds3d &box, double *from, double *to) const
{
  spread(forward_, box, from, to);
  *from += back_;
  *to += back_;
}

PlainSlice::Place PlainSlice::place(const Bounds3d &box) const
{
  bool inside = true;
  for (const Plane &plane : planes_) {
    double least, most;
    spread(plane.normal, box, &least, &most);
    if (most + plane.offset < 0.0) {
      return Place::Outside;
    }
    inside = inside && least + plane.offset >= 0.0;
  }
  return inside ? Place::Inside : Place::Across;
}

/* The corners of what a box and a slice share are those of the box's sides cut by the slice, and of the slice's sides cut
 * by the box. */
void PlainSlice::clip(const Bounds3d &box, Vector<double3> *out) const
{
  Plane around[6];
  for (int k = 0; k < 6; k++) {
    const double sign = k & 1 ? -1.0 : 1.0;
    around[k].normal = double3(0.0, 0.0, 0.0);
    around[k].normal[k >> 1] = sign;
    around[k].offset = -sign * (k & 1 ? box.max[k >> 1] : box.min[k >> 1]);
  }
  for (const auto &side : kSides) {
    Polygon ofBox, ofSlice;
    for (int i = 0; i < 4; i++) {
      ofBox.p[ofBox.n++] = cornerOf(box, side[i]);
      ofSlice.p[ofSlice.n++] = corners_[side[i]];
    }
    for (int k = 0; k < 6 && ofBox.n > 0; k++) {
      cut(&ofBox, planes_[k]);
    }
    for (int k = 0; k < 6 && ofSlice.n > 0; k++) {
      cut(&ofSlice, around[k]);
    }
    for (const Polygon *q : {&ofBox, &ofSlice}) {
      for (int i = 0; i < q->n; i++) {
        out->append(q->p[i]);
      }
    }
  }
}

double PlainSlice::nearest(const RenderMesh &m, const Mat4d &world, double best) const
{
  /* The slice goes into the mesh's space, so no vertex has to leave it. */
  const auto local = [&world](const Plane &p) {
    Plane q;
    for (int c = 0; c < 3; c++) {
      q.normal[c] = p.normal[0] * world.at(0, c) + p.normal[1] * world.at(1, c) + p.normal[2] * world.at(2, c);
    }
    q.offset = p.at(double3(world.at(0, 3), world.at(1, 3), world.at(2, 3)));
    return q;
  };
  Plane planes[6];
  for (int k = 0; k < 6; k++) {
    planes[k] = local(planes_[k]);
  }
  const Plane along = local({forward_, back_});
  for (uint32_t t = 0; t < m.triangleCount(); t++) {
    Polygon q;
    double from = best;
    for (uint32_t k = 0; k < 3; k++) {
      const float3 p = m.position(m.indices[int(t * 3 + k)]);
      q.p[q.n] = double3(p[0], p[1], p[2]);
      from = std::fmin(from, along.at(q.p[q.n++]));
    }
    if (from >= best) {
      continue;
    }
    for (int k = 0; k < 6 && q.n > 0; k++) {
      cut(&q, planes[k]);
    }
    for (int i = 0; i < q.n; i++) {
      best = std::fmin(best, along.at(q.p[i]));
    }
  }
  return best;
}

/* What a frame draws and the camera may see: a mesh, or a clump of copies. */
struct Receiver {
  Placed placed;
  /** Relative to the camera's origin. */
  Bounds3d box;
  /** The distances of its box along the view. */
  double from = 0.0, to = 0.0;
};

/* A pixel's height at distance @p d, in a picture of kSplitPictureHeight. */
double pixelAt(const ViewMatrices &v, double d)
{
  const Mat4d &p = v.projection;
  return 2.0 * (p.at(3, 3) - p.at(3, 2) * d) / (p.at(1, 1) * kSplitPictureHeight);
}

/* The distance from which a texel of @p one is fine: 0 when it is everywhere, and at most @p far. */
double fineFrom(const ViewMatrices &v, const ShadowView &one, const float3 &direction, double far)
{
  const double sine = std::fabs(LightFrame(direction).z[2]);
  const double length = one.texelWorld / std::fmax(sine, kSplitLowestSun);
  /* A pixel grows evenly with the distance, or not at all. */
  const double at0 = kSplitPixels * pixelAt(v, 0.0), more = kSplitPixels * pixelAt(v, 1.0) - at0;
  if (length <= at0) {
    return 0.0;
  }
  return more > 0.0 ? std::fmin(far, (length - at0) / more) : far;
}

double nearestSurface(const Vector<Receiver> &receivers, const PlainSlice &view, const double3 &origin, double best)
{
  Vector<uint32_t> order;
  for (uint32_t i = 0; i < uint32_t(receivers.size()); i++) {
    if (receivers[int(i)].from < best) {
      order.append(i);
    }
  }
  std::sort(order.begin(), order.end(), [&receivers](uint32_t a, uint32_t b) {
    const double x = receivers[int(a)].from, y = receivers[int(b)].from;
    return x < y || (x == y && a < b);
  });
  Vector<double3> part;
  for (uint32_t i : order) {
    const Receiver &r = receivers[int(i)];
    if (r.from >= best) {
      break;
    }
    if (r.placed.clump != nullptr) {
      part.clear();
      view.clip(r.box, &part);
      for (const double3 &p : part) {
        best = std::fmin(best, view.depth(p));
      }
      continue;
    }
    const RenderMesh &m = *r.placed.mesh;
    best = view.nearest(m, relativeTo(r.placed.world, origin), best);
  }
  return best;
}

/* @p d to the next half power of two below or above it, so that the maps' ends seldom move. */
double steadyDistance(double d, bool up)
{
  const double steps = 2.0 * std::log2(d);
  return std::exp2(0.5 * (up ? std::ceil(steps) : std::floor(steps)));
}

/* The box around the corners of @p b, less @p origin, on the axes of @p frame. */
Bounds3d turned(const LightFrame &frame, const Bounds3d &b, const double3 &origin)
{
  Bounds3d out;
  for (int i = 0; i < 8; i++) {
    out.add(frame.of(cornerOf(b, i) - origin));
  }
  return out;
}

struct PlainSlices {
  bool split = false;
  double ends[kSunQuarters + 1] = {};
  Vector<Bounds3d> inside[kSunQuarters];
  Vector<double3> seen[kSunQuarters];
  Vector<Bounds3d> casters;
};

PlainSlices plainSlices(const RenderWorld &world, const ViewMatrices &v, uint32_t mapSize, const ShadowView &one,
                      SunShadowSplit split)
{
  PlainSlices s;
  if (!one.valid || split == SunShadowSplit::Never || mapSize / kSunQuarterSide <= 2 * uint32_t(kShadowMarginTexels)) {
    return s;
  }
  const double nearClip = world.camera.nearClip, farClip = world.camera.farClip;
  const double fine = split == SunShadowSplit::Always ? farClip : fineFrom(v, one, world.lights.sun.direction, farClip);
  if (fine <= nearClip || one.nearestBox >= fine) {
    return s;
  }

  const PlainSlice whole(v, nearClip, farClip);
  const MeshIndex index(world);
  Vector<Receiver> receivers;
  for (const RenderObject &o : world.objects) {
    if (!o.visible) {
      continue;
    }
    forEachPlaced(index, o, [&](const Placed &p) {
      if (p.mesh == nullptr || p.mesh->indices.size() == 0) {
        return;
      }
      Bounds3d b = p.bounds();
      b.min = b.min - v.origin;
      b.max = b.max - v.origin;
      if (o.castsShadows) {
        s.casters.append(b);
      }
      if (whole.place(b) != PlainSlice::Place::Outside) {
        Receiver r{p, b};
        whole.depths(b, &r.from, &r.to);
        receivers.append(r);
      }
    });
  }
  const double nearest = nearestSurface(receivers, whole, v.origin, fine);
  if (nearest >= fine) {
    return s;
  }

  Vector<double3> part;
  double farthest = nearest;
  for (const Receiver &r : receivers) {
    if (r.to <= farthest) {
      continue;
    }
    if (whole.place(r.box) == PlainSlice::Place::Inside) {
      farthest = r.to;
      continue;
    }
    part.clear();
    whole.clip(r.box, &part);
    for (const double3 &p : part) {
      farthest = std::fmax(farthest, whole.depth(p));
    }
  }
  const double from = std::fmax(nearClip, steadyDistance(nearest, false));
  const double to = std::fmin(farClip, steadyDistance(farthest, true));
  for (uint32_t i = 0; i <= kSunQuarters; i++) {
    s.ends[i] = from * std::pow(to / from, double(i) / double(kSunQuarters));
  }
  s.ends[kSunQuarters] = to;
  for (uint32_t i = 0; i < kSunQuarters; i++) {
    const PlainSlice slice(v, s.ends[i], s.ends[i + 1]);
    for (const Receiver &r : receivers) {
      if (r.from > s.ends[i + 1] || r.to < s.ends[i]) {
        continue;
      }
      const PlainSlice::Place place = slice.place(r.box);
      if (place == PlainSlice::Place::Inside) {
        s.inside[i].append(r.box);
      }
      else if (place == PlainSlice::Place::Across) {
        slice.clip(r.box, &s.seen[i]);
      }
    }
  }
  s.split = true;
  return s;
}

void plainQuarters(ShadowView *s, const PlainSlices &slices, const ViewMatrices &v, uint32_t mapSize,
                   const float3 &direction)
{
  const LightFrame frame(direction);
  const double n = double(mapSize / kSunQuarterSide);
  Vector<Bounds3d> casters;
  casters.resize(slices.casters.size());
  for (int i = 0; i < int(casters.size()); i++) {
    casters[i] = turned(frame, slices.casters[i], double3(0, 0, 0));
  }
  s->split = true;
  for (uint32_t i = 0; i < kSunQuarters; i++) {
    SunQuarter &q = s->quarters[i];
    q = SunQuarter();
    Bounds3d seen;
    for (const double3 &p : slices.seen[i]) {
      seen.add(frame.of(p));
    }
    for (const Bounds3d &b : slices.inside[i]) {
      const Bounds3d l = turned(frame, b, double3(0, 0, 0));
      seen.add(l.min);
      seen.add(l.max);
    }
    if (seen.empty()) {
      continue;
    }
    double low[2], side[2];
    for (int k = 0; k < 2; k++) {
      const double centre = 0.5 * (seen.min[k] + seen.max[k]);
      const double width = std::fmax(seen.max[k] - seen.min[k], 1e-6 * (1.0 + std::fabs(centre)));
      /* A size from a list, and edges at whole texels counted from the world's origin. */
      const double texel = std::exp2(0.25 * std::ceil(4.0 * std::log2(width / (n - 2.0 * kShadowMarginTexels))));
      const double origin = v.origin.dot(k == 0 ? frame.x : frame.y);
      low[k] = std::floor((centre + origin) / texel - 0.5 * n) * texel - origin;
      side[k] = texel * n;
      q.texelWorld[k] = texel;
    }
    double nearest = seen.max[2], farthest = seen.min[2];
    for (const Bounds3d &c : casters) {
      if (c.max[0] >= low[0] && c.min[0] <= low[0] + side[0] && c.max[1] >= low[1] && c.min[1] <= low[1] + side[1]) {
        nearest = std::fmax(nearest, c.max[2]);
      }
    }
    padDepths(&nearest, &farthest);
    q.depthSpan = nearest - farthest;
    q.valid = true;
    Mat4d &m = q.viewProjection;
    for (int c = 0; c < 3; c++) {
      m.at(0, c) = frame.x[c] * 2.0 / side[0];
      m.at(1, c) = frame.y[c] * 2.0 / side[1];
      m.at(2, c) = frame.z[c] / q.depthSpan;
      m.at(3, c) = 0.0;
    }
    m.at(0, 3) = -1.0 - 2.0 * low[0] / side[0];
    m.at(1, 3) = -1.0 - 2.0 * low[1] / side[1];
    m.at(2, 3) = -farthest / q.depthSpan;
    m.at(3, 3) = 1.0;
  }
}

template <typename T> bool equal(const T &a, const T &b)
{
  return memcmp(&a, &b, sizeof(T)) == 0;
}

} // namespace

ShadowView plainFitAlong(const RenderWorld &world, const ViewMatrices &v, uint32_t mapSize, const float3 &direction)
{
  ShadowView s;
  if (mapSize <= 2 * uint32_t(kShadowMarginTexels)) {
    return s;
  }
  const LightFrame frame(direction);

  const MeshIndex index(world);

  /* The receivers, in the world and seen from the sun. */
  s.nearestBox = INFINITY;
  Bounds3d seen;
  for (const RenderObject &o : world.objects) {
    if (!o.visible) {
      continue;
    }
    forEachPlaced(index, o, [&](const Placed &p) {
      if (p.mesh == nullptr || p.mesh->indices.size() == 0) {
        return;
      }
      const Bounds3d b = p.bounds();
      if (!boundsInView(v, b)) {
        return;
      }
      s.receivers.add(b.min);
      s.receivers.add(b.max);
      s.nearestBox = std::fmin(s.nearestBox, nearestCorner(v, b));
      const Bounds3d l = turned(frame, b, v.origin);
      seen.add(l.min);
      seen.add(l.max);
    });
  }
  if (seen.empty()) {
    return s;
  }

  /* A square across the sun, with the margin outside the receivers. */
  const double cx = 0.5 * (seen.min[0] + seen.max[0]), cy = 0.5 * (seen.min[1] + seen.max[1]);
  double side = std::fmax(seen.max[0] - seen.min[0], seen.max[1] - seen.min[1]);
  side = std::fmax(side, 1e-6 * (1.0 + std::fabs(cx) + std::fabs(cy)));
  side *= double(mapSize) / (double(mapSize) - 2.0 * kShadowMarginTexels);
  const double half = 0.5 * side;

  /* Depth: from the receivers' far side to the nearest point towards the sun of anything over them. */
  double nearest = seen.max[2], farthest = seen.min[2];
  for (const RenderObject &o : world.objects) {
    if (!o.visible || !o.castsShadows) {
      continue;
    }
    forEachPlaced(index, o, [&](const Placed &p) {
      if (p.mesh == nullptr || p.mesh->indices.size() == 0) {
        return;
      }
      const Bounds3d l = turned(frame, p.bounds(), v.origin);
      const bool over = l.max[0] >= cx - half && l.min[0] <= cx + half && l.max[1] >= cy - half &&
                        l.min[1] <= cy + half;
      if (over && l.max[2] > nearest) {
        nearest = l.max[2];
      }
    });
  }
  padDepths(&nearest, &farthest);
  const double span = nearest - farthest;

  /* Rows: x and y across the map to [-1, 1], and depth 1 at `nearest`, 0 at `farthest`. */
  Mat4d &m = s.viewProjection;
  const double k = 2.0 / side;
  for (int c = 0; c < 3; c++) {
    m.at(0, c) = frame.x[c] * k;
    m.at(1, c) = frame.y[c] * k;
    m.at(2, c) = frame.z[c] / span;
    m.at(3, c) = 0.0;
  }
  m.at(0, 3) = -cx * k;
  m.at(1, 3) = -cy * k;
  m.at(2, 3) = -farthest / span;
  m.at(3, 3) = 1.0;
  s.texelWorld = side / double(mapSize);
  s.depthSpan = span;
  s.valid = true;
  return s;
}

ShadowView plainFitSun(const RenderWorld &world, const ViewMatrices &v, uint32_t mapSize, SunShadowSplit split,
                       const float3 &direction)
{
  const SunLight &sun = world.lights.sun;
  if (!sun.shadowed || sun.intensity <= 0.0f) {
    return ShadowView();
  }
  /* The slices are those of the sun's middle, whatever point of it the light comes from. */
  const ShadowView middle = plainFitAlong(world, v, mapSize, sun.direction);
  const PlainSlices slices = plainSlices(world, v, mapSize, middle, split);
  if (!slices.split) {
    return plainFitAlong(world, v, mapSize, direction);
  }
  ShadowView s = middle;
  plainQuarters(&s, slices, v, mapSize, direction);
  return s;
}

bool sameFit(const ShadowView &a, const ShadowView &b)
{
  bool same = a.valid == b.valid && a.split == b.split && equal(a.viewProjection, b.viewProjection) &&
              equal(a.texelWorld, b.texelWorld) && equal(a.depthSpan, b.depthSpan) && equal(a.receivers, b.receivers) &&
              equal(a.nearestBox, b.nearestBox);
  for (uint32_t i = 0; i < kSunQuarters; i++) {
    const SunQuarter &p = a.quarters[i], &q = b.quarters[i];
    same = same && p.valid == q.valid && equal(p.viewProjection, q.viewProjection) &&
           equal(p.texelWorld[0], q.texelWorld[0]) && equal(p.texelWorld[1], q.texelWorld[1]) && equal(p.depthSpan, q.depthSpan);
  }
  return same;
}

} // namespace sunTests
