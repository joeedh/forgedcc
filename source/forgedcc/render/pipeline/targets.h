#pragma once

/** \file
 * The target pool (docs/renderer/frame.md): textures for the
 * frame's pooled targets, kept between frames.
 *
 * - A texture is found by its key: format, size, sample count and usage. Two targets share one when their lives
 *   in the frame's plan don't overlap. An output lives to the end of the frame, where its readback is recorded.
 * - A texture not used in kUnusedRenders renders is destroyed. The pool counts every render.
 * - The textures the current frame doesn't use may hold kKeptBytes together. Above that the least recently used
 *   go first, before new ones are made.
 * - Bind groups made from a pooled texture are kept with it, and go with it.
 */

#include "forgedcc/gpu/device.h"
#include "forgedcc/render/pipeline/pass.h"

#include "litestl/util/vector.h"

#include <functional>

namespace forgedcc::render::pipeline {

struct TextureKey {
  WGPUTextureFormat format = WGPUTextureFormat_Undefined;
  uint32_t width = 0, height = 0, samples = 1;
  WGPUTextureUsage usage = WGPUTextureUsage_None;

  bool operator==(const TextureKey &o) const
  {
    return format == o.format && width == o.width && height == o.height && samples == o.samples && usage == o.usage;
  }
};

/** Bytes a texel of @p format, per sample. */
uint32_t bytesPerTexel(WGPUTextureFormat format);
uint64_t textureBytes(const TextureKey &k);

/** What assignTextures knows of a kept texture. */
struct KeptTexture {
  TextureKey key;
  /** The target it held in the last frame that used it; -1 for none. */
  int lastTarget = -1;
  uint64_t lastUsed = 0;
};

/**
 * Which texture each of @p lives gets: an index into @p kept, or kept.size() + n for the n-th new one, whose key is
 * appended to @p made. A life takes a texture of its key that no overlapping life has; it prefers the one that held
 * its target before, then the most recently used. No GPU: the tests call it alone.
 */
litestl::util::Vector<int> assignTextures(std::span<const FramePlan::Life> lives, std::span<const TextureKey> keys,
                                          std::span<const KeptTexture> kept, litestl::util::Vector<TextureKey> *made);

struct PoolStats {
  uint32_t live = 0;
  uint64_t liveBytes = 0;
  /** Of liveBytes, the textures the last frame didn't use. */
  uint64_t unusedBytes = 0;
  /** Since the pool was made. */
  uint32_t made = 0;
  uint32_t destroyed = 0;
};

class TargetPool {
public:
  static constexpr uint64_t kUnusedRenders = 8;
  static constexpr uint64_t kKeptBytes = 256ull << 20;

  explicit TargetPool(gpu::Device &device) : device_(device) {}
  ~TargetPool();
  TargetPool(const TargetPool &) = delete;
  TargetPool &operator=(const TargetPool &) = delete;

  /**
   * Counts a render, and gives each of @p plan's pooled targets a texture for a frame of @p width × @p height with
   * @p samples samples; a stand-in gets a 1×1 one. @p usages is targetUsages()'s.
   */
  coredcc::Status assign(const FramePlan &plan, std::span<const TargetDesc> targets,
                         std::span<const WGPUTextureUsage> usages, uint32_t width, uint32_t height, uint32_t samples);

  /** This frame's texture of target @p target, and its view; null when it has none. */
  WGPUTexture texture(int target) const;
  WGPUTextureView view(int target) const;

  /**
   * The bind group @p key of target @p target's texture, made by @p make the first time and kept with the texture.
   * Null when the frame has no texture for it.
   */
  WGPUBindGroup group(int target, uint64_t key, const std::function<WGPUBindGroup(WGPUTextureView)> &make);

  PoolStats stats() const;

private:
  struct Entry {
    KeptTexture kept;
    uint64_t id = 0;
    WGPUTexture texture = nullptr;
    WGPUTextureView view = nullptr;
  };
  struct Group {
    uint64_t entry = 0, key = 0;
    WGPUBindGroup group = nullptr;
  };
  void destroy(int entry);
  /** Clears the color textures from entry @p first on, in a submit of its own. Else Dawn clears a new texture in the
   * first pass that loads it, which that must not do (docs/renderer/frame.md, "Full-screen passes don't clear"). */
  void clearNew(int first);

  gpu::Device &device_;
  litestl::util::Vector<Entry> entries_;
  litestl::util::Vector<Group> groups_;
  uint64_t nextId_ = 1;
  /* This frame's entry for each target, -1 for none. */
  litestl::util::Vector<int> current_;
  uint64_t renders_ = 0;
  uint32_t made_ = 0, destroyed_ = 0;
};

} // namespace forgedcc::render::pipeline
