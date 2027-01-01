#pragma once

/** \file
 * Image files as the pixels a texture takes (C4b, docs/plans/2026-12-20-c4b-image-textures.md §3 and §4): PNG, JPEG, BMP
 * and Radiance `.hdr`, from memory. No GPU and no files; images/files.h reads those.
 */

#include "coredcc/base/status.h"

#include "litestl/util/vector.h"

#include <cstddef>
#include <cstdint>

namespace forgedcc::render::images {

/** What the file's numbers mean. The values are renderkit's ImageColorSpace. */
enum class ColorSpace : int32_t { Srgb = 0, Linear = 1, Data = 2 };

/** The pixels' layout: four channels each. */
enum class PixelFormat : int32_t {
  /** 8 bits a channel, used as they are. */
  Rgba8,
  /** 8 bits a channel with the sRGB curve, which the GPU undoes; alpha is linear. */
  Rgba8Srgb,
  /** Half floats, linear. */
  Rgba16Float,
};

uint32_t bytesPerPixel(PixelFormat format);

struct DecodedImage {
  uint32_t width = 0;
  uint32_t height = 0;
  PixelFormat format = PixelFormat::Rgba8;
  /**
   * The color is multiplied by alpha, so filtering and mips don't bring out colors hidden under transparent pixels: the
   * shader divides. True only for an image in which some alpha is below 1. Data images are never premultiplied, because
   * their alpha is an ordinary fourth value.
   */
  bool premultiplied = false;
  /** Rows from the top, without padding. */
  litestl::util::Vector<uint8_t> pixels;
};

struct DecodeLimits {
  /** Each side at most: the adapter's largest texture. */
  uint32_t maxSide = 8192;
  /** The texture with its mips, at most. */
  uint64_t maxTextureBytes = uint64_t(400) << 20;
};

/** A texture's bytes with its full mip chain. */
uint64_t textureBytes(uint32_t width, uint32_t height, PixelFormat format);

/**
 * Decodes a file's bytes. The size in the header is checked before any pixel is decoded, and the decoder's memory is
 * limited by it. A cut-off file is an error, also where the format would allow a partial picture.
 *
 * - 8-bit files stay 8-bit: Rgba8Srgb for Srgb, Rgba8 for the others.
 * - 16-bit and `.hdr` files become Rgba16Float, with the sRGB curve undone. `.hdr` is linear whatever @p space says, and
 *   its values are limited to 65,504, the largest half float.
 * - A color image with transparency becomes Rgba16Float, multiplied by its alpha.
 */
coredcc::Result<DecodedImage> decodeImage(const uint8_t *data, size_t size, ColorSpace space,
                                          const DecodeLimits &limits = DecodeLimits());

} // namespace forgedcc::render::images
