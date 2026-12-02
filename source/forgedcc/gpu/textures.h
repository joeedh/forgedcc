#pragma once

/** \file
 * Textures: formats, uploads and mips (C2 step 1, docs/plans/2026-12-01-c2-offscreen-pbr.md).
 *
 * - Uploads go through `wgpuQueueWriteTexture`, which takes rows of any length: the 256-byte row
 *   alignment applies to copies between buffers and textures only (gpu/readback.h pads those).
 * - WebGPU makes no mips. MipGenerator renders each level from the one above it, layer by layer,
 *   with the embedded shader `mips.slang`.
 */

#include "forgedcc/gpu/device.h"
#include "forgedcc/gpu/layouts.h"
#include "forgedcc/gpu/shader_compiler.h"

#include <cstddef>

namespace forgedcc::gpu {

/** The bytes of one texel of @p format; 0 for formats this code doesn't handle (compressed, stencil). */
uint32_t bytesPerTexel(WGPUTextureFormat format);

/** The number of levels in a full mip chain of a @p width by @p height texture. */
uint32_t mipLevelCount(uint32_t width, uint32_t height);

/** A rectangle of one mip level of one layer of a texture. */
struct TextureRegion {
  WGPUTexture texture = nullptr;
  uint32_t mip = 0;
  uint32_t layer = 0;
  uint32_t x = 0;
  uint32_t y = 0;
  /** 0 means the whole level, from x and y on. */
  uint32_t width = 0;
  uint32_t height = 0;
  WGPUTextureAspect aspect = WGPUTextureAspect_All;

  /** With width and height filled in from the texture's level when they are 0. */
  TextureRegion resolved() const;
};

/**
 * Writes @p data, rows of `width * bytesPerTexel` bytes with no padding, into @p region. Fails if
 * @p bytes isn't the region's size or the format isn't one bytesPerTexel() knows.
 */
coredcc::Status uploadTexture(Device &device, const TextureRegion &region, const void *data, size_t bytes);

/** Mip levels made from level 0 by render passes. */
class MipGenerator {
public:
  explicit MipGenerator(Device &device) : device_(device) {}
  ~MipGenerator();
  MipGenerator(const MipGenerator &) = delete;
  MipGenerator &operator=(const MipGenerator &) = delete;

  /** Compiles `mips.slang` with @p compiler (in its current session) and makes the layout. */
  coredcc::Status init(ShaderCompiler &compiler);

  /**
   * Records into @p encoder the levels 1 and up of every layer of @p texture, each from the level
   * above. The texture must be 2D (layers and cubes are fine), have a float format that can be
   * rendered to, and the usages TextureBinding and RenderAttachment.
   */
  coredcc::Status generate(WGPUCommandEncoder encoder, WGPUTexture texture);

private:
  struct ForFormat {
    WGPUTextureFormat format;
    WGPURenderPipeline pipeline;
  };
  coredcc::Result<WGPURenderPipeline> pipelineFor(WGPUTextureFormat format);

  Device &device_;
  FixedLayout layout_;
  WGPUShaderModule module_ = nullptr;
  litestl::util::Vector<ForFormat> pipelines_;
};

} // namespace forgedcc::gpu
