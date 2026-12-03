#pragma once

/* The renderer's shading in double on the CPU, for its tests (C2,
 * docs/plans/2026-12-01-c2-offscreen-pbr.md): the formulas of render/shaders/brdf.slang,
 * lighting.slang and post.slang, written again. */

#include "forgedcc/render/view.h"

#include <cstdint>

namespace forgedcc::render::reference {

float halfToFloat(uint16_t h);

/** The split-sum table read back from the GPU: rgba16float, size × size. */
struct Lut {
  uint32_t size = 0;
  litestl::util::Vector<uint16_t> rgba;

  /** A and B at texel (x, y). */
  void texel(int x, int y, double *a, double *b) const;
  /** As a linear, clamped sampler reads it at (NoV, roughness). */
  void sample(double NoV, double roughness, double *a, double *b) const;
};

/** An environment's light as the split sum sees it, before its intensity. */
struct EnvironmentProbe {
  virtual ~EnvironmentProbe() = default;
  /** The irradiance on a surface facing unit @p n. */
  virtual double3 irradiance(const double3 &n) const = 0;
  /** The prefiltered radiance along unit @p r for @p roughness. */
  virtual double3 prefiltered(const double3 &r, double roughness) const = 0;
};

/** The radiance leaving @p position (world) towards @p eye, for a unit @p normal, with @p sunVisibility
 * of the sun reaching it. The environment is @p probe's, or the lights' constant when it's null. */
double3 shade(const RenderLights &lights, const Lut &lut, const RenderMaterial &m, const double3 &position,
              const double3 &normal, const double3 &eye, double sunVisibility = 1.0,
              const EnvironmentProbe *probe = nullptr);

/* ---- Image-based lighting's estimators (ibl.slang, prefilter.slang, sampling.slang) ---- */

/** The 32-bit radical inverse in base 2. */
double radicalInverse(uint32_t bits);

/** ibl.slang's integrateBrdf with @p samples samples: the split sum's scale @p a and bias @p b. */
void integrateBrdf(double NoV, double roughness, uint32_t samples, double *a, double *b);

/** The unit direction through (@p u, @p v) of cube face @p face, as sampling.slang's cubeDirection. */
double3 cubeDirection(int face, double u, double v);

/**
 * prefilter.slang's estimator without the mips, for an environment linear in the direction: the mean of
 * @p samples GGX directions l around unit @p n with the view along n, weighted by n.l. The prefiltered
 * radiance of L(d) = a + M d is then a + M times this.
 */
double3 prefilterMeanDirection(const double3 &n, double roughness, uint32_t samples);

/** Exposure and Reinhard, per channel. */
double3 reinhard(const double3 &radiance, double exposure);

/** Exposure and post.slang's ACES fitted (Stephen Hill's), clamped to [0, 1]. */
double3 aces(const double3 &radiance, double exposure);

/** sRGB encoding of a value from 0 to 1. */
double encodeSrgb(double c);

} // namespace forgedcc::render::reference
