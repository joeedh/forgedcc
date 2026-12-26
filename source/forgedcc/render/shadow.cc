#include "forgedcc/render/shadow.h"

#include "forgedcc/render/shadow_region.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace forgedcc::render {

namespace {

double3 normalized(const double3 &v)
{
  return v / std::sqrt(v.dot(v));
}

/* The eight corners of @p b, relative to @p origin. */
void corners(const Bounds3d &b, const double3 &origin, double3 out[8])
{
  for (int i = 0; i < 8; i++) {
    out[i] = double3(i & 1 ? b.max[0] : b.min[0], i & 2 ? b.max[1] : b.min[1], i & 4 ? b.max[2] : b.min[2]) - origin;
  }
}

/* The sun's frame: z towards the sun, x and y across it. */
struct LightFrame {
  double3 x, y, z;

  double3 of(const double3 &p) const
  {
    return double3(p.dot(x), p.dot(y), p.dot(z));
  }
  Bounds3d of(const Bounds3d &world, const double3 &origin) const
  {
    double3 c[8];
    corners(world, origin, c);
    Bounds3d b;
    for (const double3 &p : c) {
      b.add(of(p));
    }
    return b;
  }
};

LightFrame lightFrame(const float3 &direction)
{
  LightFrame f;
  f.z = normalized(double3(-direction[0], -direction[1], -direction[2]));
  const double3 helper = std::fabs(f.z[2]) < 0.9 ? double3(0, 0, 1) : double3(1, 0, 0);
  f.x = normalized(helper.cross(f.z));
  f.y = f.z.cross(f.x);
  return f;
}

} // namespace

SunFit sunFitFromEnvironment()
{
  SunFit f;
  const char *e = getenv("FORGEDCC_SUN_FIT");
  int maps = 0;
  if (e != nullptr && sscanf(e, "%d %lf %lf", &maps, &f.coarse, &f.ratio) >= 2 && maps > 0) {
    f.clip = f.rect = f.steady = f.level = f.within = true;
    f.maps = uint32_t(maps);
  }
  return f;
}

bool boundsInView(const ViewMatrices &v, const Bounds3d &bounds)
{
  if (bounds.empty()) {
    return false;
  }
  double3 c[8];
  corners(bounds, v.origin, c);
  double clip[8][4];
  for (int i = 0; i < 8; i++) {
    for (int r = 0; r < 4; r++) {
      clip[i][r] = v.viewProjection.at(r, 0) * c[i][0] + v.viewProjection.at(r, 1) * c[i][1] +
                   v.viewProjection.at(r, 2) * c[i][2] + v.viewProjection.at(r, 3);
    }
  }
  /* The frustum's six planes in clip space, as distances that are negative outside: x and y within
   * ±w, and reversed depth within [0, w]. */
  for (int plane = 0; plane < 6; plane++) {
    bool allOutside = true;
    for (int i = 0; i < 8 && allOutside; i++) {
      const double *p = clip[i];
      double d;
      switch (plane) {
        case 0: d = p[3] - p[0]; break;
        case 1: d = p[3] + p[0]; break;
        case 2: d = p[3] - p[1]; break;
        case 3: d = p[3] + p[1]; break;
        case 4: d = p[3] - p[2]; break;
        default: d = p[2]; break;
      }
      allOutside = d < 0.0;
    }
    if (allOutside) {
      return false;
    }
  }
  return true;
}

ShadowView fitShadow(const RenderWorld &world, const ViewMatrices &v, uint32_t mapSize, const SunFit &fit)
{
  return fitShadow(world, v, mapSize, world.lights.sun.direction, fit);
}

ShadowView fitShadow(const RenderWorld &world, const ViewMatrices &v, uint32_t mapSize, const float3 &direction,
                     const SunFit &fit)
{
  const SunLight &sun = world.lights.sun;
  return sun.shadowed && sun.intensity > 0.0f ? fitShadowAlong(world, v, mapSize, direction, fit) : ShadowView();
}

namespace {

/* One map over @p seen, what it has to cover in the sun's frame: the prototype's. */
void fitMap(ShadowView *s, uint32_t i, const Bounds3d &seen, const LightFrame &frame,
            const litestl::util::Vector<Bounds3d> &casters, const ViewMatrices &v, uint32_t mapSize, const SunFit &fit)
{
  const double n = double(mapSize);
  double sides[2], low[2];
  for (int k = 0; k < 2; k++) {
    const double centre = 0.5 * (seen.min[k] + seen.max[k]);
    sides[k] = std::fmax(seen.max[k] - seen.min[k], 1e-6 * (1.0 + std::fabs(centre)));
  }
  if (!fit.rect) {
    sides[0] = sides[1] = std::fmax(sides[0], sides[1]);
  }
  for (int k = 0; k < 2; k++) {
    const double centre = 0.5 * (seen.min[k] + seen.max[k]);
    double texel = sides[k] / (n - 2.0 * kShadowMarginTexels);
    low[k] = centre - 0.5 * texel * n;
    if (fit.steady) {
      /* A size from a fixed list, and edges at whole texels counted from the world's origin. */
      texel = std::exp2(std::ceil(4.0 * std::log2(texel)) / 4.0);
      const double origin = v.origin.dot(k == 0 ? frame.x : frame.y);
      low[k] = std::floor((centre + origin) / texel - 0.5 * n) * texel - origin;
    }
    sides[k] = texel * n;
    s->texels[i][k] = texel;
  }
  double nearest = seen.max[2], farthest = seen.min[2];
  for (const Bounds3d &l : casters) {
    if (l.max[0] >= low[0] && l.min[0] <= low[0] + sides[0] && l.max[1] >= low[1] && l.min[1] <= low[1] + sides[1]) {
      nearest = std::fmax(nearest, l.max[2]);
    }
  }
  const double pad = 0.01 * (nearest - farthest) + 1e-4 * (1.0 + std::fabs(nearest) + std::fabs(farthest));
  nearest += pad;
  farthest -= pad;
  const double span = nearest - farthest;
  Mat4d &m = s->matrices[i];
  for (int c = 0; c < 3; c++) {
    m.at(0, c) = frame.x[c] * 2.0 / sides[0];
    m.at(1, c) = frame.y[c] * 2.0 / sides[1];
    m.at(2, c) = frame.z[c] / span;
    m.at(3, c) = 0.0;
  }
  m.at(0, 3) = -1.0 - 2.0 * low[0] / sides[0];
  m.at(1, 3) = -1.0 - 2.0 * low[1] / sides[1];
  m.at(2, 3) = -farthest / span;
  m.at(3, 3) = 1.0;
  if (i == 0) {
    s->viewProjection = m;
    s->depthSpan = span;
    s->texelWorld = std::fmax(s->texels[0][0], s->texels[0][1]);
  }
}

/* The prototype's fit: to what the camera sees, by one map or several. False leaves @p s as it was: the old fit serves. */
bool fitToView(ShadowView *s, const RenderWorld &world, const ViewMatrices &v, uint32_t mapSize, const LightFrame &frame,
               const SunFit &fit)
{
  const MeshIndex index(world);
  struct Receiver {
    Placed placed;
    Bounds3d bounds;
    /** In the sun's frame, and along the view. */
    Bounds3d light;
    double from = 0.0, to = 0.0;
  };
  ViewSlice whole(v, world.camera.nearClip, world.camera.farClip);
  litestl::util::Vector<Receiver> receivers;
  litestl::util::Vector<Bounds3d> casters;
  for (const RenderObject &o : world.objects) {
    if (!o.visible) {
      continue;
    }
    forEachPlaced(index, o, [&](const Placed &p) {
      if (p.mesh == nullptr || p.mesh->indices.size() == 0) {
        return;
      }
      const Bounds3d b = p.bounds();
      const Bounds3d l = frame.of(b, v.origin);
      if (o.castsShadows) {
        casters.append(l);
      }
      if (boundsInView(v, b)) {
        Receiver r{p, b, l, INFINITY, -INFINITY};
        double3 c[8];
        corners(b, v.origin, c);
        for (const double3 &q : c) {
          r.from = std::fmin(r.from, whole.depth(q));
          r.to = std::fmax(r.to, whole.depth(q));
        }
        receivers.append(r);
        s->receivers.add(b.min);
        s->receivers.add(b.max);
      }
    });
  }
  litestl::util::Vector<double3> region;
  Bounds3d all;
  double nearest = world.camera.farClip, farthest = world.camera.nearClip;
  const auto collect = [&](const ViewSlice &slice, double from, double to, Bounds3d *seen, bool depths) {
    for (const Receiver &r : receivers) {
      if (r.from > to || r.to < from) {
        continue;
      }
      double3 c[8];
      corners(r.bounds, v.origin, c);
      const int where = place(slice, c);
      if (!fit.clip || where > 0) {
        seen->add(r.light.min);
        seen->add(r.light.max);
      }
      if (where != 0) {
        nearest = where > 0 && depths ? std::fmin(nearest, r.from) : nearest;
        farthest = where > 0 && depths ? std::fmax(farthest, r.to) : farthest;
        continue;
      }
      region.clear();
      regionSeen(slice, r.placed, r.bounds, v.origin, fit.clipTo, &region);
      for (const double3 &q : region) {
        if (fit.clip) {
          seen->add(frame.of(q));
        }
        if (depths) {
          const double d = slice.depth(q);
          nearest = std::fmin(nearest, d);
          farthest = std::fmax(farthest, d);
        }
      }
    }
  };
  collect(whole, world.camera.nearClip, world.camera.farClip, &all, true);
  if (all.empty() || farthest <= nearest) {
    return false;
  }
  double seenFrom = farthest;
  for (const Receiver &r : receivers) {
    if (r.from < seenFrom) {
      seenFrom = nearestSeen(whole, r.placed, r.bounds, v.origin, seenFrom);
    }
  }
  nearest = seenFrom;
  if (fit.coarse > 0.0) {
    const double pixel = whole.pixelAt(nearest);
    const double onGround = s->texelWorld / std::fmax(std::fabs(frame.z[2]), 0.02);
    static const bool logs = getenv("FORGEDCC_SUN_LOG") != nullptr;
    if (logs) {
      fprintf(stderr, "sun: texel %g, nearest %g, ratio %g, level %g\n", s->texelWorld, nearest, s->texelWorld / pixel, onGround / pixel);
    }
    if ((fit.level ? onGround : s->texelWorld) <= fit.coarse * pixel) {
      return false;
    }
  }
  s->maps = fit.maps < 1 ? 1 : (fit.maps > kMaxSunMaps ? kMaxSunMaps : fit.maps);
  s->across = frame.x;
  s->up = frame.y;
  s->normalOffset = fit.normalOffset;
  if (fit.steady) {
    /* Rounded, so that the maps' ends move seldom. */
    nearest = std::fmax(world.camera.nearClip, std::exp2(std::floor(2.0 * std::log2(nearest)) / 2.0));
    farthest = std::fmin(world.camera.farClip, std::exp2(std::ceil(2.0 * std::log2(farthest)) / 2.0));
  }
  double from = nearest;
  for (uint32_t i = 0; i < s->maps; i++) {
    const double t = double(i + 1) / double(s->maps);
    const double even = nearest + (farthest - nearest) * t;
    const double ratio = nearest * std::pow(farthest / nearest, t);
    const double to = i + 1 == s->maps ? farthest : fit.ratio * ratio + (1.0 - fit.ratio) * even;
    Bounds3d seen = all;
    if (s->maps > 1) {
      seen = Bounds3d();
      collect(ViewSlice(v, from, to), from, to, &seen, false);
      seen = seen.empty() ? all : seen;
    }
    s->ends[i] = to;
    fitMap(s, i, seen, frame, casters, v, fit.mapTexels(mapSize, s->maps), fit);
    from = to;
  }
  return true;
}

} // namespace

ShadowView fitShadowAlong(const RenderWorld &world, const ViewMatrices &v, uint32_t mapSize, const float3 &direction,
                          const SunFit &fit)
{
  ShadowView s;
  if (mapSize <= 2 * uint32_t(kShadowMarginTexels)) {
    return s;
  }
  const LightFrame frame = lightFrame(direction);

  const MeshIndex index(world);

  /* The receivers, in the world and seen from the sun. */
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
      const Bounds3d l = frame.of(b, v.origin);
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
      const Bounds3d l = frame.of(p.bounds(), v.origin);
      const bool over = l.max[0] >= cx - half && l.min[0] <= cx + half && l.max[1] >= cy - half &&
                        l.min[1] <= cy + half;
      if (over && l.max[2] > nearest) {
        nearest = l.max[2];
      }
    });
  }
  const double pad = 0.01 * (nearest - farthest) + 1e-4 * (1.0 + std::fabs(nearest) + std::fabs(farthest));
  nearest += pad;
  farthest -= pad;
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
  if (fit.clip || fit.rect || fit.maps > 1 || fit.normalOffset > 0.0f || fit.steady) {
    fitToView(&s, world, v, mapSize, frame, fit);
  }
  return s;
}

} // namespace forgedcc::render
