#pragma once

/** \file
 * Bounced light in the renderer (docs/renderer/bounced-light.md, "In the renderer"): the two textures that the main pass
 * reads what gather/ works out from, and the rule for when they are made anew. The lookup is shaders/gathered.slang.
 *
 * - One renderer serves every document of the process, and has one pair of textures. So beside them is kept what they were
 *   made from: the document, by the number of its RenderCache, and a hash of all that the light depends on.
 * - A frame that finds both unchanged gathers nothing and writes nothing.
 * - Each document's trees are in its RenderCache.
 */

#include "forgedcc/gpu/device.h"
#include "forgedcc/render/frame_settings.h"
#include "forgedcc/render/gpu_data.h"

#include <webgpu/webgpu.h>

namespace forgedcc::render {

class RenderCache;

class BouncedLight {
public:
  explicit BouncedLight(gpu::Device &device) : device_(device) {}
  ~BouncedLight();
  BouncedLight(const BouncedLight &) = delete;
  BouncedLight &operator=(const BouncedLight &) = delete;

  /** Makes the 1×1 stand-ins that are bound until the first light is gathered. */
  coredcc::Status init();

  /** Whether the settings are in their range. */
  static coredcc::Status check(const BouncedLightSettings &settings);
  /** Why @p world can't have bounced light, for the user, or nothing. */
  static litestl::util::string refusal(const RenderWorld &world);

  /**
   * Gathers @p world's light for a picture as large as @p settings says and writes the textures, unless they hold it
   * already. @p cache is the document's. @p environment is a number that changes with the environment's color or picture
   * (EnvironmentLighting::builds). @p counts gets the time, the rays and the bytes. @p remade is set when the views below
   * are other ones: bind groups that have the old ones must go.
   */
  coredcc::Status update(RenderCache &cache, const RenderWorld &world, const FrameSettings &settings,
                         uint32_t environment, FrameCounts *counts, bool *remade);

  /** What the user should know of the light that the textures hold, also when the last update() kept it. */
  const litestl::util::Vector<litestl::util::string> &problems() const
  {
    return problems_;
  }

  /** `rgba16float`: the irradiance, and the share of the environment's light that arrives. */
  WGPUTextureView light() const
  {
    return light_.view != nullptr ? light_.view : noLight_.view;
  }
  /** `rgba32float`: where each point is, relative to the camera's origin, and its normal and links as one whole
   * number below 2^24, or -1 where the camera sees nothing. */
  WGPUTextureView points() const
  {
    return points_.view != nullptr ? points_.view : noPoints_.view;
  }

private:
  struct Texture {
    WGPUTexture texture = nullptr;
    WGPUTextureView view = nullptr;
  };
  void make(Texture *t, const char *label, uint32_t width, uint32_t height, WGPUTextureFormat format);
  static void drop(Texture *t);

  gpu::Device &device_;
  Texture light_, points_, noLight_, noPoints_;
  /* The textures grow and don't shrink. */
  uint32_t width_ = 0, height_ = 0;
  /* What they hold: 0 is no document. */
  uint64_t document_ = 0, hash_ = 0;
  litestl::util::Vector<litestl::util::string> problems_;
};

} // namespace forgedcc::render
