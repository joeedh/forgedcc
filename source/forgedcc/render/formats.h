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

} // namespace forgedcc::render
