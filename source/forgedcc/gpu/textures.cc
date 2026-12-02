#include "forgedcc/gpu/textures.h"

#include "forgedcc/gpu/embedded_files.h"
#include "forgedcc/gpu/pipelines.h"

#include <cstdio>

FORGEDCC_EMBEDDED_FILES(gpu_shaders)

namespace forgedcc::gpu {

using coredcc::Result;
using coredcc::Status;
using coredcc::StatusCode;
using litestl::util::string;

uint32_t bytesPerTexel(WGPUTextureFormat format)
{
  switch (format) {
    case WGPUTextureFormat_R8Unorm:
    case WGPUTextureFormat_R8Uint:
      return 1;
    case WGPUTextureFormat_RG8Unorm:
    case WGPUTextureFormat_R16Float:
    case WGPUTextureFormat_R16Uint:
      return 2;
    case WGPUTextureFormat_RGBA8Unorm:
    case WGPUTextureFormat_RGBA8UnormSrgb:
    case WGPUTextureFormat_BGRA8Unorm:
    case WGPUTextureFormat_BGRA8UnormSrgb:
    case WGPUTextureFormat_RGBA8Uint:
    case WGPUTextureFormat_RG16Float:
    case WGPUTextureFormat_R32Float:
    case WGPUTextureFormat_R32Uint:
    case WGPUTextureFormat_R32Sint:
    case WGPUTextureFormat_Depth32Float:
      return 4;
    case WGPUTextureFormat_RGBA16Float:
    case WGPUTextureFormat_RGBA16Uint:
    case WGPUTextureFormat_RG32Float:
    case WGPUTextureFormat_RG32Uint:
      return 8;
    case WGPUTextureFormat_RGBA32Float:
    case WGPUTextureFormat_RGBA32Uint:
    case WGPUTextureFormat_RGBA32Sint:
      return 16;
    default:
      return 0;
  }
}

uint32_t mipLevelCount(uint32_t width, uint32_t height)
{
  uint32_t n = 1;
  for (uint32_t size = width > height ? width : height; size > 1; size >>= 1) {
    n++;
  }
  return n;
}

TextureRegion TextureRegion::resolved() const
{
  TextureRegion r = *this;
  const uint32_t w = wgpuTextureGetWidth(texture) >> mip;
  const uint32_t h = wgpuTextureGetHeight(texture) >> mip;
  if (r.width == 0) {
    r.width = (w > 1 ? w : 1) - x;
  }
  if (r.height == 0) {
    r.height = (h > 1 ? h : 1) - y;
  }
  return r;
}

Status uploadTexture(Device &device, const TextureRegion &region, const void *data, size_t bytes)
{
  const TextureRegion r = region.resolved();
  const uint32_t texel = bytesPerTexel(wgpuTextureGetFormat(r.texture));
  if (texel == 0) {
    return Status::error(StatusCode::Unsupported, "uploading: a texture format this code doesn't handle");
  }
  const size_t want = size_t(r.width) * r.height * texel;
  if (bytes != want) {
    char buf[128];
    snprintf(buf, sizeof(buf), "uploading: %zu bytes for a %ux%u region of %u-byte texels (%zu)", bytes, r.width,
             r.height, texel, want);
    return Status::error(StatusCode::InvalidArgument, buf);
  }
  WGPUTexelCopyTextureInfo dst = WGPU_TEXEL_COPY_TEXTURE_INFO_INIT;
  dst.texture = r.texture;
  dst.mipLevel = r.mip;
  dst.origin = {r.x, r.y, r.layer};
  dst.aspect = r.aspect;
  WGPUTexelCopyBufferLayout layout = WGPU_TEXEL_COPY_BUFFER_LAYOUT_INIT;
  layout.bytesPerRow = r.width * texel;
  layout.rowsPerImage = r.height;
  const WGPUExtent3D size = {r.width, r.height, 1};
  device.pushErrorScopes();
  wgpuQueueWriteTexture(device.queue(), &dst, data, bytes, &layout, &size);
  return device.popErrorScopes("uploading a texture");
}

MipGenerator::~MipGenerator()
{
  for (const ForFormat &f : pipelines_) {
    wgpuRenderPipelineRelease(f.pipeline);
  }
  if (module_) {
    wgpuShaderModuleRelease(module_);
  }
}

Status MipGenerator::init(ShaderCompiler &compiler)
{
  const EmbeddedFile *file = embedded::gpu_shaders.find("mips.slang");
  if (file == nullptr) {
    return Status::error(StatusCode::NotFound, "mips.slang isn't embedded");
  }
  Result<CompiledProgram> program = compiler.compileSource("forgedcc_mips", file->text(), {"mipVertex", "mipFragment"});
  if (!program.ok()) {
    return program.status();
  }
  Status s = layout_.init(device_,
                          {textureEntry(0, 0, WGPUTextureViewDimension_2D, WGPUTextureSampleType_UnfilterableFloat,
                                        WGPUShaderStage_Fragment)},
                          "mips");
  if (s.ok()) {
    s = layout_.check(program.value());
  }
  if (!s.ok()) {
    return s;
  }
  Result<WGPUShaderModule> m = createModule(device_, program.value().wgsl, nullptr, "mips");
  if (!m.ok()) {
    return m.status();
  }
  module_ = m.value();
  return Status();
}

Result<WGPURenderPipeline> MipGenerator::pipelineFor(WGPUTextureFormat format)
{
  for (const ForFormat &f : pipelines_) {
    if (f.format == format) {
      return f.pipeline;
    }
  }
  Result<WGPURenderPipeline> p = createRenderPipeline(device_, module_, layout_.pipelineLayout(), "mipVertex",
                                                      "mipFragment", format, WGPUTextureFormat_Undefined);
  if (p.ok()) {
    pipelines_.append(ForFormat{format, p.value()});
  }
  return p;
}

Status MipGenerator::generate(WGPUCommandEncoder encoder, WGPUTexture texture)
{
  if (module_ == nullptr) {
    return Status::error(StatusCode::InvalidArgument, "MipGenerator::init wasn't called");
  }
  const WGPUTextureUsage need = WGPUTextureUsage(WGPUTextureUsage_TextureBinding | WGPUTextureUsage_RenderAttachment);
  if (wgpuTextureGetDimension(texture) != WGPUTextureDimension_2D || (wgpuTextureGetUsage(texture) & need) != need) {
    return Status::error(StatusCode::InvalidArgument,
                         "mips need a 2D texture with the usages TextureBinding and RenderAttachment");
  }
  const WGPUTextureFormat format = wgpuTextureGetFormat(texture);
  Result<WGPURenderPipeline> pipeline = pipelineFor(format);
  if (!pipeline.ok()) {
    return pipeline.status();
  }
  const uint32_t levels = wgpuTextureGetMipLevelCount(texture);
  const uint32_t layers = wgpuTextureGetDepthOrArrayLayers(texture);
  device_.pushErrorScopes();
  for (uint32_t layer = 0; layer < layers; layer++) {
    for (uint32_t level = 1; level < levels; level++) {
      WGPUTextureViewDescriptor vd = WGPU_TEXTURE_VIEW_DESCRIPTOR_INIT;
      vd.format = format;
      vd.dimension = WGPUTextureViewDimension_2D;
      vd.baseMipLevel = level - 1;
      vd.mipLevelCount = 1;
      vd.baseArrayLayer = layer;
      vd.arrayLayerCount = 1;
      WGPUTextureView source = wgpuTextureCreateView(texture, &vd);
      vd.baseMipLevel = level;
      WGPUTextureView target = wgpuTextureCreateView(texture, &vd);

      WGPUBindGroupEntry entry = WGPU_BIND_GROUP_ENTRY_INIT;
      entry.binding = 0;
      entry.textureView = source;
      WGPUBindGroupDescriptor bd = WGPU_BIND_GROUP_DESCRIPTOR_INIT;
      bd.layout = layout_.group(0);
      bd.entryCount = 1;
      bd.entries = &entry;
      WGPUBindGroup group = wgpuDeviceCreateBindGroup(device_.device(), &bd);

      WGPURenderPassColorAttachment color = WGPU_RENDER_PASS_COLOR_ATTACHMENT_INIT;
      color.view = target;
      color.loadOp = WGPULoadOp_Clear;
      color.storeOp = WGPUStoreOp_Store;
      WGPURenderPassDescriptor pd = WGPU_RENDER_PASS_DESCRIPTOR_INIT;
      pd.label = {"mip level", WGPU_STRLEN};
      pd.colorAttachmentCount = 1;
      pd.colorAttachments = &color;
      WGPURenderPassEncoder pass = wgpuCommandEncoderBeginRenderPass(encoder, &pd);
      wgpuRenderPassEncoderSetPipeline(pass, pipeline.value());
      wgpuRenderPassEncoderSetBindGroup(pass, 0, group, 0, nullptr);
      wgpuRenderPassEncoderDraw(pass, 3, 1, 0, 0);
      wgpuRenderPassEncoderEnd(pass);
      wgpuRenderPassEncoderRelease(pass);
      wgpuBindGroupRelease(group);
      wgpuTextureViewRelease(target);
      wgpuTextureViewRelease(source);
    }
  }
  return device_.popErrorScopes("making mips");
}

} // namespace forgedcc::gpu
