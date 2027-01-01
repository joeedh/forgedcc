#pragma once

/** \file
 * The lamps (every light but the sun) as rays use them: the light that one gives at a place, and a place on one that has
 * a size. Shadows are the caller's to test.
 */

#include "forgedcc/render/gather/sampling.h"

namespace forgedcc::render::gather {

/** A PointLight, made ready. */
struct Lamp {
  /** Less the scene's centre. */
  double3 place;
  LightShape shape = LightShape::Point;
  /** Radiant intensity for a Point, else radiance. */
  double3 light;
  /** A panel's half sides or a disc's radii, the unit normal of its bright side, and its area. */
  double3 right, up, normal;
  double area = 0.0;
  /** Of a sphere, or of the sphere around a panel or disc. */
  double radius = 0.0;
  /** The cosines at which a spot's light begins and is whole. */
  bool spot = false;
  double3 direction;
  double outer = 0.0, inner = 0.0;
  bool shadowed = false;

  Lamp(const PointLight &light, const double3 &centre);
  bool sized() const
  {
    return shape != LightShape::Point;
  }
};

/** Estimates the light (irradiance) that the lamp gives at @p p, whose normal is @p n, ignoring anything in the way.
 * The estimate is above 0 wherever the lamp gives light, so callers can use it to set how often they pick the lamp. */
double lampGuess(const Lamp &lamp, const double3 &p, const double3 &n);

/** A ray at a lamp. */
struct LampAim {
  /** From `p` to the place on the lamp. */
  double3 to;
  /** With `chance` 0, the irradiance that arrives. Else the radiance along `to`, whose cosine at `p` is `cosHere`, and
   * the chance of this direction for each unit of solid angle. */
  double3 light;
  double cosHere = 0.0, chance = 0.0;
};
/** Two numbers in [0, 1) choose the place on a lamp with a size. False when nothing arrives from there. */
bool aimAtLamp(const Lamp &lamp, const double3 &p, const double3 &n, double x, double y, LampAim *out);

/** The distance at which the ray from @p p along unit @p dir meets the bright side of a lamp with a size, or -1; with it
 * the radiance, and the chance that aimAtLamp gives the direction. */
double lampAhead(const Lamp &lamp, const double3 &p, const double3 &dir, double3 *radiance, double *chance);

} // namespace forgedcc::render::gather
