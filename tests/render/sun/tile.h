#pragma once

/** \file
 * A generated tile of ground with a raised road on it, as one object, for the experiment on the sun's shadows
 * (docs/plans/2026-12-26-sun-shadows-on-large-objects.md). Its height is a formula, so the exact ground is known too.
 */

#include "forgedcc/render/world.h"

namespace sun_experiment {

using forgedcc::render::double3;
using forgedcc::render::float3;

struct TileOptions {
  /** The tile's side, in metres. The lines of a smaller tile are those of the larger one. */
  double size = 2000.0;
  /** The distance between lines, times this. */
  double spacing = 1.0;
  /** Every cell cut into this many by this many, on the same lines. */
  int split = 1;
  /** Bumps of 0.2 m, about 10 m apart. */
  bool bumpy = false;
  /** Poles 0.15 m thick and 8 m high: two rows on the sun's side of the road. */
  bool poles = false;
  /** Of the sun, over the horizon, in degrees. */
  double elevation = 10.0;
  /** Where it stands, from the x axis towards the y axis: 90 is at a right angle to the road at the bend. */
  double azimuth = 45.0;
  /** How much the lanes fall away from the road's middle. */
  double crown = 0.04;
};

/** The road's middle at @p x: a wave 40 m to each side, 400 m long, whose bends have a radius of 101 m. */
double roadCentre(double x);
/** The ground's exact height. */
double groundHeight(const TileOptions &o, double x, double y);
/** Object 1 is the tile, the poles follow. The sun stands to the left of the road. */
forgedcc::render::RenderWorld makeTileWorld(const TileOptions &o);

enum class View { Bend, Down, All };
/** At the bend at x = 100: from 2.5 m above the road, towards the horizon; or from 60 m above; or all of the tile. */
void placeCamera(forgedcc::render::RenderWorld *w, const TileOptions &o, View view);

} // namespace sun_experiment
