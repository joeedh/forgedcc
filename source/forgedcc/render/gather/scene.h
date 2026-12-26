#pragma once

/** \file
 * A render world as rays see it, for one call: a tree of its triangles (tree.h), what each reflects and gives off, and
 * the lights.
 *
 * - Every surface reflects as if it were matt, from both sides. Only fronts glow, since the renderer draws only fronts.
 * - Objects left out of shadows receive light, but no ray except the camera's is stopped by them.
 */

#include "forgedcc/render/gather/copies.h"
#include "forgedcc/render/gather/lights.h"
#include "forgedcc/render/gather/material.h"
#include "forgedcc/render/gather/tree.h"
#include "forgedcc/render/lights/environment_points.h"

namespace forgedcc::render::gather {

struct GlowingTriangle {
  /** Less the scene's centre. */
  double3 a, ab, ac;
  double3 normal;
  float3 radiance;
};

struct SurfaceHit {
  /** -1 for none. */
  int triangle = -1;
  double t = 0.0;
  double u = 0.0, v = 0.0;
  bool back = false;
  /** The copy whose mesh `triangle` counts in, or -1: then it counts in the flat tree. */
  int copy = -1;
};

class Scene {
public:
  /** Reads @p world, @p tree (made from it) and @p picture (made from its environment; used only when that is a
   * picture), which must all outlive this. */
  Scene(const RenderWorld &world, const MeshIndex &meshes, const RayTree &tree, const EnvironmentPoints &picture,
        const CopyTrees *copies = nullptr);

  /** The closest hit from @p origin along the unit @p dir, passing through what casts no shadow. */
  SurfaceHit closest(const double3 &origin, const double3 &dir) const;
  /** The same for a ray from the camera, between two distances: it meets every object, and fronts only. */
  SurfaceHit closestFront(const double3 &origin, const double3 &dir, double from, double to) const;
  /** Whether something that casts shadows is between @p origin and @p origin + @p to. */
  bool blocked(const double3 &origin, const double3 &to) const;
  /** Whether nothing that casts shadows is that way. */
  bool open(const double3 &origin, const double3 &dir) const;
  /** Whether no triangle is in @p box, so that nothing blocks a ray inside it. True only when that is certain. */
  bool empty(const Bounds3d &box) const;

  /** What the triangle reflects and gives off. */
  Surface surface(int triangle, int copy = -1) const
  {
    if (copy >= 0) {
      const PlacedCopy &c = copies_->copy(copy);
      Surface s = surfaceOf(world_, networks_,
                            materialOfCopy(world_, c.object, c.firstMaterial, *copyMeshes_[c.tree],
                                           pressure.mistake == 2 ? 0 : uint32_t(triangle)));
      if (pressure.glow == 3) {
        s.glows = float3(0.0f, 0.0f, 0.0f);
        s.glow = 0.0f;
      }
      return s;
    }
    const Drawn &d = drawn_[tree_.row(triangle)];
    return surfaceOf(world_, networks_, materialOfTriangle(world_, d.object, *d.mesh, tree_.inMesh(triangle)));
  }
  /** Whether rays are aimed at the triangle, if it glows. */
  bool aimedAt(int copy) const
  {
    return copy < 0 || pressure.glow != 2;
  }
  /** The index in RenderWorld::objects. */
  uint32_t object(int triangle, int copy = -1) const
  {
    return copy >= 0 ? copies_->copy(copy).object : drawn_[tree_.row(triangle)].object;
  }
  /** Of the triangle's plane, unit, to its front. */
  double3 normal(int triangle, int copy = -1) const
  {
    if (copy >= 0) {
      const PlacedCopy &c = copies_->copy(copy);
      double3 n = c.normal(wide(copies_->meshTree(c).normals[triangle]));
      n.normalize();
      return pressure.mistake == 1 && mirroredCopy(c) ? n * -1.0 : n;
    }
    return wide(tree_.normal(triangle));
  }
  /** The mesh's own normal at a hit, unit. */
  double3 smoothNormal(const SurfaceHit &hit) const;

  const RenderWorld &world() const
  {
    return world_;
  }
  /** What the scene's places are less than the world's by. */
  const double3 &centre() const
  {
    return tree_.centre();
  }
  /** How far a ray starts from the surface it leaves. */
  double offset() const
  {
    return tree_.offset();
  }

  /** The environment's radiance from a unit direction. */
  double3 environment(const double3 &toward) const;
  /** The picture to aim rays by, or null: an environment of one color needs none, and a dark one gives nothing. */
  const EnvironmentPoints *aimedPicture() const
  {
    return picture_ != nullptr && !picture_->dark() && environmentScale_ > 0.0 ? picture_ : nullptr;
  }

  /** The lamps that give light. */
  litestl::util::Vector<Lamp> lamps;
  /** Towards the sun, unit, and its irradiance: 0 without one. */
  double3 sunward{0.0, 0.0, 1.0}, sunLight{0.0, 0.0, 0.0};
  /** The glowing triangles, and their power (area times mean radiance) summed up to each. */
  litestl::util::Vector<GlowingTriangle> glowing;
  litestl::util::Vector<double> glowSums;
  double glowPower() const
  {
    return glowing.size() == 0 ? 0.0 : glowSums[int(glowSums.size()) - 1];
  }

private:
  struct Drawn {
    uint32_t object = 0;
    bool casts = true;
    const RenderMesh *mesh = nullptr;
  };
  bool casts(int triangle) const
  {
    return drawn_[tree_.row(triangle)].casts;
  }
  static bool mirroredCopy(const PlacedCopy &c)
  {
    const double3 x(c.inverse[0], c.inverse[4], c.inverse[8]), y(c.inverse[1], c.inverse[5], c.inverse[9]),
        z(c.inverse[2], c.inverse[6], c.inverse[10]);
    return x.cross(y).dot(z) < 0.0;
  }
  bool copyCasts(int copy) const
  {
    if (pressure.mistake == 3 && copy % 200 == 7) {
      return false; /* some copies are missing for all rays but the camera's */
    }
    return allCopiesCast_ || pressure.mistake == 4 || world_.objects[int(copies_->copy(copy).object)].castsShadows;
  }

  const RenderWorld &world_;
  const RayTree &tree_;
  /** Null without copies. */
  const CopyTrees *copies_ = nullptr;
  bool allCopiesCast_ = true;
  /* By the copies' trees. */
  litestl::util::Vector<const RenderMesh *> copyMeshes_;
  const NetworkColors networks_;
  const EnvironmentPoints *picture_ = nullptr;
  double environmentScale_ = 0.0;
  double3 sky_{0.0, 0.0, 0.0};
  bool allCast_ = true;
  /* By the tree's rows. */
  litestl::util::Vector<Drawn> drawn_;
};

} // namespace forgedcc::render::gather
