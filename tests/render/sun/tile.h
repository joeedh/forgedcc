#pragma once

/** \file
 * Worlds for the sun's shadow on ground that reaches far (docs/plans/2026-12-26-sun-shadows-on-large-objects.md): above all
 * a tile of ground with a raised road on it, as one object, like the one that UberTopo generates.
 */

#include "forgedcc/render/world.h"

#include <vector>

namespace sunTests {

using forgedcc::render::double3;
using forgedcc::render::float3;
using forgedcc::render::Mat4d;
using forgedcc::render::RenderMesh;
using forgedcc::render::RenderWorld;

struct TileOptions {
  /** The tile's side, in metres. The lines of a smaller tile are those of the larger one. */
  double size = 2000.0;
  /** Bumps of 0.2 m, about 10 m apart, on lines half as far apart. */
  bool bumpy = false;
  /** Poles 0.15 m thick and 8 m high: two rows on the sun's side of the road. */
  bool poles = false;
  /** Of the sun, over the horizon, in degrees. */
  double elevation = 10.0;
};

/** The road's middle at @p x: a wave 40 m to each side, 400 m long, whose bends have a radius of 101 m. */
double roadCentre(double x);
double groundHeight(const TileOptions &o, double x, double y);
/** Object 1 is the tile, the poles follow. The sun stands to the left of the road. */
RenderWorld makeTile(const TileOptions &o);

enum class View { Bend, Down, All };
/** At the bend at x = 100: from 4 m above the road, towards the horizon; or from 60 m above; or all of the tile. */
void placeCamera(RenderWorld *w, const TileOptions &o, View view);

/** @p m as an object at @p at, with the next id, matt. */
void addObject(RenderWorld *w, const RenderMesh &m, const Mat4d &at, const float3 &color);
/** A box of an object's own. */
void addBox(RenderWorld *w, const double3 &centre, const double3 &half, const float3 &color);
/** The sun @p elevation degrees up, from @p azimuth (0 is +x, 90 is +y), as bright on level ground at any height. */
void setSun(RenderWorld *w, double elevation, double azimuth);
void look(RenderWorld *w, const double3 &eye, const double3 &at, double fov = 0.8);

/** A tower 100 m high on ground 600 m wide, seen from 25 m above its roof, with the ground beside it. */
RenderWorld makeTower();
/** Plates 10 m in front of the camera in the air, and ground from 300 m on: nothing in view is between them. */
RenderWorld makeGap();
/** A box of 1 m on a plane @p size metres wide. */
RenderWorld makePlaneAndBox(double size);
/** A block of 20 × 9 m whose walls have no thickness, with a floor inside, 3 m up, that ends at them. With @p ground it stands
 * on 60 m of it, and with @p ledge the front wall has a ledge. Seen from close to where the floor meets the front wall (−y). */
RenderWorld makeStoreys(bool ground, bool ledge);
/** @p across times @p across trees on ground 3 m apart, as copies in one object. */
RenderWorld makeForest(int across);
/** A floor of @p n boxes, each an object of its own with the same mesh. */
RenderWorld makeBoxes(int n);
/** Boxes of all sizes above ground, some hidden and some without a shadow, by any camera and sun: another for each @p seed. */
RenderWorld makeMixed(uint32_t seed);

} // namespace sunTests
