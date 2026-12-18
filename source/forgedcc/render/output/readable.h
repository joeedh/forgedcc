#pragma once

/** \file
 * Outputs for people and agents to read (renderer pipeline, stage 2a; docs/rendering.md): the ids in colors of
 * their own, and the depth as grey. Pure functions on pixels, without a GPU; output/files.h writes them as PNGs.
 */

#include "litestl/util/vector.h"

#include <cstddef>
#include <cstdint>

namespace forgedcc::render::output {

/**
 * The color of id @p id, as 0xRRGGBB; black for the background (0). It depends only on the id. With
 * b = (id / 64) mod 64 and whole divisions:
 * - hue = fraction(id × 0.618034);
 * - lightness = {0.41, 0.51, 0.60, 0.71}[id mod 4] ± 0.012 × (b mod 8), plus for 0.41 and minus for the others;
 * - saturation = {0.90, 0.79, 0.52}[(id / 4) mod 3] − 0.02 × (b / 8);
 * - then HSL to RGB, rounded to 8 bits.
 * Ids 1 to 64 differ from each other by at least 27 in some channel, and ids 1 to 4,096 all differ.
 */
uint32_t idColor(uint32_t id);

/** The color of face @p facePlusOne (0 for none, which is black) of object @p id: idColor of a mix of the two, so
 * that the faces of one object, and of different objects, differ. */
uint32_t faceColor(uint32_t id, uint32_t facePlusOne);

/** The ids as RGBA, 8 bits each, opaque: each pixel in its id's color. */
litestl::util::Vector<uint8_t> idColorPixels(const uint32_t *ids, size_t count);

/** Linear view depth as grey: what depthGrey gives. */
struct DepthGrey {
  /** Grey and alpha, 8 bits each. The nearest depth is white (255), the farthest black (0), and the steps between
   * are even in depth. The background (depth 0) is black and transparent. */
  litestl::util::Vector<uint8_t> pixels;
  /** The depths of white and black; both 0 when nothing is in the image. */
  float nearDepth = 0.0f;
  float farDepth = 0.0f;
};

/** @p count depths as grey. One depth alone, or all the same, is white. */
DepthGrey depthGrey(const float *depth, size_t count);

/**
 * Whether the back-face mark at (@p x, @p y) is drawn: the mask @p mask (@p width × @p height, rows from the top,
 * nonzero where a back face is nearest) is set in some whole 2×2 square that holds the pixel. A single pixel or a line
 * one pixel wide is a crack between front faces, such as a T-junction leaves, not a back face (experiment B1 of the
 * renderer's pipeline). The tone map (shaders/post.slang) paints the same pixels.
 */
bool backFaceDrawn(const uint8_t *mask, uint32_t width, uint32_t height, uint32_t x, uint32_t y);

/** The pixels backFaceDrawn draws. */
uint64_t backFacesDrawn(const uint8_t *mask, uint32_t width, uint32_t height);

} // namespace forgedcc::render::output
