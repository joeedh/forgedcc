#include "forgedcc/render/image_textures.h"

#include "forgedcc/render/images/decode.h"
#include "forgedcc/render/pipeline/handles.h"

namespace forgedcc::render {

using coredcc::Status;
using coredcc::StatusCode;
using litestl::util::Vector;
using namespace pipeline;

namespace {

WGPUTextureFormat formatOf(images::PixelFormat f)
{
  switch (f) {
    case images::PixelFormat::Rgba8Srgb: return WGPUTextureFormat_RGBA8UnormSrgb;
    case images::PixelFormat::Rgba16Float: return WGPUTextureFormat_RGBA16Float;
    default: return WGPUTextureFormat_RGBA8Unorm;
  }
}

} // namespace

ImageTextures::~ImageTextures()
{
  for (Texture &t : textures_) {
    destroy(t);
  }
  release(standIn_, wgpuBindGroupRelease);
  release(magentaView_, wgpuTextureViewRelease);
  destroyTexture(magenta_);
  for (WGPUSampler &s : samplers_) {
    release(s, wgpuSamplerRelease);
  }
}

void ImageTextures::layoutEntries(Vector<gpu::FixedEntry> *entries)
{
  for (uint32_t s = 0; s < 4; s++) {
    entries->append(gpu::samplerEntry(3, s));
  }
  for (uint32_t t = 0; t < kImageBindings; t++) {
    entries->append(gpu::textureEntry(3, 4 + t, WGPUTextureViewDimension_2D));
  }
}

Status ImageTextures::init(gpu::ShaderCompiler &compiler, WGPUBindGroupLayout layout)
{
  layout_ = layout;
  CDCC_TRY(mips_.init(compiler));
  device_.pushErrorScopes();
  static const char *const kLabels[4] = {"image, repeat", "image, repeat, closest", "image, clamp",
                                         "image, clamp, closest"};
  for (int s = 0; s < 4; s++) {
    WGPUSamplerDescriptor sd = WGPU_SAMPLER_DESCRIPTOR_INIT;
    sd.label = {kLabels[s], WGPU_STRLEN};
    const WGPUAddressMode mode = s < 2 ? WGPUAddressMode_Repeat : WGPUAddressMode_ClampToEdge;
    sd.addressModeU = sd.addressModeV = mode;
    const bool closest = (s & 1) != 0;
    sd.magFilter = sd.minFilter = closest ? WGPUFilterMode_Nearest : WGPUFilterMode_Linear;
    sd.mipmapFilter = closest ? WGPUMipmapFilterMode_Nearest : WGPUMipmapFilterMode_Linear;
    samplers_[s] = wgpuDeviceCreateSampler(device_.device(), &sd);
  }
  magenta_ = makeTexture(device_, "no image", 1, 1, WGPUTextureFormat_RGBA8Unorm,
                         WGPUTextureUsage(WGPUTextureUsage_TextureBinding | WGPUTextureUsage_CopyDst));
  magentaView_ = wgpuTextureCreateView(magenta_, nullptr);
  const uint8_t pixel[4] = {255, 0, 255, 255};
  Status s = gpu::uploadTexture(device_, {magenta_}, pixel, sizeof(pixel));
  const Status scope = device_.popErrorScopes("the images' samplers");
  CDCC_TRY(s);
  CDCC_TRY(scope);
  standIn_ = makeGroup({});
  return standIn_ != nullptr ? Status() : Status::error(StatusCode::Internal, "the images' stand-in group failed");
}

void ImageTextures::destroy(Texture &t)
{
  release(t.view, wgpuTextureViewRelease);
  destroyTexture(t.texture);
}

uint64_t ImageTextures::bytes() const
{
  uint64_t sum = 0;
  for (const Texture &t : textures_) {
    sum += t.bytes;
  }
  return sum;
}

void ImageTextures::beginCall()
{
  call_++;
  for (int i = int(textures_.size()) - 1; i >= 0; i--) {
    if (call_ - textures_[i].lastCall > kUnusedCalls) {
      destroy(textures_[i]);
      textures_.remove_at(i);
    }
  }
}

void ImageTextures::trim()
{
  for (;;) {
    uint64_t spare = 0;
    int oldest = -1;
    for (int i = 0; i < int(textures_.size()); i++) {
      const Texture &t = textures_[i];
      if (t.lastCall != call_) {
        spare += t.bytes;
        oldest = oldest < 0 || t.lastCall < textures_[oldest].lastCall ? i : oldest;
      }
    }
    if (spare <= kSpareBytes || oldest < 0) {
      return;
    }
    destroy(textures_[oldest]);
    textures_.remove_at(oldest);
  }
}

Status ImageTextures::upload(const RenderImage &image, Texture *out)
{
  const images::DecodedImage &p = *image.pixels;
  const WGPUTextureFormat format = formatOf(p.format);
  WGPUTextureDescriptor td = WGPU_TEXTURE_DESCRIPTOR_INIT;
  td.label = {"image", WGPU_STRLEN};
  td.size = {p.width, p.height, 1};
  td.format = format;
  td.mipLevelCount = gpu::mipLevelCount(p.width, p.height);
  td.usage = WGPUTextureUsage(WGPUTextureUsage_TextureBinding | WGPUTextureUsage_CopyDst |
                              WGPUTextureUsage_RenderAttachment);
  device_.pushErrorScopes();
  out->texture = wgpuDeviceCreateTexture(device_.device(), &td);
  Status s = gpu::uploadTexture(device_, {out->texture}, p.pixels.data(), p.pixels.size());
  if (s.ok() && td.mipLevelCount > 1) {
    WGPUCommandEncoder enc = wgpuDeviceCreateCommandEncoder(device_.device(), nullptr);
    s = mips_.generate(enc, out->texture);
    WGPUCommandBuffer commands = wgpuCommandEncoderFinish(enc, nullptr);
    wgpuQueueSubmit(device_.queue(), 1, &commands);
    wgpuCommandBufferRelease(commands);
    wgpuCommandEncoderRelease(enc);
  }
  out->view = wgpuTextureCreateView(out->texture, nullptr);
  const Status scope = device_.popErrorScopes("an image's texture");
  out->file = image.generation;
  out->generation = nextGeneration_++;
  out->lastCall = call_;
  out->bytes = images::textureBytes(p.width, p.height, p.format);
  if (!s.ok() || !scope.ok()) {
    destroy(*out);
    return s.ok() ? scope : s;
  }
  return Status();
}

Status ImageTextures::prepare(const RenderWorld &world, Vector<Vector<uint64_t>> *perShader, uint32_t *uploaded)
{
  perShader->clear();
  for (const RenderShader &shader : world.shaders) {
    perShader->append(Vector<uint64_t>());
    for (const RenderImage &image : shader.images) {
      uint64_t generation = 0;
      if (image.pixels != nullptr && image.generation != 0) {
        Texture *have = nullptr;
        for (Texture &t : textures_) {
          have = t.file == image.generation ? &t : have;
        }
        if (have == nullptr) {
          Texture made;
          CDCC_TRY(upload(image, &made));
          textures_.append(made);
          have = &textures_.last();
          (*uploaded)++;
        }
        have->lastCall = call_;
        generation = have->generation;
      }
      perShader->last().append(generation);
    }
  }
  trim();
  return Status();
}

WGPUBindGroup ImageTextures::makeGroup(std::span<const uint64_t> generations)
{
  Vector<WGPUBindGroupEntry> entries;
  for (uint32_t s = 0; s < 4; s++) {
    entries.append(samplerBinding(s, samplers_[s]));
  }
  for (uint32_t k = 0; k < kImageBindings; k++) {
    WGPUTextureView view = magentaView_;
    if (k < generations.size() && generations[k] != 0) {
      view = nullptr;
      for (const Texture &t : textures_) {
        view = t.generation == generations[k] ? t.view : view;
      }
      if (view == nullptr) {
        return nullptr;
      }
    }
    entries.append(viewEntry(4 + k, view));
  }
  return pipeline::makeGroup(device_, "images", layout_, entries);
}

} // namespace forgedcc::render
