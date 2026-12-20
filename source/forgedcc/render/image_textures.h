#pragma once

/** \file
 * Image Texture nodes' textures on the GPU, and bind group 3 (C4b, docs/plans/2026-12-20-c4b-image-textures.md §4).
 *
 * - **Group 3** holds 4 samplers (repeat or clamp, linear or closest) and kImageBindings textures (mesh_interface.slang).
 *   Every pipeline on the main layout binds it; where nothing reads images it is the stand-in, magenta in every slot.
 * - **Textures** are made from a file's pixels (images/world_images.h), with every mip, and found by the file's
 *   generation. Each has a generation of its own that is never used again, which the lists' signatures hold: the renderer
 *   is shared by documents, and their bundles aren't, so a document mustn't draw a group whose texture another document's
 *   call let go of.
 * - **Keeping:** a texture that kUnusedCalls calls didn't use is destroyed. The textures the current call doesn't use may
 *   take kSpareBytes together; past it, the longest unused go first. A sheet is one call.
 */

#include "forgedcc/gpu/device.h"
#include "forgedcc/gpu/layouts.h"
#include "forgedcc/gpu/textures.h"
#include "forgedcc/render/world.h"

#include <span>

namespace forgedcc::render {

/** The textures of group 3: network::kMaxImages. */
inline constexpr uint32_t kImageBindings = 8;

class ImageTextures {
public:
  static constexpr uint64_t kUnusedCalls = 8;
  static constexpr uint64_t kSpareBytes = uint64_t(512) << 20;

  explicit ImageTextures(gpu::Device &device) : device_(device), mips_(device) {}
  ~ImageTextures();
  ImageTextures(const ImageTextures &) = delete;
  ImageTextures &operator=(const ImageTextures &) = delete;

  /** Group 3's entries, for the main layout. */
  static void layoutEntries(litestl::util::Vector<gpu::FixedEntry> *entries);
  /** The samplers, the mips' shader (in @p compiler's current session) and the stand-in group, with group 3's layout. */
  coredcc::Status init(gpu::ShaderCompiler &compiler, WGPUBindGroupLayout layout);

  /** A call to render begins: the textures unused for kUnusedCalls calls are destroyed. */
  void beginCall();
  /**
   * The textures of each of @p world's shaders, in the order of RenderShader::images: their generations, 0 for magenta.
   * Makes those not made yet. @p uploaded counts them.
   */
  coredcc::Status prepare(const RenderWorld &world, litestl::util::Vector<litestl::util::Vector<uint64_t>> *perShader,
                          uint32_t *uploaded);
  /** A group with the textures of @p generations, the stand-in in the slots after them. Null when one is unknown. */
  WGPUBindGroup makeGroup(std::span<const uint64_t> generations);
  WGPUBindGroup standIn() const
  {
    return standIn_;
  }
  /** Textures kept, and what they take. */
  uint32_t count() const
  {
    return uint32_t(textures_.size());
  }
  uint64_t bytes() const;

private:
  struct Texture {
    uint64_t file = 0;
    uint64_t generation = 0;
    uint64_t lastCall = 0;
    uint64_t bytes = 0;
    WGPUTexture texture = nullptr;
    WGPUTextureView view = nullptr;
  };
  void destroy(Texture &t);
  coredcc::Status upload(const RenderImage &image, Texture *out);
  /** Destroys the longest unused of the textures this call doesn't use until they take at most kSpareBytes. */
  void trim();

  gpu::Device &device_;
  gpu::MipGenerator mips_;
  WGPUBindGroupLayout layout_ = nullptr;
  WGPUSampler samplers_[4] = {};
  WGPUTexture magenta_ = nullptr;
  WGPUTextureView magentaView_ = nullptr;
  WGPUBindGroup standIn_ = nullptr;
  litestl::util::Vector<Texture> textures_;
  uint64_t call_ = 1;
  uint64_t nextGeneration_ = 1;
};

} // namespace forgedcc::render
