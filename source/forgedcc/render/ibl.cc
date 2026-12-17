#include "forgedcc/render/ibl.h"

#include "forgedcc/gpu/pipelines.h"

#include <cstdio>

namespace forgedcc::render {

using coredcc::Result;
using coredcc::Status;
using coredcc::StatusCode;
using litestl::util::Vector;

namespace {

constexpr WGPUTextureFormat kFormat = WGPUTextureFormat_RGBA16Float;

/* IblParams in sampling.slang. */
struct GpuIbl {
  float settings[4];
};

template <typename T> void release(T &handle, void (*fn)(T))
{
  if (handle != nullptr) {
    fn(handle);
    handle = nullptr;
  }
}

void destroyTexture(WGPUTexture &t)
{
  if (t != nullptr) {
    wgpuTextureDestroy(t);
    wgpuTextureRelease(t);
    t = nullptr;
  }
}

bool powerOfTwo(uint32_t v)
{
  return v != 0 && (v & (v - 1)) == 0;
}

WGPUTexture makeCube(gpu::Device &device, const char *label, uint32_t size, uint32_t levels, WGPUTextureUsage usage)
{
  WGPUTextureDescriptor td = WGPU_TEXTURE_DESCRIPTOR_INIT;
  td.label = {label, WGPU_STRLEN};
  td.size = {size, size, 6};
  td.mipLevelCount = levels;
  td.format = kFormat;
  td.usage = usage;
  return wgpuDeviceCreateTexture(device.device(), &td);
}

/* The six faces of @p cube, as a cube or as a 2D array, from @p baseMip on. */
WGPUTextureView faces(WGPUTexture cube, WGPUTextureViewDimension dimension, uint32_t baseMip, uint32_t mipCount)
{
  WGPUTextureViewDescriptor vd = WGPU_TEXTURE_VIEW_DESCRIPTOR_INIT;
  vd.format = kFormat;
  vd.dimension = dimension;
  vd.baseMipLevel = baseMip;
  vd.mipLevelCount = mipCount;
  vd.baseArrayLayer = 0;
  vd.arrayLayerCount = 6;
  return wgpuTextureCreateView(cube, &vd);
}

WGPUBuffer makeParams(gpu::Device &device, const GpuIbl &params)
{
  WGPUBufferDescriptor bd = WGPU_BUFFER_DESCRIPTOR_INIT;
  bd.label = {"ibl params", WGPU_STRLEN};
  bd.size = sizeof(GpuIbl);
  bd.usage = WGPUBufferUsage(WGPUBufferUsage_Uniform | WGPUBufferUsage_CopyDst);
  WGPUBuffer b = wgpuDeviceCreateBuffer(device.device(), &bd);
  wgpuQueueWriteBuffer(device.queue(), b, 0, &params, sizeof(params));
  return b;
}

/* One compute dispatch over the six faces of a level @p size square, with group 0 made of @p entries. */
void dispatch(gpu::Device &device, WGPUCommandEncoder enc, const char *label, WGPUComputePipeline pipeline,
              WGPUBindGroupLayout layout, WGPUTextureView source, WGPUSampler sampler, WGPUTextureView target,
              WGPUBuffer params, uint32_t size)
{
  WGPUBindGroupEntry entries[4];
  for (uint32_t i = 0; i < 4; i++) {
    entries[i] = WGPU_BIND_GROUP_ENTRY_INIT;
    entries[i].binding = i;
  }
  entries[0].textureView = source;
  entries[1].sampler = sampler;
  entries[2].textureView = target;
  entries[3].buffer = params;
  WGPUBindGroupDescriptor bd = WGPU_BIND_GROUP_DESCRIPTOR_INIT;
  bd.label = {label, WGPU_STRLEN};
  bd.layout = layout;
  bd.entryCount = 4;
  bd.entries = entries;
  WGPUBindGroup group = wgpuDeviceCreateBindGroup(device.device(), &bd);
  WGPUComputePassDescriptor pd = WGPU_COMPUTE_PASS_DESCRIPTOR_INIT;
  pd.label = {label, WGPU_STRLEN};
  WGPUComputePassEncoder pass = wgpuCommandEncoderBeginComputePass(enc, &pd);
  wgpuComputePassEncoderSetPipeline(pass, pipeline);
  wgpuComputePassEncoderSetBindGroup(pass, 0, group, 0, nullptr);
  wgpuComputePassEncoderDispatchWorkgroups(pass, (size + 7) / 8, (size + 7) / 8, 6);
  wgpuComputePassEncoderEnd(pass);
  wgpuComputePassEncoderRelease(pass);
  wgpuBindGroupRelease(group);
}

} // namespace

EnvironmentLighting::EnvironmentLighting(gpu::Device &device) : device_(device), mips_(device) {}

EnvironmentLighting::~EnvironmentLighting()
{
  release();
  ::forgedcc::render::release(equirectPipeline_, wgpuComputePipelineRelease);
  ::forgedcc::render::release(prefilterPipeline_, wgpuComputePipelineRelease);
  ::forgedcc::render::release(equirectModule_, wgpuShaderModuleRelease);
  ::forgedcc::render::release(prefilterModule_, wgpuShaderModuleRelease);
  ::forgedcc::render::release(equirectSampler_, wgpuSamplerRelease);
  ::forgedcc::render::release(cubeSampler_, wgpuSamplerRelease);
  ::forgedcc::render::release(blackView_, wgpuTextureViewRelease);
  destroyTexture(black_);
}

void EnvironmentLighting::release()
{
  ::forgedcc::render::release(environmentView_, wgpuTextureViewRelease);
  ::forgedcc::render::release(specularView_, wgpuTextureViewRelease);
  destroyTexture(environment_);
  destroyTexture(specular_);
  specularLevels_ = 0;
  key_ = 0;
  built_ = false;
}

Status EnvironmentLighting::init(gpu::ShaderCompiler &compiler)
{
  using namespace gpu;
  Status s = mips_.init(compiler);
  if (s.ok()) {
    s = equirectLayout_.init(
        device_,
        {textureEntry(0, 0, WGPUTextureViewDimension_2D, WGPUTextureSampleType_Float, WGPUShaderStage_Compute),
         samplerEntry(0, 1, WGPUSamplerBindingType_Filtering, WGPUShaderStage_Compute),
         storageTextureEntry(0, 2, kFormat, WGPUStorageTextureAccess_WriteOnly, WGPUTextureViewDimension_2DArray),
         uniformEntry(0, 3, WGPUShaderStage_Compute, sizeof(GpuIbl))},
        "equirect");
  }
  if (s.ok()) {
    s = prefilterLayout_.init(
        device_,
        {textureEntry(0, 0, WGPUTextureViewDimension_Cube, WGPUTextureSampleType_Float, WGPUShaderStage_Compute),
         samplerEntry(0, 1, WGPUSamplerBindingType_Filtering, WGPUShaderStage_Compute),
         storageTextureEntry(0, 2, kFormat, WGPUStorageTextureAccess_WriteOnly, WGPUTextureViewDimension_2DArray),
         uniformEntry(0, 3, WGPUShaderStage_Compute, sizeof(GpuIbl))},
        "prefilter");
  }
  if (s.ok()) {
    s = compileForLayout(device_, compiler, "equirect", {"equirectToCube"}, equirectLayout_, &equirectModule_);
  }
  if (s.ok()) {
    s = compileForLayout(device_, compiler, "prefilter", {"prefilterCube"}, prefilterLayout_, &prefilterModule_);
  }
  if (!s.ok()) {
    return s;
  }
  Result<WGPUComputePipeline> p =
      createComputePipeline(device_, equirectModule_, equirectLayout_.pipelineLayout(), "equirectToCube");
  if (!p.ok()) {
    return p.status();
  }
  equirectPipeline_ = p.value();
  p = createComputePipeline(device_, prefilterModule_, prefilterLayout_.pipelineLayout(), "prefilterCube");
  if (!p.ok()) {
    return p.status();
  }
  prefilterPipeline_ = p.value();

  device_.pushErrorScopes();
  WGPUSamplerDescriptor sd = WGPU_SAMPLER_DESCRIPTOR_INIT;
  sd.label = {"equirect", WGPU_STRLEN};
  sd.addressModeU = WGPUAddressMode_Repeat;
  sd.magFilter = WGPUFilterMode_Linear;
  sd.minFilter = WGPUFilterMode_Linear;
  equirectSampler_ = wgpuDeviceCreateSampler(device_.device(), &sd);
  sd.label = {"cube", WGPU_STRLEN};
  sd.addressModeU = WGPUAddressMode_ClampToEdge;
  sd.mipmapFilter = WGPUMipmapFilterMode_Linear;
  cubeSampler_ = wgpuDeviceCreateSampler(device_.device(), &sd);
  /* New textures read as zero: black. */
  WGPUTextureDescriptor td = WGPU_TEXTURE_DESCRIPTOR_INIT;
  td.label = {"black cube", WGPU_STRLEN};
  td.size = {1, 1, 6};
  td.format = kFormat;
  td.usage = WGPUTextureUsage_TextureBinding;
  black_ = wgpuDeviceCreateTexture(device_.device(), &td);
  WGPUTextureViewDescriptor vd = WGPU_TEXTURE_VIEW_DESCRIPTOR_INIT;
  vd.dimension = WGPUTextureViewDimension_Cube;
  blackView_ = wgpuTextureCreateView(black_, &vd);
  return device_.popErrorScopes("the environment's samplers and black cube");
}

Status EnvironmentLighting::update(const Environment &e, uint32_t environmentSize, uint32_t specularSize,
                                   bool *changed)
{
  *changed = false;
  const uint32_t maxSize = device_.limits().maxTextureDimension2D;
  for (uint32_t size : {environmentSize, specularSize}) {
    if (!powerOfTwo(size) || size < 8 || size > maxSize) {
      char buf[128];
      snprintf(buf, sizeof(buf), "a cube of %u texels a face: it must be a power of two from 8 to %u", size, maxSize);
      return Status::error(StatusCode::InvalidArgument, buf);
    }
  }
  const uint64_t key = (environmentHash(e) ^ (uint64_t(environmentSize) << 32 | specularSize)) * 0x100000001b3ull;
  if (ready() && key == key_) {
    return Status();
  }
  PreparedEnvironment prepared;
  Status s = prepareEnvironment(e, maxSize, &prepared);
  if (!s.ok()) {
    return s;
  }
  release();
  s = record(prepared, environmentSize, specularSize);
  if (!s.ok()) {
    release();
    return s;
  }
  key_ = key;
  sh_ = prepared.sh;
  built_ = true;
  builds_++;
  *changed = true;
  return Status();
}

Status EnvironmentLighting::record(const PreparedEnvironment &prepared, uint32_t environmentSize,
                                   uint32_t specularSize)
{
  device_.pushErrorScopes();
  WGPUTextureDescriptor td = WGPU_TEXTURE_DESCRIPTOR_INIT;
  td.label = {"environment image", WGPU_STRLEN};
  td.size = {prepared.width, prepared.height, 1};
  td.format = kFormat;
  td.usage = WGPUTextureUsage(WGPUTextureUsage_TextureBinding | WGPUTextureUsage_CopyDst);
  WGPUTexture image = wgpuDeviceCreateTexture(device_.device(), &td);
  gpu::TextureRegion region;
  region.texture = image;
  Status s = gpu::uploadTexture(device_, region, prepared.rgba.data(), prepared.rgba.size() * sizeof(uint16_t));

  const uint32_t environmentLevels = gpu::mipLevelCount(environmentSize, environmentSize);
  const uint32_t specularChain = gpu::mipLevelCount(specularSize, specularSize);
  specularLevels_ = specularChain < kSpecularLevels ? specularChain : kSpecularLevels;
  environment_ = makeCube(device_, "environment cube", environmentSize, environmentLevels,
                          WGPUTextureUsage(WGPUTextureUsage_TextureBinding | WGPUTextureUsage_StorageBinding |
                                           WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_CopySrc));
  specular_ = makeCube(device_, "prefiltered cube", specularSize, specularLevels_,
                       WGPUTextureUsage(WGPUTextureUsage_TextureBinding | WGPUTextureUsage_StorageBinding |
                                        WGPUTextureUsage_CopySrc));
  environmentView_ = faces(environment_, WGPUTextureViewDimension_Cube, 0, environmentLevels);
  specularView_ = faces(specular_, WGPUTextureViewDimension_Cube, 0, specularLevels_);

  Vector<WGPUBuffer> params;
  WGPUCommandEncoder enc = wgpuDeviceCreateCommandEncoder(device_.device(), nullptr);
  /* Level 0 of the environment cube from the image, then its mips. */
  WGPUTextureView imageView = wgpuTextureCreateView(image, nullptr);
  WGPUTextureView level0 = faces(environment_, WGPUTextureViewDimension_2DArray, 0, 1);
  params.append(makeParams(device_, {{float(environmentSize), 0.0f, 0.0f, 0.0f}}));
  dispatch(device_, enc, "equirect to cube", equirectPipeline_, equirectLayout_.group(0), imageView, equirectSampler_,
           level0, params.last(), environmentSize);
  wgpuTextureViewRelease(level0);
  wgpuTextureViewRelease(imageView);
  if (s.ok()) {
    s = mips_.generate(enc, environment_);
  }
  /* Each prefiltered level from the whole environment cube. */
  for (uint32_t level = 0; level < specularLevels_; level++) {
    const uint32_t size = specularSize >> level;
    const float roughness = specularLevels_ > 1 ? float(level) / float(specularLevels_ - 1) : 0.0f;
    params.append(
        makeParams(device_, {{float(size), roughness, float(environmentSize), float(kPrefilterSamples)}}));
    WGPUTextureView target = faces(specular_, WGPUTextureViewDimension_2DArray, level, 1);
    dispatch(device_, enc, "prefilter", prefilterPipeline_, prefilterLayout_.group(0), environmentView_, cubeSampler_,
             target, params.last(), size);
    wgpuTextureViewRelease(target);
  }
  WGPUCommandBuffer cmd = wgpuCommandEncoderFinish(enc, nullptr);
  wgpuQueueSubmit(device_.queue(), 1, &cmd);
  wgpuCommandBufferRelease(cmd);
  wgpuCommandEncoderRelease(enc);
  /* Destroying waits for the submitted work that uses them. */
  for (WGPUBuffer &b : params) {
    wgpuBufferDestroy(b);
    wgpuBufferRelease(b);
  }
  destroyTexture(image);
  const Status scope = device_.popErrorScopes("the environment's cubes");
  return s.ok() ? scope : s;
}

} // namespace forgedcc::render
