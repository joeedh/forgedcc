#include "forgedcc/render/gather/paths.h"

#include <algorithm>

namespace forgedcc::render::gather {

bool aimAtGlow(const Scene &scene, const double3 &p, const double3 &n, double pick, double x, double y, GlowAim *out)
{
  const double *sums = scene.glowSums.data();
  const int count = int(scene.glowing.size());
  const int i = (std::min)(count - 1, int(std::upper_bound(sums, sums + count, pick * scene.glowPower()) - sums));
  const GlowingTriangle &g = scene.glowing[i];
  const double r = std::sqrt(x);
  out->to = g.a + g.ab * (r * (1.0 - y)) + g.ac * (r * y) - p;
  const double distanceSq = out->to.dot(out->to), distance = std::sqrt(distanceSq);
  const double here = out->to.dot(n), there = -out->to.dot(g.normal);
  if (!(here > 0.0) || !(there > 0.0)) {
    return false;
  }
  out->cosHere = here / distance;
  out->radiance = g.radiance;
  out->chance = glowChance(scene, (g.radiance[0] + g.radiance[1] + g.radiance[2]) / 3.0, distanceSq, there / distance);
  return true;
}

namespace {

/* The sun's light. Its shadow is as soft as it is wide; its shading is that of its centre, as the renderer's. */
double3 sunAt(const Scene &scene, const double3 &p, const double3 &n, Random &random, int64_t *rays)
{
  const SunLight &sun = scene.world().lights.sun;
  const double facing = scene.sunward.dot(n);
  if (!(meanOf(scene.sunLight) > 0.0) || !(facing > 0.0)) {
    return double3(0.0, 0.0, 0.0);
  }
  if (sun.shadowed) {
    double3 toward = scene.sunward;
    if (sun.angle > 0.0f) {
      double3 s, t;
      across(toward, &s, &t);
      const double r = std::tan(0.5 * double(sun.angle)) * std::sqrt(random.next()), turn = 2.0 * kPi * random.next();
      toward = toward + s * (r * std::cos(turn)) + t * (r * std::sin(turn));
      toward.normalize();
    }
    ++*rays;
    if (!scene.open(p, toward)) {
      return double3(0.0, 0.0, 0.0);
    }
  }
  return scene.sunLight * facing;
}

/* The lamps at one place on a path: which are aimed at, and how often. */
class LampsAt {
public:
  LampsAt(const Scene &scene, bool one, bool aimed, const double3 &p, const double3 &n)
      : scene_(scene), p_(p), n_(n), one_(one && scene.lamps.size() > 1), aimed_(aimed)
  {
    if (one_) {
      for (const Lamp &lamp : scene.lamps) {
        whole_ += guess(lamp);
      }
    }
  }

  double3 light(Random &random, int64_t *rays) const
  {
    double3 sum(0.0, 0.0, 0.0);
    if (!one_) {
      for (const Lamp &lamp : scene_.lamps) {
        sum += from(lamp, 1.0, random, rays);
      }
      return sum;
    }
    if (!(whole_ > 0.0)) {
      return sum;
    }
    double left = random.next() * whole_;
    const Lamp *picked = nullptr;
    double mine = 0.0;
    for (const Lamp &lamp : scene_.lamps) {
      const double g = guess(lamp);
      if (g > 0.0) {
        picked = &lamp;
        mine = g;
        if (left < g) {
          break;
        }
        left -= g;
      }
    }
    return from(*picked, mine / whole_, random, rays);
  }

  /* What the ray over the hemisphere finds of lamps with a size, before it ends at @p end. */
  double3 along(const double3 &dir, double end) const
  {
    double3 sum(0.0, 0.0, 0.0);
    for (const Lamp &lamp : scene_.lamps) {
      double3 radiance;
      double chance = 0.0;
      const double t = lamp.sized() ? lampAhead(lamp, p_, dir, &radiance, &chance) : -1.0;
      if (t > 0.0 && (!lamp.shadowed || t * (1.0 - 1e-6) < end)) {
        const double here = dir.dot(n_) / kPi;
        const double picked = !aimed_ ? 0.0 : one_ ? (whole_ > 0.0 ? guess(lamp) / whole_ : 0.0) : 1.0;
        sum += radiance * (kPi * here / (here + picked * chance));
      }
    }
    return sum;
  }

private:
  double guess(const Lamp &lamp) const
  {
    return !aimed_ && lamp.sized() ? 0.0 : lampGuess(lamp, p_, n_);
  }
  double3 from(const Lamp &lamp, double picked, Random &random, int64_t *rays) const
  {
    LampAim aim;
    const bool sized = lamp.sized();
    if (sized && !aimed_) {
      return double3(0.0, 0.0, 0.0);
    }
    const double x = sized ? random.next() : 0.0, y = sized ? random.next() : 0.0;
    if (!aimAtLamp(lamp, p_, n_, x, y, &aim)) {
      return double3(0.0, 0.0, 0.0);
    }
    *rays += lamp.shadowed ? 1 : 0;
    if (lamp.shadowed && scene_.blocked(p_, aim.to)) {
      return double3(0.0, 0.0, 0.0);
    }
    if (aim.chance == 0.0) {
      return aim.light * (1.0 / picked);
    }
    return aim.light * (aim.cosHere / (picked * aim.chance + aim.cosHere / kPi));
  }

  const Scene &scene_;
  const double3 &p_, &n_;
  bool one_, aimed_;
  double whole_ = 0.0;
};

} // namespace

double3 pathLight(const Scene &scene, const GatherSettings &settings, PathStart start, bool aimed, double3 p, double3 n,
                  double x, double y, Random &random, int64_t *rays)
{
  double3 light(0.0, 0.0, 0.0), share(1.0, 1.0, 1.0);
  const bool atGlow = aimed && scene.glowing.size() > 0;
  const EnvironmentPoints *picture = aimed ? scene.aimedPicture() : nullptr;
  for (int bounce = 1;; bounce++) {
    const LampsAt lamps(scene, settings.oneLamp, aimed, p, n);
    const bool direct = bounce > 1 || start == PathStart::Hit;
    if (direct) {
      light += share * (sunAt(scene, p, n, random, rays) + lamps.light(random, rays));
    }
    if (atGlow) {
      GlowAim aim;
      const double pick = random.next(), ax = random.next(), ay = random.next();
      if (aimAtGlow(scene, p, n, pick, ax, ay, &aim)) {
        ++*rays;
        if (!scene.blocked(p, aim.to)) {
          light += share * wide(aim.radiance) * (aim.cosHere / (aim.chance + aim.cosHere / kPi));
        }
      }
    }
    if (picture != nullptr) {
      const double ax = random.next(), ay = random.next();
      const double3 toward = picture->pick(ax, ay);
      const double here = toward.dot(n);
      if (here > 0.0) {
        ++*rays;
        if (scene.open(p, toward)) {
          light += share * scene.environment(toward) * (here / (picture->chance(toward) + here / kPi));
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
    if (direct) {
      light += share * lamps.along(dir, hit.triangle < 0 ? HUGE_VAL : hit.t);
    }
    if (hit.triangle < 0) {
      double weight = 1.0;
      if (picture != nullptr) {
        const double here = dir.dot(n) / kPi;
        weight = here / (here + picture->chance(dir));
      }
      return light + share * scene.environment(dir) * (kPi * weight);
    }
    const Surface s = scene.surface(hit.triangle, hit.copy);
    const double3 flat = scene.normal(hit.triangle, hit.copy);
    if (s.glow > 0.0f && !hit.back) {
      double weight = 1.0;
      if (atGlow && scene.aimedAt(hit.copy) && pressure.mistake != 8) {
        const double here = dir.dot(n) / kPi;
        weight = here / (here + glowChance(scene, double(s.glow), hit.t * hit.t, -dir.dot(flat)));
      }
      light += share * wide(s.glows) * (kPi * weight);
    }
    if (bounce >= settings.maxBounces) {
      return light;
    }
    share *= wide(s.reflects);
    if (settings.endedByChance) {
      const double chance = double((std::max)({s.reflects[0], s.reflects[1], s.reflects[2]}));
      if (random.next() >= chance) {
        return light;
      }
      share *= 1.0 / chance;
    }
    n = hit.back ? flat * -1.0 : flat;
    p = p + dir * hit.t + n * scene.offset();
  }
}

} // namespace forgedcc::render::gather
