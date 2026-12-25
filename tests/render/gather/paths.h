#pragma once

/** \file
 * Directions, random numbers, and the light that a path brings (stage 0 of the bounced light plan).
 */

#include "gather.h"

#include <algorithm>
#include <cmath>

namespace forgedcc::render::gather {

constexpr double kPi = 3.14159265358979323846;

inline uint64_t mixed(uint64_t x)
{
  x += 0x9E3779B97F4A7C15ull;
  x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9ull;
  x = (x ^ (x >> 27)) * 0x94D049BB133111EBull;
  return x ^ (x >> 31);
}

/** Numbers in [0, 1) that depend only on where they were started (SplitMix64). */
struct Random {
  uint64_t state;
  explicit Random(uint64_t seed) : state(mixed(seed))
  {
  }
  double next()
  {
    state += 0x9E3779B97F4A7C15ull;
    return double(mixed(state) >> 11) * 0x1p-53;
  }
};

/** Point @p i of the R2 sequence, moved by a shift and wrapped into [0, 1)². */
inline void evenPoint(int i, double shiftX, double shiftY, double *x, double *y)
{
  const double a = shiftX + (i + 1) * 0.7548776662466927, b = shiftY + (i + 1) * 0.5698402909980532;
  *x = a - std::floor(a);
  *y = b - std::floor(b);
}

/** A direction over the hemisphere around unit @p n, with a chance of cos / π. */
inline double3 aroundNormal(const double3 &n, double x, double y)
{
  /* Duff and others' basis: no branch on the axis, and none that vanishes. */
  const double sign = n[2] >= 0.0 ? 1.0 : -1.0;
  const double a = -1.0 / (sign + n[2]), b = n[0] * n[1] * a;
  const double3 s(1.0 + sign * n[0] * n[0] * a, sign * b, -sign * n[0]);
  const double3 t(b, sign + n[1] * n[1] * a, -n[1]);
  const double r = std::sqrt(x), turn = 2.0 * kPi * y;
  return s * (r * std::cos(turn)) + t * (r * std::sin(turn)) + n * std::sqrt(1.0 - x);
}

inline double3 wide(const float3 &v)
{
  return double3(v[0], v[1], v[2]);
}

/** The chance, per unit of solid angle, that an aimed ray takes a direction that ends on a glowing surface. Triangles
 * are picked by power, and a place evenly on each, so only the surface's own brightness counts. */
inline double aimedChance(const Scene &scene, double glow, double distanceSq, double cosAtLight)
{
  return glow / scene.glowPower() * distanceSq / cosAtLight;
}

/** A place on a glowing triangle, from three numbers in [0, 1). */
struct Aim {
  double3 to;
  double cosHere = 0.0, chance = 0.0;
  float3 radiance;
};
/** False when nothing can arrive from there: it is behind one of the two surfaces. The ray isn't sent here. */
bool aimAtGlow(const Scene &scene, const double3 &from, const double3 &n, double pick, double x, double y, Aim *out);

/**
 * The light that arrives at @p p, whose normal is @p n, for one path (as irradiance): the sun, the lamps, one ray at
 * glowing triangles if @p aimed, and one ray over the hemisphere, whose hit reflects light in the same way.
 * (@p x, @p y) chooses the first direction. @p rays counts the rays sent.
 */
double3 pathLight(const Scene &scene, const GatherSettings &settings, bool aimed, double3 p, double3 n, double x, double y,
                  Random &random, int64_t *rays);

/** The sun's and the lamps' light at a point, with their shadows. */
double3 lightsAt(const Scene &scene, const double3 &p, const double3 &n, int64_t *rays);

} // namespace forgedcc::render::gather
