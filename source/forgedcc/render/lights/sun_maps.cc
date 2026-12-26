#include "forgedcc/render/lights/sun_maps.h"

#include "forgedcc/render/lights/light_frame.h"
#include "forgedcc/render/lights/view_slice.h"

#include <algorithm>
#include <cmath>

namespace forgedcc::render {

using litestl::util::Vector;

namespace {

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

/*
 * The distance of the nearest surface in view, or @p best when none is nearer. The boxes go by distance, so few meshes
 * are asked for their triangles. Copies count with their clump's box.
 */
double nearestSurface(const Vector<Receiver> &receivers, const ViewSlice &view, const double3 &origin,
                      TriangleGroups *groups, double best)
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
    best = view.nearest(m, relativeTo(r.placed.world, origin), groups != nullptr ? &groups->of(m) : nullptr, best);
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

SunSlices sliceForSun(const RenderWorld &world, const ViewMatrices &v, uint32_t mapSize, const ShadowView &one,
                      SunShadowSplit split, TriangleGroups *groups)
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
      if (whole.place(b) != ViewSlice::Place::Outside) {
        Receiver r{p, b};
        whole.depths(b, &r.from, &r.to);
        receivers.append(r);
      }
    });
  }
  const double nearest = nearestSurface(receivers, whole, v.origin, groups, fine);
  if (nearest >= fine) {
    return s;
  }

  Vector<double3> part;
  double farthest = nearest;
  for (const Receiver &r : receivers) {
    if (r.to <= farthest) {
      continue;
    }
    if (whole.place(r.box) == ViewSlice::Place::Inside) {
      farthest = r.to;
      continue;
    }
    part.clear();
    whole.clip(r.box, &part);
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
      const ViewSlice::Place place = slice.place(r.box);
      if (place == ViewSlice::Place::Inside) {
        double3 corners[8];
        boxCorners(r.box, double3(0.0, 0.0, 0.0), corners);
        for (const double3 &p : corners) {
          s.seen[i].append(p);
        }
      }
      else if (place == ViewSlice::Place::Across) {
        slice.clip(r.box, &s.seen[i]);
      }
    }
  }
  s.split = true;
  return s;
}

void fitQuarters(ShadowView *s, const SunSlices &slices, const ViewMatrices &v, uint32_t mapSize,
                 const float3 &direction)
{
  const LightFrame frame(direction);
  const double n = double(mapSize / kSunQuarterSide);
  Vector<Bounds3d> casters;
  casters.resize(slices.casters.size());
  for (int i = 0; i < int(casters.size()); i++) {
    casters[i] = frame.of(slices.casters[i], double3(0.0, 0.0, 0.0));
  }
  s->split = true;
  for (uint32_t i = 0; i < kSunQuarters; i++) {
    SunQuarter &q = s->quarters[i];
    q = SunQuarter();
    Bounds3d seen;
    for (const double3 &p : slices.seen[i]) {
      seen.add(frame.of(p));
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

ShadowView fitSun(const RenderWorld &world, const ViewMatrices &v, uint32_t mapSize, SunShadowSplit split,
                  TriangleGroups *groups, SunSlices *slices)
{
  ShadowView s = fitShadow(world, v, mapSize);
  SunSlices own;
  SunSlices &parts = slices != nullptr ? *slices : own;
  parts = sliceForSun(world, v, mapSize, s, split, groups);
  if (parts.split) {
    fitQuarters(&s, parts, v, mapSize, world.lights.sun.direction);
  }
  return s;
}

} // namespace forgedcc::render
