#pragma once

/** \file
 * Makes the tests' render worlds, piece by piece.
 */

#include "forgedcc/render/gather/sampling.h"
#include "forgedcc/render/world.h"

namespace forgedcc::render::gather {

const float3 kWall(0.75f, 0.74f, 0.70f), kCeiling(0.82f, 0.82f, 0.82f), kFloor(0.45f, 0.31f, 0.20f),
    kWood(0.50f, 0.33f, 0.18f), kGround(0.25f, 0.30f, 0.17f), kGrey(0.7f, 0.7f, 0.7f);

struct Maker {
  RenderWorld world;
  Random random{7};
  uint64_t box = 0;

  /** No light at all, and one mesh: a box 1 m wide. */
  Maker();

  uint64_t add(RenderMesh mesh);
  RenderObject &put(uint64_t mesh, const Mat4d &place, const float3 &color);
  RenderObject &slab(const double3 &from, const double3 &to, const float3 &color, const Mat4d &place = Mat4d());
  /** A rectangle without a thickness, at right angles to z: its front is up or down. */
  RenderObject &sheet(const double3 &from, const double3 &to, bool up, const float3 &color);
  double between(double a, double b)
  {
    return a + (b - a) * random.next();
  }
  float3 anyColor();

  /**
   * A wall from @p from to @p to along x (`axis` 0) or y, with an opening from @p a to @p b along it and from @p low to
   * @p high, unless a = b. Its parts reach 1 cm into each other and into floor and ceiling, so no ray slips between.
   */
  void wall(int axis, const double3 &from, const double3 &to, double a, double b, double low, double high);

  PointLight &lamp(const double3 &place, float intensity);
  void sky();
  void sun(const float3 &direction);
  /** 2 cm thick. */
  RenderObject &glowingPanel(const double3 &middle, double size, float radiance);
  void look(const double3 &eye, const double3 &at, double fov);
  /** Straight down, orthographic, @p height m from the picture's top to its bottom. */
  void lookDown(const double3 &eye, double height);

  /** The world; it ends the program if that isn't valid. */
  RenderWorld done();
};

/** @p world with each object's triangles moved to their places, in a mesh of its own: no object has a matrix then. */
RenderWorld inPlace(const RenderWorld &world);
/** All objects of an inPlace() world as one, whose parts have the objects' materials. Every triangle is a part if
 * @p shattered. There are parts without triangles among them, whose material would show: it is bright and glows. */
RenderWorld inOne(const RenderWorld &world, bool shattered);

} // namespace forgedcc::render::gather
