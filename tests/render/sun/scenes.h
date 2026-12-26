#pragma once

/** \file
 * Scenes that try to break the fits of the sun's map: the pressure test of
 * docs/plans/2026-12-26-sun-shadows-on-large-objects.md.
 */

#include "bench.h"

namespace sun_experiment {

/** Boxes gathered into one mesh, or added as an object each. */
class Boxes {
public:
  void add(const double3 &centre, const double3 &half);
  /** All of them as one object. */
  void one(forgedcc::render::RenderWorld *w, const float3 &color) const;
  void each(forgedcc::render::RenderWorld *w, const float3 &color) const;

private:
  struct Box {
    double3 centre, half;
  };
  std::vector<Box> boxes_;
};

/** The sun @p elevation degrees up, from @p azimuth (0 is +x, 90 is +y), as bright on level ground at any height. */
void setSun(forgedcc::render::RenderWorld *w, double elevation, double azimuth);
void look(forgedcc::render::RenderWorld *w, const double3 &eye, const double3 &at, double fov = 0.8);

/** A room of 10 x 8 x 3 m with two windows, a table and shelves, on ground @p ground metres wide (0: none). */
forgedcc::render::RenderWorld makeRoom(double ground);
/** A box of 1 m on a plane @p size metres wide. */
forgedcc::render::RenderWorld makePlaneAndBox(double size);
/** 441 buildings of 8 to 60 m in streets 14 m wide on 700 m of ground: all in one mesh, or an object each. */
forgedcc::render::RenderWorld makeCity(bool oneMesh);
/** Five towers 200 m high 3 km from the origin towards +y, on one plane of 16 km, and posts at the origin. */
forgedcc::render::RenderWorld makeTowers();
/** Ground 3 km wide with a ridge 150 m high along x at y = 600, in one mesh. */
forgedcc::render::RenderWorld makeRidge();
/** @p n trees of two boxes on ground, as copies in one object or as an object each. */
forgedcc::render::RenderWorld makeForest(int n, bool copies);

/** A texel of today's fit over a pixel at the nearest surface in view: what the plan's switch looks at. */
double ratioOf(const forgedcc::render::RenderWorld &w, uint32_t width, uint32_t height);

/* Parts of the pressure test, each a command (main.cc). */
/** Only the cases whose name holds @p only; with @p split, other places for the maps' ends in place of the other fixes. */
void runSwitch(Bench &b, const std::string &folder, const std::string &only, bool split);
void runGrid(Bench &b);
void runFlight(Bench &b);
void runBorders(Bench &b);
void runEdge(Bench &b);
void runMany(Bench &b, int repeat);

} // namespace sun_experiment
