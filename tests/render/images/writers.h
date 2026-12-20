#pragma once

/* Image files made in memory for the tests: through stb_image_write, and PNGs that it can't write, by hand. */

#include "litestl/util/vector.h"

#include <cstddef>
#include <cstdint>

namespace imageTests {

using Bytes = litestl::util::Vector<uint8_t>;

Bytes png(int width, int height, int channels, const uint8_t *pixels);
Bytes jpeg(int width, int height, int channels, const uint8_t *pixels);
Bytes bmp(int width, int height, int channels, const uint8_t *pixels);
Bytes tga(int width, int height, int channels, const uint8_t *pixels);
Bytes hdr(int width, int height, const float *rgb);

/** A PNG of any type and depth from its raw scanlines (a filter byte before each row). @p palette is RGB triples, or
 * null. The header's size can say anything. */
Bytes rawPng(uint32_t width, uint32_t height, int depth, int colorType, const uint8_t *raw, size_t rawSize,
             const uint8_t *palette = nullptr, int paletteSize = 0);

} // namespace imageTests
