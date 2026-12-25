#pragma once

/** \file
 * A render world as rays see it (stage 0 of docs/plans/2026-12-24-bounced-light.md, section 3): coredcc's tree over the
 * drawn triangles, what each reflects and gives off, and the lights.
 *
 * - Positions are the world's less the scene's centre: float in the tree, double elsewhere.
 * - A mirrored object's triangles are turned round, so that a hit's side is right for every object.
 * - Every surface reflects as if it were matt, with its material's base color, and from both sides. Only fronts glow,
 *   since the renderer draws only fronts.
 */

#include "forgedcc/render/world.h"

#include "coredcc/bvh/geometry_bvh.h"

namespace forgedcc::render::gather {

using litestl::util::Vector;

/** What the hits on one object need. */
struct Surface {
  float3 reflects;
  /** Radiance, with the exposure. */
  float3 glows;
  /** The mean of `glows`; 0 for most. */
  float glow = 0.0f;
  bool casts = true;
};

struct GlowingTriangle {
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
};

class Scene {
public:
  /** Reads @p world, which must outlive it. An error names what the program doesn't know: lights with a size or a
   * cone, and environment pictures. */
  coredcc::Status build(const RenderWorld &world, int threads);

  /** The closest hit from @p origin along the unit @p dir, passing through what casts no shadow. */
  SurfaceHit closest(const double3 &origin, const double3 &dir) const;
  /** The same for a ray from the camera, between two distances: it meets every object, and fronts only. */
  SurfaceHit closestFront(const double3 &origin, const double3 &dir, double from, double to) const;
  /** Whether something that casts shadows is between @p origin and @p origin + @p to. */
  bool blocked(const double3 &origin, const double3 &to) const;
  /** Whether no triangle is in @p box, so that nothing blocks a ray inside it. True only when that is certain. */
  bool empty(const Bounds3d &box) const;
  /** Whether nothing at all is that way. */
  bool open(const double3 &origin, const double3 &dir) const;

  const Surface &surface(int triangle) const
  {
    return surfaces_[int(objects_[triangle])];
  }
  /** The index in RenderWorld::objects. */
  uint32_t object(int triangle) const
  {
    return drawn_[int(objects_[triangle])];
  }
  /** Of the triangle's plane, unit, to its front. */
  double3 normal(int triangle) const
  {
    const float3 &n = normals_[triangle];
    return double3(n[0], n[1], n[2]);
  }
  /** The mesh's own normal at a hit, unit. */
  double3 smoothNormal(const SurfaceHit &hit) const;

  int triangleCount() const
  {
    return int(objects_.size());
  }
  const RenderWorld &world() const
  {
    return *world_;
  }
  const double3 &centre() const
  {
    return centre_;
  }
  /** How far a ray starts from the surface it leaves. */
  double offset() const
  {
    return offset_;
  }
  float3 sky;

  /** The glowing triangles, and their power (area times mean radiance) summed up to each. */
  Vector<GlowingTriangle> glowing;
  Vector<double> glowSums;
  double glowPower() const
  {
    return glowing.size() == 0 ? 0.0 : glowSums[int(glowSums.size()) - 1];
  }

private:
  using Tree = coredcc::GeometryBvh<coredcc::TriangleSource<float>>;
  SurfaceHit cast(const coredcc::Ray &ray) const;

  Tree tree_;
  const RenderWorld *world_ = nullptr;
  double3 centre_;
  double offset_ = 0.0;
  bool allCast_ = true;
  /* By triangle: the drawn object, and the plane's normal. */
  Vector<uint32_t> objects_;
  Vector<float3> normals_;
  /* By drawn object. */
  Vector<Surface> surfaces_;
  Vector<uint32_t> drawn_;
  Vector<const RenderMesh *> meshes_;
  Vector<uint32_t> firstTriangle_;
  Vector<Mat4d> normalMatrices_;
  Vector<uint8_t> mirrored_;
};

} // namespace forgedcc::render::gather
