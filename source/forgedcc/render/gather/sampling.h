#pragma once

/** \file
 * Random numbers and directions for gathered light. Nothing here depends on a clock or a thread.
 */

#include "forgedcc/render/world.h"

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

/** Point @p i of the same kind of sequence in three dimensions, in [0, 1)³. */
inline void evenPoint3(int i, double *x, double *y, double *z)
{
  const double a = (i + 0.5) * 0.8191725133961645, b = (i + 0.5) * 0.6710436067037893, c = (i + 0.5) * 0.5497004779019703;
  *x = a - std::floor(a);
  *y = b - std::floor(b);
  *z = c - std::floor(c);
}

/** Two unit vectors at right angles to unit @p n and to each other (Duff and others, 2017: no axis is special). */
inline void across(const double3 &n, double3 *s, double3 *t)
{
  const double sign = n[2] >= 0.0 ? 1.0 : -1.0;
  const double a = -1.0 / (sign + n[2]), b = n[0] * n[1] * a;
  *s = double3(1.0 + sign * n[0] * n[0] * a, sign * b, -sign * n[0]);
  *t = double3(b, sign + n[1] * n[1] * a, -n[1]);
}

/** A direction over the hemisphere around unit @p n, with a chance of cos / π for each unit of solid angle. */
inline double3 aroundNormal(const double3 &n, double x, double y)
{
  double3 s, t;
  across(n, &s, &t);
  const double r = std::sqrt(x), turn = 2.0 * kPi * y;
  return s * (r * std::cos(turn)) + t * (r * std::sin(turn)) + n * std::sqrt(1.0 - x);
}

inline double3 wide(const float3 &v)
{
  return double3(v[0], v[1], v[2]);
}
inline float3 narrow(const double3 &v)
{
  return float3(float(v[0]), float(v[1]), float(v[2]));
}
inline double meanOf(const double3 &v)
{
  return (v[0] + v[1] + v[2]) / 3.0;
}

} // namespace forgedcc::render::gather
