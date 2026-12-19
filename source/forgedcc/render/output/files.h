#pragma once

/** \file
 * The renderer's output files (C2, docs/plans/2026-12-01-c2-offscreen-pbr.md, "Output files"). Paths are UTF-8.
 * - The picture: an sRGB PNG, opaque or with straight alpha, from the `rgba8unorm` display target.
 * - The radiance before the tone map (stage 6d): a Radiance `.hdr`, linear Rec. 709, whose 8-bit mantissas are within
 *   1/128 of a pixel's largest channel. It has no alpha.
 * - Linear view depth: a one-channel PFM (`Pf`), 0 for the background.
 * - World normals: a three-channel PFM (`PF`), from the `rgba16float` target; 0 for the background.
 * - Ids: a raw file of little-endian `uint32`, row by row from the top, 0 for the background; and a PNG for people to
 *   look at, the low 24 bits as RGB (red the lowest) with alpha 255.
 * - For people and agents to read (output/readable.h): the ids in colors of their own, and the depth as grey.
 * PFM rows go from the bottom, as the format says; the others from the top.
 */

#include "coredcc/base/status.h"
#include "forgedcc/gpu/readback.h"

namespace forgedcc::render::output {

/** @p channels is 1 (grey), 2 (grey and alpha), 3 or 4; rows of `width * channels` bytes from the top. */
coredcc::Status writePng(const char *path, uint32_t width, uint32_t height, int channels, const uint8_t *pixels);

/** @p rgb holds three finite floats a pixel, none below 0, rows from the top. */
coredcc::Status writeHdrPixels(const char *path, uint32_t width, uint32_t height, const float *rgb);

/** An `rgba8unorm` readback as a PNG, opaque, or with its alpha when @p transparent. */
coredcc::Status writeDisplay(const char *path, const gpu::Readback &display, bool transparent = false);
/** What the main pass cuts a surface's radiance at; `rgba16float` ends at 65,504. */
constexpr float kRadianceLimit = 65000.0f;
/**
 * The rgb of an `rgba16float` or `rgba32float` readback times @p scale as a Radiance `.hdr` (stage 6d). Values below 0
 * and NaN are written as 0, infinity as 65,504; @p limited gets the pixels with a channel at kRadianceLimit or above,
 * or NaN, whose radiance isn't known.
 */
coredcc::Status writeHdr(const char *path, const gpu::Readback &radiance, float scale, uint64_t *limited);
/** An `r32float` readback as a one-channel PFM. */
coredcc::Status writeDepth(const char *path, const gpu::Readback &depth);
/** An `rgba16float` readback's rgb as a three-channel PFM. */
coredcc::Status writeNormals(const char *path, const gpu::Readback &normals);
/** An `r32uint` readback: the raw file at @p rawPath and the viewing PNG at @p pngPath; either may be empty. */
coredcc::Status writeIds(const char *rawPath, const char *pngPath, const gpu::Readback &ids);

/** An `r32uint` readback as an opaque PNG, each id in its color (readable.h, idColor). */
coredcc::Status writeIdColors(const char *path, const gpu::Readback &ids);
/** The faces as an opaque PNG, each face of each object in its color (readable.h, faceColor). */
coredcc::Status writeFaceColors(const char *path, const gpu::Readback &ids, const gpu::Readback &faces);
/** An `r32float` readback as a grey PNG with alpha (readable.h, depthGrey); @p nearDepth and @p farDepth get the
 * depths of white and black. */
coredcc::Status writeDepthPng(const char *path, const gpu::Readback &depth, float *nearDepth, float *farDepth);

/** A half float's value. */
float halfToFloat(uint16_t h);

} // namespace forgedcc::render::output
