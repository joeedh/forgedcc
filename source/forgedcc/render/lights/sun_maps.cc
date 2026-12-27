#include "forgedcc/render/lights/sun_maps.h"

#include "forgedcc/render/lights/light_frame.h"
#include "forgedcc/render/lights/view_slice.h"

#include <algorithm>
#include <cmath>

namespace forgedcc::render {

using litestl::util::Vector;

namespace {

/* A box that the camera may see. */
struct Receiver {
  const FitBox *drawn = nullptr;
  /** Whether all of it is in the view. */
  bool inside = false;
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

/*
 * The distance of the nearest surface in view, or @p best when none is nearer. The boxes go by distance, so few meshes
 * are asked for their triangles. Copies count with their clump's box.
 */
double nearestSurface(const RenderWorld &world, const Vector<Receiver> &receivers, const ViewSlice &view,
                      const double3 &origin, TriangleGroups *groups, double best)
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
    if (r.drawn->clump) {
      part.clear();
      view.clip(r.drawn->box, &part);
      for (const double3 &p : part) {
        best = std::fmin(best, view.depth(p));
      }
      continue;
    }
    const RenderMesh &m = *r.drawn->mesh;
    best = view.nearest(m, relativeTo(world.objects[int(r.drawn->object)].world, origin), groups != nullptr ? &groups->of(m) : nullptr, best);
  }
  return best;
}

/* @p d to the next half power of two below or above it, so that the maps' ends seldom move. */
double steadyDistance(double d, bool up)
{
  const double steps = 2.0 * std::log2(d);
  return std::exp2(0.5 * (up ? std::ceil(steps) : std::floor(steps)));
}

} // namespace

SunSlices sliceForSun(const RenderWorld &world, const FitBoxes &boxes, const ViewMatrices &v, uint32_t mapSize,
                      const ShadowView &one, SunShadowSplit split, TriangleGroups *groups)
{
  SunSlices s;
  if (!one.valid || split == SunShadowSplit::Never || mapSize / kSunQuarterSide <= 2 * uint32_t(kShadowMarginTexels)) {
    return s;
  }
  const double nearClip = world.camera.nearClip, farClip = world.camera.farClip;
  const double fine = split == SunShadowSplit::Always ? farClip : fineFrom(v, one, world.lights.sun.direction, farClip);
  if (fine <= nearClip || one.nearestBox >= fine) {
    return s;
  }

  const ViewSlice whole(v, nearClip, farClip);
  Vector<Receiver> receivers;
  receivers.reserve_exact(boxes.boxes.size());
  for (const FitBox &b : boxes.boxes) {
    const ViewSlice::Place place = whole.place(b.box);
    if (place != ViewSlice::Place::Outside) {
      Receiver r;
      r.drawn = &b;
      r.inside = place == ViewSlice::Place::Inside;
      whole.depths(b.box, &r.from, &r.to);
      receivers.append(r);
    }
  }
  const double nearest = nearestSurface(world, receivers, whole, v.origin, groups, fine);
  if (nearest >= fine) {
    return s;
  }

  Vector<double3> part;
  double farthest = nearest;
  for (const Receiver &r : receivers) {
    if (r.to <= farthest) {
      continue;
    }
    if (r.inside) {
      farthest = r.to;
      continue;
    }
    part.clear();
    whole.clip(r.drawn->box, &part);
    for (const double3 &p : part) {
      farthest = std::fmax(farthest, whole.depth(p));
    }
  }
  s.nearest = nearest;
  const double from = std::fmax(nearClip, steadyDistance(nearest, false));
  const double to = std::fmin(farClip, steadyDistance(farthest, true));
  for (uint32_t i = 0; i <= kSunQuarters; i++) {
    s.ends[i] = from * std::pow(to / from, double(i) / double(kSunQuarters));
  }
  s.ends[kSunQuarters] = to;
  for (uint32_t i = 0; i < kSunQuarters; i++) {
    const ViewSlice slice(v, s.ends[i], s.ends[i + 1]);
    for (const Receiver &r : receivers) {
      if (r.from > s.ends[i + 1] || r.to < s.ends[i]) {
        continue;
      }
      const ViewSlice::Place place = slice.place(r.drawn->box);
      if (place == ViewSlice::Place::Inside) {
        s.inside[i].append(r.drawn->box);
      }
      else if (place == ViewSlice::Place::Across) {
        slice.clip(r.drawn->box, &s.seen[i]);
      }
    }
  }
  s.split = true;
  return s;
}

void fitQuarters(ShadowView *s, const SunSlices &slices, const FitBoxes &boxes, const ViewMatrices &v, uint32_t mapSize,
                 const float3 &direction)
{
  const LightFrame frame(direction);
  const double n = double(mapSize / kSunQuarterSide);
  Vector<Bounds3d> casters;
  casters.reserve_exact(boxes.boxes.size());
  for (const FitBox &b : boxes.boxes) {
    if (b.casts) {
      casters.append(frame.around(b.box));
    }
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
      const Bounds3d l = frame.around(b);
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

ShadowView fitSun(const RenderWorld &world, const FitBoxes &boxes, const ViewMatrices &v, uint32_t mapSize,
                  SunShadowSplit split, TriangleGroups *groups, SunSlices *slices)
{
  const float3 &direction = world.lights.sun.direction;
  ShadowView s = castsSunShadow(world) ? fitShadowAlong(boxes, mapSize, direction) : ShadowView();
  SunSlices own;
  SunSlices &parts = slices != nullptr ? *slices : own;
  parts = sliceForSun(world, boxes, v, mapSize, s, split, groups);
  if (parts.split) {
    fitQuarters(&s, parts, boxes, v, mapSize, direction);
  }
  return s;
}

ShadowView fitSun(const RenderWorld &world, const ViewMatrices &v, uint32_t mapSize, SunShadowSplit split,
                  TriangleGroups *groups, SunSlices *slices)
{
  return fitSun(world, castsSunShadow(world) ? fitBoxesOf(world, v) : FitBoxes(), v, mapSize, split, groups, slices);
}

} // namespace forgedcc::render
