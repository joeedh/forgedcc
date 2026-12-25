#include "paths.h"

namespace forgedcc::render::gather {

bool aimAtGlow(const Scene &scene, const double3 &from, const double3 &n, double pick, double x, double y, Aim *out)
{
  const double *sums = scene.glowSums.data();
  const int count = int(scene.glowing.size());
  const int i = (std::min)(count - 1, int(std::upper_bound(sums, sums + count, pick * scene.glowPower()) - sums));
  const GlowingTriangle &g = scene.glowing[i];
  const double r = std::sqrt(x);
  out->to = g.a + g.ab * (r * (1.0 - y)) + g.ac * (r * y) - from;
  const double distanceSq = out->to.dot(out->to), distance = std::sqrt(distanceSq);
  const double here = out->to.dot(n), there = -out->to.dot(g.normal);
  if (!(here > 0.0) || !(there > 0.0)) {
    return false;
  }
  out->cosHere = here / distance;
  out->radiance = g.radiance;
  out->chance = aimedChance(scene, (g.radiance[0] + g.radiance[1] + g.radiance[2]) / 3.0, distanceSq, there / distance);
  return true;
}

double3 lightsAt(const Scene &scene, const double3 &p, const double3 &n, int64_t *rays)
{
  double3 light(0.0, 0.0, 0.0);
  const RenderLights &lights = scene.world().lights;
  const SunLight &sun = lights.sun;
  if (sun.intensity > 0.0f) {
    double3 toward = wide(sun.direction) * -1.0;
    toward.normalize();
    const double facing = toward.dot(n);
    if (facing > 0.0) {
      *rays += sun.shadowed ? 1 : 0;
      if (!sun.shadowed || scene.open(p, toward)) {
        light += wide(sun.color) * (double(sun.intensity) * facing);
      }
    }
  }
  for (const PointLight &l : lights.points) {
    const double3 to = l.position - scene.centre() - p;
    const double facing = to.dot(n);
    if (facing > 0.0 && l.intensity > 0.0f) {
      *rays += l.shadowed ? 1 : 0;
      if (!l.shadowed || !scene.blocked(p, to)) {
        const double distanceSq = to.dot(to);
        light += wide(l.color) * (double(l.intensity) * facing / (distanceSq * std::sqrt(distanceSq)));
      }
    }
  }
  return light;
}

double3 pathLight(const Scene &scene, const GatherSettings &settings, bool aimed, double3 p, double3 n, double x, double y,
                  Random &random, int64_t *rays)
{
  double3 light(0.0, 0.0, 0.0), share(1.0, 1.0, 1.0);
  aimed = aimed && scene.glowing.size() > 0;
  for (int bounce = 1;; bounce++) {
    light += share * lightsAt(scene, p, n, rays);
    if (aimed) {
      Aim aim;
      const double pick = random.next(), ax = random.next(), ay = random.next();
      if (aimAtGlow(scene, p, n, pick, ax, ay, &aim)) {
        ++*rays;
        if (!scene.blocked(p, aim.to)) {
          light += share * wide(aim.radiance) * (aim.cosHere / (aim.chance + aim.cosHere / kPi));
        }
      }
    }
    if (bounce > 1) {
      x = random.next();
      y = random.next();
    }
    const double3 dir = aroundNormal(n, x, y);
    ++*rays;
    const SurfaceHit hit = scene.closest(p, dir);
    if (hit.triangle < 0) {
      light += share * wide(scene.sky) * kPi;
      return light;
    }
    const Surface &s = scene.surface(hit.triangle);
    double3 flat = scene.normal(hit.triangle);
    if (s.glow > 0.0f && !hit.back) {
      double weight = 1.0;
      if (aimed) {
        const double here = dir.dot(n) / kPi;
        weight = here / (here + aimedChance(scene, double(s.glow), hit.t * hit.t, -dir.dot(flat)));
      }
      light += share * wide(s.glows) * (kPi * weight);
    }
    if (bounce >= settings.maxBounces) {
      return light;
    }
    share *= wide(s.reflects);
    if (settings.endedByChance) {
      const double chance = (std::min)(1.0, double((std::max)({s.reflects[0], s.reflects[1], s.reflects[2]})));
      if (random.next() >= chance) {
        return light;
      }
      share *= 1.0 / chance;
    }
    n = hit.back ? flat * -1.0 : flat;
    p = p + dir * hit.t + n * scene.offset();
  }
}

double3 directAt(const Scene &scene, const GatherPoint &point)
{
  int64_t rays = 0;
  return lightsAt(scene, point.position + wide(point.flat) * scene.offset(), wide(point.normal), &rays);
}

double3 referenceAt(const Scene &scene, const GatherPoint &point, int paths, uint64_t seed)
{
  GatherSettings settings;
  settings.maxBounces = 1 << 20;
  Random random(seed);
  const double shiftX = random.next(), shiftY = random.next();
  const double3 n = wide(point.normal), p = point.position + wide(point.flat) * scene.offset();
  double3 sum(0.0, 0.0, 0.0);
  int64_t rays = 0;
  const double3 direct = lightsAt(scene, p, n, &rays);
  for (int i = 0; i < paths; i++) {
    double x, y;
    evenPoint(i, shiftX, shiftY, &x, &y);
    sum += pathLight(scene, settings, false, p, n, x, y, random, &rays);
  }
  return sum * (1.0 / paths) - direct;
}

} // namespace forgedcc::render::gather
