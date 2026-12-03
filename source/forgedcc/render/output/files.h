#pragma once

/** \file
 * The renderer's output files (C2, docs/plans/2026-12-01-c2-offscreen-pbr.md, "Output files"). Paths are UTF-8.
 * - The picture: an sRGB PNG, opaque, from the `rgba8unorm` display target.
 * - Linear view depth: a one-channel PFM (`Pf`), 0 for the background.
 * - World normals: a three-channel PFM (`PF`), from the `rgba16float` target; 0 for the background.
 * - Ids: a raw file of little-endian `uint32`, row by row from the top, 0 for the background; and a PNG for people to
 *   look at, the low 24 bits as RGB (red the lowest) with alpha 255.
 * PFM rows go from the bottom, as the format says; the others from the top.
 */

#include "coredcc/base/status.h"
#include "forgedcc/gpu/readback.h"

namespace forgedcc::render::output {

/** @p channels is 1, 3 or 4; rows of `width * channels` bytes from the top. */
coredcc::Status writePng(const char *path, uint32_t width, uint32_t height, int channels, const uint8_t *pixels);

/** An `rgba8unorm` readback as an opaque PNG. */
coredcc::Status writeDisplay(const char *path, const gpu::Readback &display);
/** An `r32float` readback as a one-channel PFM. */
coredcc::Status writeDepth(const char *path, const gpu::Readback &depth);
/** An `rgba16float` readback's rgb as a three-channel PFM. */
coredcc::Status writeNormals(const char *path, const gpu::Readback &normals);
/** An `r32uint` readback: the raw file at @p rawPath and the viewing PNG at @p pngPath; either may be empty. */
coredcc::Status writeIds(const char *rawPath, const char *pngPath, const gpu::Readback &ids);

/** A half float's value. */
float halfToFloat(uint16_t h);

} // namespace forgedcc::render::output
