#pragma once

/** \file
 * Image-based lighting's CPU half (C2 step 6, docs/plans/2026-12-01-c2-offscreen-pbr.md, "Image-based
 * lighting"). No GPU here: the renderer uploads what prepareEnvironment() makes.
 *
 * - **Directions** are the world's, z up. In an equirectangular image, a direction's column is
 *   u = 0.5 + atan2(y, x) / 2π across and its row v = acos(z) / π down, so +z is the top row and
 *   −x the left and right edges.
 * - **Clamping:** values above 65504, rgba16float's largest finite value, become 65504 (infinity too),
 *   so a bright sun doesn't become infinity in every mip. NaN and negative values are errors.
 * - **Irradiance** is nine spherical harmonics, computed from the clamped image at its full size.
 *   Each pixel is integrated exactly over its patch of the sphere, so a constant image gives a constant
 *   irradiance and an image lit above the horizon gives π(1 + z)/2, with no error from the pixel count.
 */

#include "forgedcc/render/world.h"

#include <cstddef>

namespace forgedcc::render {

/** rgba16float's largest finite value. */
constexpr float kHalfMax = 65504.0f;

/** An image of rgb floats, row by row from the top. */
struct HdrImage {
  uint32_t width = 0;
  uint32_t height = 0;
  litestl::util::Vector<float> rgb;
};

/**
 * Reads a Radiance `.hdr` file's bytes: RGBE pixels, in flat or run-length scanlines, in the standard
 * orientation (`-Y height +X width`). The header's `EXPOSURE` is ignored, as most readers do.
 */
coredcc::Result<HdrImage> readHdr(const uint8_t *data, size_t size);
/** The size in a `.hdr` file's header, without reading its pixels. */
coredcc::Status readHdrSize(const uint8_t *data, size_t size, uint32_t *width, uint32_t *height);
/** readHdr() on the file at @p path (UTF-8). */
coredcc::Result<HdrImage> readHdrFile(const char *path);

/**
 * Irradiance as nine real spherical harmonics, already convolved with the clamped cosine (Ramamoorthi
 * and Hanrahan): E(n) = Σ c[i] Y_i(n), in the order (l, m) = (0, 0), (1, −1), (1, 0), (1, 1), (2, −2),
 * (2, −1), (2, 0), (2, 1), (2, 2). lighting.slang evaluates the same basis.
 */
struct IrradianceSh {
  double3 c[9];

  /** The irradiance on a surface facing unit @p n, clamped at 0. */
  double3 irradiance(const double3 &n) const;
};

/** The nine harmonics of the equirectangular image @p rgb, @p width by @p height. */
IrradianceSh projectIrradiance(const float *rgb, uint32_t width, uint32_t height);

/** @p image halved (each texel the mean of up to 2×2) until neither side is larger than @p maxSize. */
HdrImage fitImage(const HdrImage &image, uint32_t maxSize);

/** float to half, rounding to nearest even; values above kHalfMax become infinity. */
uint16_t floatToHalf(float f);

/** An environment as the renderer uploads it. */
struct PreparedEnvironment {
  uint32_t width = 0;
  uint32_t height = 0;
  /** rgba16float texels, alpha 1. */
  litestl::util::Vector<uint16_t> rgba;
  /** Of the clamped image, without the environment's intensity. */
  IrradianceSh sh;
};

/** A hash of what the GPU's copy depends on: the kind, the image or the constant. Not the intensity. */
uint64_t environmentHash(const Environment &e);

/**
 * The environment clamped, fitted to @p maxSize, and as half floats, with its harmonics. A constant
 * environment becomes a small constant image and goes the same way.
 */
coredcc::Status prepareEnvironment(const Environment &e, uint32_t maxSize, PreparedEnvironment *out);

} // namespace forgedcc::render
