#pragma once

/* A light with a size, by numerical integration in double: the reference for test_area.cc (stage 6b of
 * docs/plans/2026-12-17-renderer-pipeline-implementation.md). It shares the lobe with tools/fit_ltc/fit.h, which is
 * brdf.slang's written again, and nothing with the polygon formula or its table. */

#include "forgedcc/render/world.h"

#include <span>

namespace rtest::area {

using forgedcc::render::double3;
using forgedcc::render::PointLight;

/** The light reflected at a point for a light of radiance 1, in the parts the formula has. */
struct Reflected {
  /** The cosine's integral over the light, over π: the form factor. */
  double share = 0.0;
  /** The diffuse light for a base color of 1 on a dielectric: the same with 1 − F inside. */
  double diffuse = 0.0;
  /** The highlight at F0 0.04 and at F0 1, and what each is when the light fills the whole lobe. */
  double highlight[2] = {0.0, 0.0};
  double full[2] = {0.0, 0.0};
  /** `diffuse` and `highlight` again, without the light that a Box is in the way of (stage 6c). */
  double seenDiffuse = 0.0;
  double seenHighlight[2] = {0.0, 0.0};
};

/** Something in the way: a box along the world's axes, or a turned one, with @p toBox from the world to its space. */
struct Box {
  forgedcc::render::Mat4d toBox;
  double3 half;

  /** Whether the segment from @p point along @p d, its whole length @p d's, passes through it. */
  bool blocks(const double3 &point, const double3 &d) const;
};

/**
 * @p light seen from @p point with unit normal @p n, towards @p eye, at @p roughness: @p side² points over the light
 * for the diffuse part, @p samples of the lobe for the highlight. A spot's cone is left out.
 */
Reflected integrate(const PointLight &light, const double3 &point, const double3 &n, const double3 &eye,
                    double roughness, int side = 48, int samples = 8192,
                    std::span<const Box> boxes = {});

} // namespace rtest::area
