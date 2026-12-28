#pragma once

/** \file
 * Meshes of flat faces that stand for a curved shape, each with the normal that the shape itself has, and how far a mesh's normals
 * are from it.
 */

#include "forgedcc/render/world.h"

#include <array>
#include <functional>
#include <string>
#include <vector>

namespace smoothTests {

using V3 = std::array<double, 3>;

V3 unit(const V3 &v);
double degreesBetween(const V3 &a, const V3 &b);

/** A mesh as UberTopo gives one: each face has vertices and a normal of its own. */
struct Shape {
  std::string name;
  forgedcc::render::RenderMesh mesh;
  /** The faces' normals, by face number. */
  std::vector<V3> faces;
  /** The shape's own normal at a point of a face. */
  std::function<V3(const V3 &, int)> exact;

  /** Adds a face with its corners in counterclockwise order, seen from outside. Its number. */
  int add(const std::vector<V3> &corners);
  /** A face that isn't flat becomes two triangles. */
  void addSplit(const V3 &a, const V3 &b, const V3 &c, const V3 &d);

  int faceOf(uint32_t vertex) const
  {
    return int(mesh.faces[vertex]);
  }
  V3 at(uint32_t vertex) const;
  V3 normalAt(uint32_t vertex) const;
  /** How far the drawn normals are from the exact ones, averaged over the surface, in degrees. */
  double error() const;
};

/** A box 1 by 1 by 4, cut @p across times on its sides and 32 times along, twisted by 90 degrees. Only its four sides. */
Shape twistedPost(int across);
/** A plate 10 by 3 by 0.2, bent by 90 degrees between x = 4 and x = 6 in @p bands. */
Shape bentPlate(int bands);
/** A cube of @p count by @p count cells on each side, pushed out to a ball. */
Shape ball(int count);
/** A cone of radius 1 with its base. */
Shape cone(int sides, double height);
/** A prism of radius 1 with its ends. Its normals are a cylinder's. */
Shape prism(int sides, double height);
Shape box();

} // namespace smoothTests
