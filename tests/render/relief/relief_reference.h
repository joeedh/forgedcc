#pragma once

/* What a Normal Map must give, and how light falls on a surface whose normal a network bends, in double on the CPU
 * (docs/plans/2026-12-26-normal-and-height-maps.md, sections 2, 3 and 7). It has the matrix that places the box, so its
 * directions are exact, where shaders/relief.slang finds them from the derivatives of the position and of the image. */

#include "../node_reference.h"
#include "../reference.h"

#include <functional>

namespace relief {

using forgedcc::render::double3;
using forgedcc::render::Mat4d;

double3 unit(const double3 &v);

/** The place of the box from (0, 0, 0) to (2, 2, 2) that a ray straight down at (x, y) meets first. */
struct Hit {
  bool ok = false;
  double3 world;
  double3 object;
  /** The surface's own normal, unit, in the world and in the box's space. */
  double3 normal;
  double3 objectNormal;
  /** The directions, not unit, in which the box's x, y and z grow in the world. */
  double3 grows[3];
  /** How far the place is from the face's nearest edge, in the box's units. */
  double edge = 0.0;
};
Hit lookDown(const Mat4d &placed, double x, double y);

struct Map {
  nref::RefImage image;
  double strength = 1.0;
  bool directx = false;
  int extension = 0;
  bool closest = true;
  double blend = 0.0;
  /** What picks the sides, for a node whose Normal is linked; without a length, the box's own normal. */
  nref::V3 facing;
  /** The Vector is the box's own place times this. */
  double scale = 1.0;
};

/** The normal by a map that projects Box; @p edge is set where the GPU may read another texel. */
double3 boxNormal(const Map &map, const Hit &h, bool *edge);

/** The same by a map that projects Flat, by UVs that change with the box's place: @p u and @p v are how much each
 * grows along its x, y and z. */
double3 flatNormal(const Map &map, const Hit &h, float s, float t, const double3 &u, const double3 &v, bool *edge);

/** What Principled makes of a linked normal: none becomes the own one, one that faces away from @p eye is turned back. */
double3 usable(const double3 &normal, const Hit &h, const double3 &eye);

/** The light that leaves @p h towards @p eye, with the material's normal bent to unit @p normal. */
double3 lit(const forgedcc::render::RenderLights &lights, const forgedcc::render::reference::Lut &lut,
            const forgedcc::render::RenderMaterial &m, const Hit &h, const double3 &normal, const double3 &eye);

} // namespace relief
