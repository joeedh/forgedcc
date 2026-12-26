#include "forgedcc/render/shadow.h"

#include "forgedcc/render/lights/light_frame.h"

#include <cmath>

namespace forgedcc::render {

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

} // namespace

bool boundsInView(const ViewMatrices &v, const Bounds3d &bounds)
{
  if (bounds.empty()) {
    return false;
  }
  double3 c[8];
  boxCorners(bounds, v.origin, c);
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

void padDepths(double *nearest, double *farthest)
{
  const double pad = 0.01 * (*nearest - *farthest) + 1e-4 * (1.0 + std::fabs(*nearest) + std::fabs(*farthest));
  *nearest += pad;
  *farthest -= pad;
}

ShadowView fitShadow(const RenderWorld &world, const ViewMatrices &v, uint32_t mapSize)
{
  return fitShadow(world, v, mapSize, world.lights.sun.direction);
}

ShadowView fitShadow(const RenderWorld &world, const ViewMatrices &v, uint32_t mapSize, const float3 &direction)
{
  const SunLight &sun = world.lights.sun;
  return sun.shadowed && sun.intensity > 0.0f ? fitShadowAlong(world, v, mapSize, direction) : ShadowView();
}

ShadowView fitShadowAlong(const RenderWorld &world, const ViewMatrices &v, uint32_t mapSize, const float3 &direction)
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

} // namespace forgedcc::render
