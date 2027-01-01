#pragma once

/** \file
 * The formats of the renderer's targets (C2, docs/plans/2026-12-01-c2-offscreen-pbr.md, "The frame"),
 * shared by its passes and the render bundles they execute, which must name the same ones.
 */

#include <webgpu/webgpu.h>

namespace forgedcc::render {

constexpr WGPUTextureFormat kHdrFormat = WGPUTextureFormat_RGBA16Float;
constexpr WGPUTextureFormat kDepthFormat = WGPUTextureFormat_Depth32Float;
constexpr WGPUTextureFormat kDisplayFormat = WGPUTextureFormat_RGBA8Unorm;
constexpr WGPUTextureFormat kLinearDepthFormat = WGPUTextureFormat_R32Float;
constexpr WGPUTextureFormat kIdFormat = WGPUTextureFormat_R32Uint;
/* The face number plus 1, 0 for none (stage 3b). */
constexpr WGPUTextureFormat kFaceFormat = WGPUTextureFormat_R32Uint;
/* Holds the number of the copy in its list that a pixel shows (encoding: FrameOutputs::copy), or 0 for no copy.
 * It uses the faces' format, so that one stand-in texture does for both. */
constexpr WGPUTextureFormat kCopyFormat = kFaceFormat;
/* The normal of the pixel's triangle, packed by mesh.slang (packPlane), for the pass `lines`. */
constexpr WGPUTextureFormat kPlaneFormat = kFaceFormat;
/** What the pass `lines` multiplies the picture by (stage 3b): above 1 is possible, where cavity lightens. */
constexpr WGPUTextureFormat kFactorFormat = WGPUTextureFormat_R16Float;
/** The back-face mask (renderer pipeline, stage 2b): 1 where a back face is the nearest surface. */
constexpr WGPUTextureFormat kMaskFormat = WGPUTextureFormat_R8Uint;
/** AO and the linear depth it belongs to, at half size (stage 3a). */
constexpr WGPUTextureFormat kAoFormat = WGPUTextureFormat_RG32Float;
/* Stage 5: the running sums of an accumulated frame's radiance and lines' factor. A half-float sum would lose small
 * steps after a few hundred samples; blending into these formats is optional, so two textures take turns. */
constexpr WGPUTextureFormat kSumFormat = WGPUTextureFormat_RGBA32Float;
constexpr WGPUTextureFormat kFactorSumFormat = WGPUTextureFormat_R32Float;

} // namespace forgedcc::render
