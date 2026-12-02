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

/** The radiance leaving @p position (world) towards @p eye, for a unit @p normal, with @p sunVisibility
 * of the sun reaching it. */
double3 shade(const RenderLights &lights, const Lut &lut, const RenderMaterial &m, const double3 &position,
              const double3 &normal, const double3 &eye, double sunVisibility = 1.0);

/** Exposure and Reinhard, per channel. */
double3 reinhard(const double3 &radiance, double exposure);

/** sRGB encoding of a value from 0 to 1. */
double encodeSrgb(double c);

} // namespace forgedcc::render::reference
