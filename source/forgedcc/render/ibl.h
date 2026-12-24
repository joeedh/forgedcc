#pragma once

/** \file
 * Image-based lighting's GPU half (C2 step 6, docs/plans/2026-12-01-c2-offscreen-pbr.md, "Image-based
 * lighting"): an environment's two cubes, made once and kept until the environment changes.
 *
 * - **The environment cube** (`rgba16float`, `environmentSize`Ã‚Â² a face, a full mip chain): the
 *   equirectangular image, prepared by environment.h, converted by a compute pass that writes level 0
 *   through a 2D-array view; gpu::MipGenerator makes the other levels. The background shows it.
 * - **The prefiltered cube** (`specularSize`Ã‚Â² a face, up to kSpecularLevels levels): level l holds
 *   roughness l / (levels Ã¢Ë†â€™ 1), each texel the mean of the environment over kPrefilterSamples GGX samples
 *   with the view along the texel's direction, each read from the environment cube's mip that matches the
 *   sample's share of the lobe.
 * - **The irradiance** is environment.h's nine harmonics, from the CPU.
 *
 * On a CPU adapter with a DiskCache (gpu::Device::cache()), the prefiltered cube is kept between processes: WARP takes
 * 1.7 s to make it, a graphics card 0.01 s.
 *
 * A change is found by environment.h's hash and the two sizes; the intensity isn't part of it, since the
 * shaders apply it.
 */

#include "forgedcc/gpu/device.h"
#include "forgedcc/gpu/layouts.h"
#include "forgedcc/gpu/shader_compiler.h"
#include "forgedcc/gpu/textures.h"
#include "forgedcc/render/environment.h"

namespace forgedcc::render {

/** The prefiltered cube's levels, at most: roughness 0, 0.25, 0.5, 0.75 and 1. */
constexpr uint32_t kSpecularLevels = 5;
/** GGX samples a prefiltered texel. At 1024, the coarse mips the samples read blur a linear sky by at most 2%
 * (at roughness 1; 22% at 64 samples), and the cubes take 0.7 s on WARP. */
constexpr uint32_t kPrefilterSamples = 1024;

class EnvironmentLighting {
public:
  explicit EnvironmentLighting(gpu::Device &device);
  /** Destroys the cubes. */
  ~EnvironmentLighting();
  EnvironmentLighting(const EnvironmentLighting &) = delete;
  EnvironmentLighting &operator=(const EnvironmentLighting &) = delete;

  /**
   * Compiles `equirect.slang` and `prefilter.slang` in @p compiler's current session (which serves the
   * renderer's shaders), and makes the layouts, the samplers, and a black 1×1 cube that the views give until the
   * first update(), so that group 0 can be made before any picture.
   */
  coredcc::Status init(gpu::ShaderCompiler &compiler);

  /**
   * Makes the cubes and the irradiance for @p e at these sizes (powers of two, at least 8), unless they're
   * already of it. @p changed says whether they were made.
   */
  coredcc::Status update(const Environment &e, uint32_t environmentSize, uint32_t specularSize, bool *changed);

  /** Whether update() has made the cubes (and the last update didn't fail). */
  bool ready() const
  {
    return built_;
  }
  WGPUTexture environmentCube() const
  {
    return environment_;
  }
  WGPUTexture specularCube() const
  {
    return specular_;
  }
  /** Cube views of the two, every level; the black stand-in before the first update(). */
  WGPUTextureView environmentView() const
  {
    return built_ ? environmentView_ : blackView_;
  }
  WGPUTextureView specularView() const
  {
    return built_ ? specularView_ : blackView_;
  }
  uint32_t specularLevels() const
  {
    return specularLevels_;
  }
  const IrradianceSh &irradiance() const
  {
    return sh_;
  }
  /** How many times update() has made the cubes. */
  uint32_t builds() const
  {
    return builds_;
  }

private:
  void release();
  coredcc::Status record(const PreparedEnvironment &prepared, uint32_t environmentSize, uint32_t specularSize);

  gpu::Device &device_;
  gpu::MipGenerator mips_;
  gpu::FixedLayout equirectLayout_, prefilterLayout_;
  WGPUShaderModule equirectModule_ = nullptr, prefilterModule_ = nullptr;
  WGPUComputePipeline equirectPipeline_ = nullptr, prefilterPipeline_ = nullptr;
  /* Linear, repeating across u and clamped along v; and linear between mips, clamped. */
  WGPUSampler equirectSampler_ = nullptr, cubeSampler_ = nullptr;

  uint64_t key_ = 0;
  WGPUTexture environment_ = nullptr, specular_ = nullptr;
  WGPUTextureView environmentView_ = nullptr, specularView_ = nullptr;
  bool built_ = false;
  WGPUTexture black_ = nullptr;
  WGPUTextureView blackView_ = nullptr;
  uint32_t specularLevels_ = 0;
  IrradianceSh sh_;
  uint32_t builds_ = 0;
};

} // namespace forgedcc::render
