#pragma once

/** \file
 * The area lights' table (stage 6b of docs/plans/2026-12-17-renderer-pipeline-implementation.md), as a texture. The
 * file, render/data/ggx_area_64.bin, is compiled into the binary; tools/fit_ltc makes it (docs/building.md). It has
 * 64 × 64 texels of four half floats, row by row: the fitted lobe's two widths, its skew, and its angle past the
 * mirror direction. The roughness goes along a row, and √(1 − NoV) from row to row, each from 0 at the first texel's
 * centre to 1 at the last one's. shaders/area.slang reads it.
 */

#include "forgedcc/gpu/device.h"

#include "coredcc/base/status.h"

namespace forgedcc::render {

constexpr uint32_t kAreaTableSize = 64;

/** A new texture with the table in it, for the caller to release. */
coredcc::Result<WGPUTexture> makeAreaTable(gpu::Device &device);

} // namespace forgedcc::render
