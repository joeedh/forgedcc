#include "forgedcc/render/lights/view_slice.h"

#include <cmath>

namespace forgedcc::render {

using litestl::util::Vector;

namespace {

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

} // namespace

struct ViewSlice::Polygon {
  double3 p[16];
  int n = 0;
};

void ViewSlice::cut(Polygon *polygon, const Plane &plane)
{
  double at[16];
  bool whole = true;
  for (int i = 0; i < polygon->n; i++) {
    at[i] = plane.at(polygon->p[i]);
    whole = whole && at[i] >= 0.0;
  }
  /* Most planes cut nothing off, and a copy of the points would take most of the time. */
  if (whole) {
    return;
  }
  Polygon out;
  for (int i = 0; i < polygon->n; i++) {
    const int next = (i + 1) % polygon->n;
    const double3 &p = polygon->p[i], &q = polygon->p[next];
    const double dp = at[i], dq = at[next];
    if (dp >= 0.0) {
      out.p[out.n++] = p;
    }
    if ((dp >= 0.0) != (dq >= 0.0)) {
      out.p[out.n++] = p + (q - p) * (dp / (dp - dq));
    }
  }
  polygon->n = out.n;
  for (int i = 0; i < out.n; i++) {
    polygon->p[i] = out.p[i];
  }
}

ViewSlice::ViewSlice(const ViewMatrices &v, double from, double to)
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

void ViewSlice::depths(const Bounds3d &box, double *from, double *to) const
{
  spread(forward_, box, from, to);
  *from += back_;
  *to += back_;
}

ViewSlice::Place ViewSlice::place(const Bounds3d &box) const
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
void ViewSlice::clip(const Bounds3d &box, Vector<double3> *out) const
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

double ViewSlice::nearest(const RenderMesh &m, const Mat4d &world, const Vector<TriangleGroup> *groups, double best) const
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
  const uint32_t triangles = m.triangleCount(), count = groups != nullptr ? uint32_t(groups->size()) : 1;
  for (uint32_t g = 0; g < count; g++) {
    if (groups != nullptr) {
      const Bounds3f &box = (*groups)[int(g)].box;
      double least, most;
      spread(along.normal, box, &least, &most);
      bool skip = least + along.offset >= best;
      for (int k = 0; k < 6 && !skip; k++) {
        spread(planes[k].normal, box, &least, &most);
        skip = most + planes[k].offset < 0.0;
      }
      if (skip) {
        continue;
      }
    }
    const uint32_t first = groups != nullptr ? g * kTriangleGroup : 0;
    const uint32_t last = groups != nullptr && triangles - first > kTriangleGroup ? first + kTriangleGroup : triangles;
    for (uint32_t t = first; t < last; t++) {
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
  }
  return best;
}

} // namespace forgedcc::render
