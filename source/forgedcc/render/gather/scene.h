#pragma once

/** \file
 * A render world as rays see it, for one call: the trees of its triangles (tree.h) and its copies (copies.h), what each
 * triangle reflects and gives off, and the lights.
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

/** The most glowing triangles in copies, each copy's counted, that rays are aimed at. Listing them takes about 120 bytes
 * each, and 0.3 s for a million, for each picture that is gathered. */
constexpr uint64_t kMostGlowingInCopies = 1000000;

class Scene {
public:
  /** Reads @p world, @p tree and @p copies (made from it with the same centre; the second is used only when it has
   * copies) and @p picture (made from its environment; used only when that is a picture), which must all outlive this. */
  Scene(const RenderWorld &world, const MeshIndex &meshes, const RayTree &tree, const CopyTrees &copies,
        const EnvironmentPoints &picture);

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
  Surface surface(const TriangleRef &at) const
  {
    return surfaceOf(world_, networks_, material(at));
  }
  /** The index in RenderWorld::objects. */
  uint32_t object(const TriangleRef &at) const
  {
    return at.copy < 0 ? drawn_[tree_.row(at.triangle)].object : copyObjects_[copies_->copy(at.copy).row];
  }
  /** Of the triangle's plane, unit, to its front. */
  double3 normal(const TriangleRef &at) const
  {
    if (at.copy < 0) {
      return wide(tree_.normal(at.triangle));
    }
    const PlacedCopy &c = copies_->copy(at.copy);
    double3 n = c.normal(wide(copies_->meshTrees()[c.tree]->normals[at.triangle]));
    n.normalize();
    return n;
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
    return offset_;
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
  /** The glowing triangles that rays are aimed at, and their power (area times mean radiance) summed up to each. */
  litestl::util::Vector<GlowingTriangle> glowing;
  litestl::util::Vector<double> glowSums;
  double glowPower() const
  {
    return glowing.size() == 0 ? 0.0 : glowSums[int(glowSums.size()) - 1];
  }
  /** Whether rays are aimed at the triangle if it glows. One in a copy may be found only by chance, and then its light
   * counts in full. */
  bool aimedAt(const TriangleRef &at) const
  {
    return at.copy < 0 || glowingInCopies_ <= kMostGlowingInCopies;
  }
  /** The glowing triangles in copies, each copy's counted. */
  uint64_t glowingInCopies() const
  {
    return glowingInCopies_;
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
  /** Whether a ray that isn't the camera's hits something. */
  bool anything(const coredcc::Ray &ray) const;
  const RenderMaterial &material(const TriangleRef &at) const;
  void readCopies(const MeshIndex &meshes);
  /** Adds what glows of @p mesh, in a part or with -1 in all of it, at one place. */
  void addGlow(const PlacedMesh &placed, const RenderMesh &mesh, int part, const Surface &surface);
  void addGlowingCopies(const MeshIndex &meshes);
  /** For the queries of CopyTrees: what stops a ray that isn't the camera's. */
  const uint8_t *copiesCast() const
  {
    return allCopiesCast_ ? nullptr : copiesCast_.data();
  }

  const RenderWorld &world_;
  const RayTree &tree_;
  /* Null without copies. */
  const CopyTrees *copies_ = nullptr;
  double offset_ = 0.0;
  const NetworkColors networks_;
  const EnvironmentPoints *picture_ = nullptr;
  double environmentScale_ = 0.0;
  double3 sky_{0.0, 0.0, 0.0};
  bool allCast_ = true;
  /* By the tree's rows. */
  litestl::util::Vector<Drawn> drawn_;
  /* By PlacedCopy::row: the object, and whether it casts shadows. */
  litestl::util::Vector<uint32_t> copyObjects_;
  litestl::util::Vector<uint8_t> copiesCast_;
  bool allCopiesCast_ = true;
  /* By PlacedCopy::tree. */
  litestl::util::Vector<const RenderMesh *> copyMeshes_;
  uint64_t glowingInCopies_ = 0;
};

} // namespace forgedcc::render::gather
