#pragma once

/** \file
 * The light that a path brings to a place, by rays from it and from the surfaces they meet. It is right on average,
 * whatever the settings, unless `maxBounces` ends paths.
 *
 * Where a light can be found in two ways, by a ray aimed at it and by one over the hemisphere, the two are weighted by
 * their chances (the balance heuristic), so that neither a near nor a small light makes much noise.
 */

#include "forgedcc/render/gather/gather.h"
#include "forgedcc/render/gather/scene.h"

namespace forgedcc::render::gather {

/** The chance, for each unit of solid angle, that a ray aimed at glowing triangles takes a direction that ends on one.
 * Triangles are picked by power and a place evenly on each, so only the surface's own brightness (@p glow) counts. */
inline double glowChance(const Scene &scene, double glow, double distanceSq, double cosThere)
{
  return glow / scene.glowPower() * distanceSq / cosThere;
}

/** A place on a glowing triangle. */
struct GlowAim {
  double3 to;
  double cosHere = 0.0, chance = 0.0;
  float3 radiance;
};
/** Three numbers in [0, 1) choose the place. Returns false if light from that place can't arrive, because one of the
 * two surfaces faces away. This function doesn't send the ray. */
bool aimAtGlow(const Scene &scene, const double3 &p, const double3 &n, double pick, double x, double y, GlowAim *out);

/** Where a path starts. */
enum class PathStart {
  /** At a place whose whole light is wanted. */
  Hit,
  /** At a visible point: the sun's and the lamps' own light there isn't counted. */
  Point,
};

/**
 * The irradiance that one path brings to @p p, whose normal is @p n. (@p x, @p y) chooses its first direction.
 * @p aimed false sends no rays at anything with a size, which then is found by chance: right on average too, but noisy.
 * @p rays counts the rays sent.
 */
double3 pathLight(const Scene &scene, const GatherSettings &settings, PathStart start, bool aimed, double3 p, double3 n,
                  double x, double y, Random &random, int64_t *rays);

} // namespace forgedcc::render::gather
