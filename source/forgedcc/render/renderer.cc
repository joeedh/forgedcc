#include "forgedcc/render/renderer.h"

#include "forgedcc/gpu/embedded_files.h"
#include "forgedcc/render/gpu_data.h"
#include "forgedcc/render/view.h"

#include <cstdio>

FORGEDCC_EMBEDDED_FILES(render_shaders)

namespace forgedcc::render {

using coredcc::Result;
using coredcc::Status;
using coredcc::StatusCode;
using litestl::util::string;
using litestl::util::Vector;

namespace {

constexpr uint32_t kLutSize = 128;
constexpr WGPUTextureFormat kHdrFormat = WGPUTextureFormat_RGBA16Float;
constexpr WGPUTextureFormat kDepthFormat = WGPUTextureFormat_Depth32Float;
constexpr WGPUTextureFormat kDisplayFormat = WGPUTextureFormat_RGBA8Unorm;
constexpr WGPUTextureFormat kLinearDepthFormat = WGPUTextureFormat_R32Float;
constexpr WGPUTextureFormat kIdFormat = WGPUTextureFormat_R32Uint;
/* The shadow pass's bias, away from the sun (reversed depth, so negative): the 3×3 filter with
 * bilinear taps compares a point with the map up to 2 texels away, so a surface needs 2 texels of
 * its own slope, and some to spare. */
constexpr int32_t kShadowDepthBias = -16;
constexpr float kShadowSlopeBias = -3.0f;
/* Up to five outputs are read back in one frame. */
constexpr int kReadbackSlots = 5;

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

void destroyBuffer(WGPUBuffer &b)
{
  if (b != nullptr) {
    wgpuBufferDestroy(b);
    wgpuBufferRelease(b);
    b = nullptr;
  }
}

WGPUTexture makeTexture(gpu::Device &device, const char *label, uint32_t width, uint32_t height,
                        WGPUTextureFormat format, WGPUTextureUsage usage, uint32_t samples = 1)
{
  WGPUTextureDescriptor td = WGPU_TEXTURE_DESCRIPTOR_INIT;
  td.label = {label, WGPU_STRLEN};
  td.size = {width, height, 1};
  td.format = format;
  td.usage = usage;
  td.sampleCount = samples;
  return wgpuDeviceCreateTexture(device.device(), &td);
}

WGPUBuffer makeUniform(gpu::Device &device, const char *label, uint64_t size)
{
  WGPUBufferDescriptor bd = WGPU_BUFFER_DESCRIPTOR_INIT;
  bd.label = {label, WGPU_STRLEN};
  bd.size = size;
  bd.usage = WGPUBufferUsage(WGPUBufferUsage_Uniform | WGPUBufferUsage_CopyDst);
  return wgpuDeviceCreateBuffer(device.device(), &bd);
}

WGPUBindGroupEntry bufferEntry(uint32_t binding, WGPUBuffer buffer)
{
  WGPUBindGroupEntry e = WGPU_BIND_GROUP_ENTRY_INIT;
  e.binding = binding;
  e.buffer = buffer;
  return e;
}

WGPUBindGroupEntry viewEntry(uint32_t binding, WGPUTextureView view)
{
  WGPUBindGroupEntry e = WGPU_BIND_GROUP_ENTRY_INIT;
  e.binding = binding;
  e.textureView = view;
  return e;
}

WGPUBindGroupEntry samplerBinding(uint32_t binding, WGPUSampler sampler)
{
  WGPUBindGroupEntry e = WGPU_BIND_GROUP_ENTRY_INIT;
  e.binding = binding;
  e.sampler = sampler;
  return e;
}

WGPUBindGroup makeGroup(gpu::Device &device, const char *label, WGPUBindGroupLayout layout,
                        const Vector<WGPUBindGroupEntry> &entries)
{
  WGPUBindGroupDescriptor d = WGPU_BIND_GROUP_DESCRIPTOR_INIT;
  d.label = {label, WGPU_STRLEN};
  d.layout = layout;
  d.entryCount = entries.size();
  d.entries = entries.size() > 0 ? entries.data() : nullptr;
  return wgpuDeviceCreateBindGroup(device.device(), &d);
}

} // namespace

Renderer::Renderer(gpu::Device &device)
    : device_(device), pipelines_(device), ring_(device, kReadbackSlots), environment_(device)
{
}

Renderer::~Renderer()
{
  releaseTargets();
  release(viewGroup_, wgpuBindGroupRelease);
  release(shadowViewGroup_, wgpuBindGroupRelease);
  release(materialGroup_, wgpuBindGroupRelease);
  release(shadowMapView_, wgpuTextureViewRelease);
  release(noShadowView_, wgpuTextureViewRelease);
  destroyTexture(shadowMap_);
  destroyTexture(noShadow_);
  release(shadowSampler_, wgpuSamplerRelease);
  destroyBuffer(shadowViewBuffer_);
  release(lutView_, wgpuTextureViewRelease);
  destroyTexture(lut_);
  release(linearClamp_, wgpuSamplerRelease);
  destroyBuffer(viewBuffer_);
  destroyBuffer(postBuffer_);
  release(meshModule_, wgpuShaderModuleRelease);
  release(postModule_, wgpuShaderModuleRelease);
  release(iblModule_, wgpuShaderModuleRelease);
}

Status Renderer::init()
{
  Status s = compiler_.init();
  if (s.ok()) {
    s = compiler_.newSession(Vector<const gpu::EmbeddedFiles *>({&embedded::render_shaders}));
  }
  if (!s.ok()) {
    return s;
  }

  using namespace gpu;
  s = mainLayout_.init(device_,
                       {uniformEntry(0, 0, kVertexFragment, sizeof(GpuView)),
                        textureEntry(0, 1, WGPUTextureViewDimension_2D),
                        samplerEntry(0, 2),
                        textureEntry(0, 3, WGPUTextureViewDimension_2D, WGPUTextureSampleType_Depth),
                        samplerEntry(0, 4, WGPUSamplerBindingType_Comparison),
                        textureEntry(0, 5, WGPUTextureViewDimension_Cube),
                        textureEntry(0, 6, WGPUTextureViewDimension_Cube),
                        storageBufferEntry(2, 0, true)},
                       "main");
  if (s.ok()) {
    s = postLayout_.init(device_,
                         {textureEntry(0, 0, WGPUTextureViewDimension_2D, WGPUTextureSampleType_UnfilterableFloat,
                                       WGPUShaderStage_Fragment),
                          uniformEntry(0, 1, WGPUShaderStage_Fragment, sizeof(GpuPost))},
                         "post");
  }
  if (s.ok()) {
    s = lutLayout_.init(device_,
                        {storageTextureEntry(0, 0, kHdrFormat, WGPUStorageTextureAccess_WriteOnly,
                                             WGPUTextureViewDimension_2D)},
                        "lut");
  }
  if (s.ok()) {
    s = compileForLayout(device_, compiler_, "mesh",
                         {"meshVertex", "prepassFragment", "mainFragment", "skyVertex", "skyFragment"}, mainLayout_,
                         &meshModule_);
  }
  if (s.ok()) {
    s = compileForLayout(device_, compiler_, "post", {"fullscreenVertex", "toneMapFragment"}, postLayout_,
                         &postModule_);
  }
  if (s.ok()) {
    s = compileForLayout(device_, compiler_, "ibl", {"brdfLutCompute"}, lutLayout_, &iblModule_);
  }
  if (s.ok()) {
    s = environment_.init(compiler_);
  }
  if (!s.ok()) {
    return s;
  }

  device_.pushErrorScopes();
  WGPUSamplerDescriptor sd = WGPU_SAMPLER_DESCRIPTOR_INIT;
  sd.label = {"linear clamp", WGPU_STRLEN};
  sd.magFilter = WGPUFilterMode_Linear;
  sd.minFilter = WGPUFilterMode_Linear;
  sd.mipmapFilter = WGPUMipmapFilterMode_Linear; /* between the prefiltered cube's levels */
  linearClamp_ = wgpuDeviceCreateSampler(device_.device(), &sd);
  sd.mipmapFilter = WGPUMipmapFilterMode_Nearest;
  /* A tap passes where the point's depth is at least the map's: as near the sun, or nearer. */
  sd.label = {"shadow comparison", WGPU_STRLEN};
  sd.compare = WGPUCompareFunction_GreaterEqual;
  shadowSampler_ = wgpuDeviceCreateSampler(device_.device(), &sd);
  viewBuffer_ = makeUniform(device_, "view", sizeof(GpuView));
  shadowViewBuffer_ = makeUniform(device_, "shadow view", sizeof(GpuView));
  noShadow_ = makeTexture(device_, "no shadow", 1, 1, kDepthFormat,
                          WGPUTextureUsage(WGPUTextureUsage_TextureBinding | WGPUTextureUsage_RenderAttachment));
  noShadowView_ = wgpuTextureCreateView(noShadow_, nullptr);
  postBuffer_ = makeUniform(device_, "post", sizeof(GpuPost));
  s = device_.popErrorScopes("the renderer's sampler and buffers");
  if (s.ok()) {
    s = makeLut();
  }
  if (!s.ok()) {
    return s;
  }
  makePipelines();

  device_.pushErrorScopes();
  materialGroup_ = makeGroup(device_, "fixed material", mainLayout_.group(1), {});
  return device_.popErrorScopes("the renderer's bind groups");
}

Status Renderer::makeViewGroups()
{
  release(viewGroup_, wgpuBindGroupRelease);
  release(shadowViewGroup_, wgpuBindGroupRelease);
  device_.pushErrorScopes();
  const WGPUTextureView specular = environment_.specularView(), sky = environment_.environmentView();
  viewGroup_ = makeGroup(device_, "view", mainLayout_.group(0),
                         {bufferEntry(0, viewBuffer_), viewEntry(1, lutView_), samplerBinding(2, linearClamp_),
                          viewEntry(3, shadowMapView_), samplerBinding(4, shadowSampler_), viewEntry(5, specular),
                          viewEntry(6, sky)});
  shadowViewGroup_ = makeGroup(device_, "shadow view", mainLayout_.group(0),
                               {bufferEntry(0, shadowViewBuffer_), viewEntry(1, lutView_), samplerBinding(2, linearClamp_),
                                viewEntry(3, noShadowView_), samplerBinding(4, shadowSampler_), viewEntry(5, specular),
                                viewEntry(6, sky)});
  Status s = device_.popErrorScopes("the view's bind groups");
  viewGroupsStale_ = !s.ok();
  return s;
}

Status Renderer::makeShadowMap(uint32_t size)
{
  if (size == shadowMapSize_) {
    return Status();
  }
  release(viewGroup_, wgpuBindGroupRelease);
  release(shadowMapView_, wgpuTextureViewRelease);
  destroyTexture(shadowMap_);
  shadowMapSize_ = 0;
  viewGroupsStale_ = true;
  device_.pushErrorScopes();
  shadowMap_ = makeTexture(device_, "shadow map", size, size, kDepthFormat,
                           WGPUTextureUsage(WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_TextureBinding));
  shadowMapView_ = wgpuTextureCreateView(shadowMap_, nullptr);
  Status s = device_.popErrorScopes("the shadow map");
  if (s.ok()) {
    shadowMapSize_ = size;
  }
  return s;
}

Status Renderer::makeLut()
{
  device_.pushErrorScopes();
  lut_ = makeTexture(device_, "brdf lut", kLutSize, kLutSize, kHdrFormat,
                     WGPUTextureUsage(WGPUTextureUsage_StorageBinding | WGPUTextureUsage_TextureBinding |
                                      WGPUTextureUsage_CopySrc));
  lutView_ = wgpuTextureCreateView(lut_, nullptr);
  Result<WGPUComputePipeline> p =
      gpu::createComputePipeline(device_, iblModule_, lutLayout_.pipelineLayout(), "brdfLutCompute");
  if (!p.ok()) {
    device_.popErrorScopes("the lookup table").ignore();
    return p.status();
  }
  WGPUBindGroup group = makeGroup(device_, "lut", lutLayout_.group(0), {viewEntry(0, lutView_)});
  WGPUCommandEncoder enc = wgpuDeviceCreateCommandEncoder(device_.device(), nullptr);
  WGPUComputePassEncoder pass = wgpuCommandEncoderBeginComputePass(enc, nullptr);
  wgpuComputePassEncoderSetPipeline(pass, p.value());
  wgpuComputePassEncoderSetBindGroup(pass, 0, group, 0, nullptr);
  wgpuComputePassEncoderDispatchWorkgroups(pass, kLutSize / 8, kLutSize / 8, 1);
  wgpuComputePassEncoderEnd(pass);
  wgpuComputePassEncoderRelease(pass);
  WGPUCommandBuffer cmd = wgpuCommandEncoderFinish(enc, nullptr);
  wgpuQueueSubmit(device_.queue(), 1, &cmd);
  wgpuCommandBufferRelease(cmd);
  wgpuCommandEncoderRelease(enc);
  wgpuBindGroupRelease(group);
  wgpuComputePipelineRelease(p.value());
  return device_.popErrorScopes("the lookup table");
}

void Renderer::makePipelines()
{
  WGPUVertexAttribute attributes[2];
  WGPUVertexBufferLayout buffers[2];
  for (uint32_t i = 0; i < 2; i++) {
    attributes[i] = WGPU_VERTEX_ATTRIBUTE_INIT;
    attributes[i].format = WGPUVertexFormat_Float32x3;
    attributes[i].offset = 0;
    attributes[i].shaderLocation = i;
    buffers[i] = WGPU_VERTEX_BUFFER_LAYOUT_INIT;
    buffers[i].stepMode = WGPUVertexStepMode_Vertex;
    buffers[i].arrayStride = 12;
    buffers[i].attributeCount = 1;
    buffers[i].attributes = &attributes[i];
  }
  WGPURenderPipelineDescriptor desc = WGPU_RENDER_PIPELINE_DESCRIPTOR_INIT;
  desc.label = {"prepass", WGPU_STRLEN};
  desc.layout = mainLayout_.pipelineLayout();
  desc.vertex.module = meshModule_;
  desc.vertex.entryPoint = {"meshVertex", WGPU_STRLEN};
  desc.vertex.bufferCount = 2;
  desc.vertex.buffers = buffers;
  desc.primitive.topology = WGPUPrimitiveTopology_TriangleList;
  desc.primitive.frontFace = WGPUFrontFace_CCW;
  desc.primitive.cullMode = WGPUCullMode_Back;
  WGPUDepthStencilState depth = WGPU_DEPTH_STENCIL_STATE_INIT;
  depth.format = kDepthFormat;
  depth.depthWriteEnabled = WGPUOptionalBool_True;
  depth.depthCompare = WGPUCompareFunction_Greater;
  WGPUDepthStencilState shadowDepth = depth;
  shadowDepth.depthBias = kShadowDepthBias;
  shadowDepth.depthBiasSlopeScale = kShadowSlopeBias;
  desc.label = {"shadow", WGPU_STRLEN};
  desc.depthStencil = &shadowDepth;
  desc.primitive.cullMode = WGPUCullMode_None; /* open meshes cast too */
  desc.fragment = nullptr;
  shadowPipeline_ = pipelines_.addRender(desc);

  desc.label = {"prepass", WGPU_STRLEN};
  desc.depthStencil = &depth;
  desc.primitive.cullMode = WGPUCullMode_Back;

  WGPUColorTargetState prepassTargets[3] = {WGPU_COLOR_TARGET_STATE_INIT, WGPU_COLOR_TARGET_STATE_INIT,
                                            WGPU_COLOR_TARGET_STATE_INIT};
  prepassTargets[0].format = kLinearDepthFormat;
  prepassTargets[1].format = kHdrFormat;
  prepassTargets[2].format = kIdFormat;
  WGPUFragmentState frag = WGPU_FRAGMENT_STATE_INIT;
  frag.module = meshModule_;
  frag.entryPoint = {"prepassFragment", WGPU_STRLEN};
  frag.targetCount = 3;
  frag.targets = prepassTargets;
  desc.fragment = &frag;
  prepassPipeline_ = pipelines_.addRender(desc);

  WGPUColorTargetState color = WGPU_COLOR_TARGET_STATE_INIT;
  color.format = kHdrFormat;
  desc.label = {"main", WGPU_STRLEN};
  frag.entryPoint = {"mainFragment", WGPU_STRLEN};
  frag.targetCount = 1;
  frag.targets = &color;
  mainPipeline_ = pipelines_.addRender(desc);
  desc.label = {"main, 4 samples", WGPU_STRLEN};
  desc.multisample.count = 4;
  mainMsaaPipeline_ = pipelines_.addRender(desc);
  desc.multisample.count = 1;

  /* The background: no vertex buffers, and only where the depth is still the far plane's 0. */
  WGPUDepthStencilState skyDepth = depth;
  skyDepth.depthWriteEnabled = WGPUOptionalBool_False;
  skyDepth.depthCompare = WGPUCompareFunction_GreaterEqual;
  desc.label = {"sky", WGPU_STRLEN};
  desc.vertex.entryPoint = {"skyVertex", WGPU_STRLEN};
  desc.vertex.bufferCount = 0;
  desc.vertex.buffers = nullptr;
  desc.primitive.cullMode = WGPUCullMode_None;
  desc.depthStencil = &skyDepth;
  frag.entryPoint = {"skyFragment", WGPU_STRLEN};
  skyPipeline_ = pipelines_.addRender(desc);
  desc.label = {"sky, 4 samples", WGPU_STRLEN};
  desc.multisample.count = 4;
  skyMsaaPipeline_ = pipelines_.addRender(desc);

  WGPURenderPipelineDescriptor post = WGPU_RENDER_PIPELINE_DESCRIPTOR_INIT;
  post.label = {"post", WGPU_STRLEN};
  post.layout = postLayout_.pipelineLayout();
  post.vertex.module = postModule_;
  post.vertex.entryPoint = {"fullscreenVertex", WGPU_STRLEN};
  WGPUColorTargetState targets[2] = {WGPU_COLOR_TARGET_STATE_INIT, WGPU_COLOR_TARGET_STATE_INIT};
  targets[0].format = kHdrFormat;
  targets[1].format = kDisplayFormat;
  WGPUFragmentState postFrag = WGPU_FRAGMENT_STATE_INIT;
  postFrag.module = postModule_;
  postFrag.entryPoint = {"toneMapFragment", WGPU_STRLEN};
  postFrag.targetCount = 2;
  postFrag.targets = targets;
  post.fragment = &postFrag;
  postPipeline_ = pipelines_.addRender(post);
}

Status Renderer::pipelinesReady(double seconds)
{
  Status s = pipelines_.waitAll(seconds);
  if (!s.ok()) {
    return s;
  }
  for (int i : {shadowPipeline_, prepassPipeline_, mainPipeline_, skyPipeline_, mainMsaaPipeline_, skyMsaaPipeline_,
                postPipeline_}) {
    if (pipelines_.state(i) != gpu::PipelineState::Ready) {
      return Status::error(StatusCode::Internal, string("a pipeline failed: ") + pipelines_.error(i));
    }
  }
  return Status();
}

void Renderer::releaseTargets()
{
  Targets &t = targets_;
  release(t.post, wgpuBindGroupRelease);
  release(t.hdrView, wgpuTextureViewRelease);
  release(t.depthView, wgpuTextureViewRelease);
  release(t.toneMappedView, wgpuTextureViewRelease);
  release(t.displayView, wgpuTextureViewRelease);
  release(t.prepassDepthView, wgpuTextureViewRelease);
  release(t.linearDepthView, wgpuTextureViewRelease);
  release(t.normalView, wgpuTextureViewRelease);
  release(t.idView, wgpuTextureViewRelease);
  release(t.msaaColorView, wgpuTextureViewRelease);
  release(t.msaaDepthView, wgpuTextureViewRelease);
  for (WGPUTexture *texture : {&t.hdr, &t.depth, &t.toneMapped, &t.display, &t.prepassDepth, &t.linearDepth,
                               &t.normal, &t.id, &t.msaaColor, &t.msaaDepth}) {
    destroyTexture(*texture);
  }
  t.width = t.height = t.samples = 0;
}

Status Renderer::makeTargets(uint32_t width, uint32_t height, uint32_t samples)
{
  if (targets_.width == width && targets_.height == height && targets_.samples == samples) {
    return Status();
  }
  releaseTargets();
  device_.pushErrorScopes();
  Targets &t = targets_;
  const WGPUTextureUsage attach = WGPUTextureUsage_RenderAttachment;
  const WGPUTextureUsage output = WGPUTextureUsage(attach | WGPUTextureUsage_CopySrc);
  t.hdr = makeTexture(device_, "radiance", width, height, kHdrFormat,
                      WGPUTextureUsage(attach | WGPUTextureUsage_TextureBinding));
  t.depth = makeTexture(device_, "depth", width, height, kDepthFormat, attach);
  t.toneMapped = makeTexture(device_, "tone mapped", width, height, kHdrFormat, output);
  t.display = makeTexture(device_, "display", width, height, kDisplayFormat, output);
  t.prepassDepth = makeTexture(device_, "prepass depth", width, height, kDepthFormat, attach);
  t.linearDepth = makeTexture(device_, "linear depth", width, height, kLinearDepthFormat, output);
  t.normal = makeTexture(device_, "normals", width, height, kHdrFormat, output);
  t.id = makeTexture(device_, "ids", width, height, kIdFormat, output);
  t.hdrView = wgpuTextureCreateView(t.hdr, nullptr);
  t.depthView = wgpuTextureCreateView(t.depth, nullptr);
  t.toneMappedView = wgpuTextureCreateView(t.toneMapped, nullptr);
  t.displayView = wgpuTextureCreateView(t.display, nullptr);
  t.prepassDepthView = wgpuTextureCreateView(t.prepassDepth, nullptr);
  t.linearDepthView = wgpuTextureCreateView(t.linearDepth, nullptr);
  t.normalView = wgpuTextureCreateView(t.normal, nullptr);
  t.idView = wgpuTextureCreateView(t.id, nullptr);
  if (samples > 1) {
    t.msaaColor = makeTexture(device_, "radiance, 4 samples", width, height, kHdrFormat, attach, samples);
    t.msaaDepth = makeTexture(device_, "depth, 4 samples", width, height, kDepthFormat, attach, samples);
    t.msaaColorView = wgpuTextureCreateView(t.msaaColor, nullptr);
    t.msaaDepthView = wgpuTextureCreateView(t.msaaDepth, nullptr);
  }
  t.post = makeGroup(device_, "post", postLayout_.group(0), {viewEntry(0, t.hdrView), bufferEntry(1, postBuffer_)});
  t.width = width;
  t.height = height;
  t.samples = samples;
  return device_.popErrorScopes("the frame's targets");
}

Status Renderer::render(RenderCache &cache, const RenderWorld &world, const FrameSettings &settings, FrameOutputs *out)
{
  Status s = world.validate();
  if (!s.ok()) {
    return s;
  }
  const uint32_t maxSize = device_.limits().maxTextureDimension2D;
  if (settings.width == 0 || settings.height == 0 || settings.width > maxSize || settings.height > maxSize) {
    char buf[128];
    snprintf(buf, sizeof(buf), "a frame of %ux%u: each side goes from 1 to %u", settings.width, settings.height, maxSize);
    return Status::error(StatusCode::InvalidArgument, buf);
  }
  if (settings.shadowMapSize < 16 || settings.shadowMapSize > maxSize) {
    char buf[128];
    snprintf(buf, sizeof(buf), "a shadow map of %u texels: it goes from 16 to %u", settings.shadowMapSize, maxSize);
    return Status::error(StatusCode::InvalidArgument, buf);
  }
  if (settings.samples != 1 && settings.samples != 4) {
    char buf[96];
    snprintf(buf, sizeof(buf), "%u samples a pixel: it must be 1 or 4", settings.samples);
    return Status::error(StatusCode::InvalidArgument, buf);
  }
  s = pipelinesReady(settings.pipelineWaitSeconds);
  if (s.ok()) {
    s = makeTargets(settings.width, settings.height, settings.samples);
  }
  if (s.ok()) {
    s = makeShadowMap(settings.shadowMapSize);
  }
  bool environmentChanged = false;
  if (s.ok()) {
    s = environment_.update(world.lights.environment, settings.environmentSize, settings.specularSize,
                            &environmentChanged);
  }
  if (s.ok() && (environmentChanged || viewGroupsStale_)) {
    s = makeViewGroups();
  }
  if (!s.ok()) {
    return s;
  }

  device_.pushErrorScopes();
  s = cache.sync(world);
  if (!s.ok()) {
    device_.popErrorScopes("the frame").ignore();
    return s;
  }
  const ViewMatrices v = viewMatrices(world.camera, settings.width, settings.height);
  out->shadow = fitShadow(world, v, settings.shadowMapSize);
  GpuView view = makeGpuView(v, world.lights, out->shadow, settings.shadowMapSize);
  storeEnvironment(&view, environment_.irradiance(), world.lights.environment.intensity,
                   environment_.specularLevels());
  wgpuQueueWriteBuffer(device_.queue(), viewBuffer_, 0, &view, sizeof(view));
  if (out->shadow.valid) {
    ViewMatrices fromSun = v;
    fromSun.viewProjection = out->shadow.viewProjection;
    const GpuView sunView = makeGpuView(fromSun, world.lights);
    wgpuQueueWriteBuffer(device_.queue(), shadowViewBuffer_, 0, &sunView, sizeof(sunView));
  }
  GpuPost post = {{settings.exposure, float(int(settings.toneMap)), 0.0f, 0.0f}};
  wgpuQueueWriteBuffer(device_.queue(), postBuffer_, 0, &post, sizeof(post));
  Vector<GpuObject> objects;
  for (const RenderObject &o : world.objects) {
    objects.append(makeGpuObject(o, v.origin));
  }
  if (objects.size() > 0) {
    wgpuQueueWriteBuffer(device_.queue(), cache.objects(), 0, objects.data(), objects.size() * sizeof(GpuObject));
    cache.addUploaded(objects.size() * sizeof(GpuObject));
  }
  WGPUBindGroup objectGroup = makeGroup(device_, "objects", mainLayout_.group(2), {bufferEntry(0, cache.objects())});

  WGPUCommandEncoder enc = wgpuDeviceCreateCommandEncoder(device_.device(), nullptr);
  const OutputSet &want = settings.outputs;
  if (out->shadow.valid) {
    encodeShadow(enc, cache, world, objectGroup);
  }
  if (want.depth || want.normal || want.id) {
    encodePrepass(enc, cache, world, objectGroup);
  }
  out->objectsDrawn = encodeMain(enc, cache, world, objectGroup);
  encodePost(enc);
  out->ids.clear();
  for (const RenderObject &o : world.objects) {
    const RenderCache::MeshBuffers *m = cache.mesh(o.mesh);
    if (m != nullptr && m->indexCount > 0) {
      out->ids.append({o.id, o.source});
    }
  }

  /* The copies asked for, each into a ring slot. */
  struct Copy {
    WGPUTexture texture;
    gpu::Readback *into;
    bool asked;
    int ticket;
  };
  Copy copies[] = {{targets_.toneMapped, &out->toneMapped, want.toneMapped, -1},
                   {targets_.display, &out->display, want.display, -1},
                   {targets_.linearDepth, &out->depth, want.depth, -1},
                   {targets_.normal, &out->normal, want.normal, -1},
                   {targets_.id, &out->id, want.id, -1}};
  Status copied;
  for (Copy &c : copies) {
    *c.into = gpu::Readback();
    if (!c.asked || !copied.ok()) {
      continue;
    }
    gpu::TextureRegion region;
    region.texture = c.texture;
    Result<int> ticket = ring_.copy(enc, region);
    if (ticket.ok()) {
      c.ticket = ticket.value();
    }
    else {
      copied = ticket.status();
    }
  }
  WGPUCommandBuffer cmd = wgpuCommandEncoderFinish(enc, nullptr);
  wgpuQueueSubmit(device_.queue(), 1, &cmd);
  wgpuCommandBufferRelease(cmd);
  wgpuCommandEncoderRelease(enc);
  wgpuBindGroupRelease(objectGroup);
  ring_.submitted();
  s = device_.popErrorScopes("the frame");
  if (s.ok()) {
    s = copied;
  }
  /* Every ticket is taken, so no slot stays held after a failure. */
  for (Copy &c : copies) {
    if (c.ticket < 0) {
      continue;
    }
    Status taken = ring_.take(c.ticket, c.into);
    if (s.ok()) {
      s = taken;
    }
  }
  return s;
}

uint32_t Renderer::drawObjects(WGPURenderPassEncoder pass, RenderCache &cache, const RenderWorld &world,
                               WGPUBindGroup viewGroup, WGPUBindGroup objectGroup)
{
  wgpuRenderPassEncoderSetBindGroup(pass, 0, viewGroup, 0, nullptr);
  wgpuRenderPassEncoderSetBindGroup(pass, 1, materialGroup_, 0, nullptr);
  wgpuRenderPassEncoderSetBindGroup(pass, 2, objectGroup, 0, nullptr);
  uint32_t drawn = 0;
  for (int i = 0; i < int(world.objects.size()); i++) {
    const RenderCache::MeshBuffers *m = cache.mesh(world.objects[i].mesh);
    if (m == nullptr || m->indexCount == 0) {
      continue;
    }
    wgpuRenderPassEncoderSetVertexBuffer(pass, 0, m->positions, 0, WGPU_WHOLE_SIZE);
    wgpuRenderPassEncoderSetVertexBuffer(pass, 1, m->normals, 0, WGPU_WHOLE_SIZE);
    wgpuRenderPassEncoderSetIndexBuffer(pass, m->indices, WGPUIndexFormat_Uint32, 0, WGPU_WHOLE_SIZE);
    wgpuRenderPassEncoderDrawIndexed(pass, m->indexCount, 1, 0, 0, uint32_t(i));
    drawn++;
  }
  return drawn;
}

void Renderer::encodeShadow(WGPUCommandEncoder enc, RenderCache &cache, const RenderWorld &world,
                            WGPUBindGroup objectGroup)
{
  WGPURenderPassDepthStencilAttachment depth = WGPU_RENDER_PASS_DEPTH_STENCIL_ATTACHMENT_INIT;
  depth.view = shadowMapView_;
  depth.depthLoadOp = WGPULoadOp_Clear;
  depth.depthStoreOp = WGPUStoreOp_Store;
  depth.depthClearValue = 0.0f;
  WGPURenderPassDescriptor rp = WGPU_RENDER_PASS_DESCRIPTOR_INIT;
  rp.label = {"shadow", WGPU_STRLEN};
  rp.depthStencilAttachment = &depth;
  WGPURenderPassEncoder pass = wgpuCommandEncoderBeginRenderPass(enc, &rp);
  wgpuRenderPassEncoderSetPipeline(pass, pipelines_.render(shadowPipeline_));
  drawObjects(pass, cache, world, shadowViewGroup_, objectGroup);
  wgpuRenderPassEncoderEnd(pass);
  wgpuRenderPassEncoderRelease(pass);
}

void Renderer::encodePrepass(WGPUCommandEncoder enc, RenderCache &cache, const RenderWorld &world,
                             WGPUBindGroup objectGroup)
{
  WGPURenderPassColorAttachment colors[3] = {WGPU_RENDER_PASS_COLOR_ATTACHMENT_INIT,
                                             WGPU_RENDER_PASS_COLOR_ATTACHMENT_INIT,
                                             WGPU_RENDER_PASS_COLOR_ATTACHMENT_INIT};
  colors[0].view = targets_.linearDepthView;
  colors[1].view = targets_.normalView;
  colors[2].view = targets_.idView;
  for (WGPURenderPassColorAttachment &c : colors) {
    c.loadOp = WGPULoadOp_Clear;
    c.storeOp = WGPUStoreOp_Store;
    c.clearValue = {0.0, 0.0, 0.0, 0.0};
  }
  WGPURenderPassDepthStencilAttachment depth = WGPU_RENDER_PASS_DEPTH_STENCIL_ATTACHMENT_INIT;
  depth.view = targets_.prepassDepthView;
  depth.depthLoadOp = WGPULoadOp_Clear;
  depth.depthStoreOp = WGPUStoreOp_Discard;
  depth.depthClearValue = 0.0f;
  WGPURenderPassDescriptor rp = WGPU_RENDER_PASS_DESCRIPTOR_INIT;
  rp.label = {"prepass", WGPU_STRLEN};
  rp.colorAttachmentCount = 3;
  rp.colorAttachments = colors;
  rp.depthStencilAttachment = &depth;
  WGPURenderPassEncoder pass = wgpuCommandEncoderBeginRenderPass(enc, &rp);
  wgpuRenderPassEncoderSetPipeline(pass, pipelines_.render(prepassPipeline_));
  drawObjects(pass, cache, world, viewGroup_, objectGroup);
  wgpuRenderPassEncoderEnd(pass);
  wgpuRenderPassEncoderRelease(pass);
}

uint32_t Renderer::encodeMain(WGPUCommandEncoder enc, RenderCache &cache, const RenderWorld &world,
                              WGPUBindGroup objectGroup)
{
  /* With 4 samples, into the multisampled targets, resolved into `hdr` at the end of the pass. */
  const bool msaa = targets_.samples > 1;
  WGPURenderPassColorAttachment color = WGPU_RENDER_PASS_COLOR_ATTACHMENT_INIT;
  color.view = msaa ? targets_.msaaColorView : targets_.hdrView;
  color.resolveTarget = msaa ? targets_.hdrView : nullptr;
  color.loadOp = WGPULoadOp_Clear;
  color.storeOp = msaa ? WGPUStoreOp_Discard : WGPUStoreOp_Store;
  color.clearValue = {0.0, 0.0, 0.0, 1.0};
  WGPURenderPassDepthStencilAttachment depth = WGPU_RENDER_PASS_DEPTH_STENCIL_ATTACHMENT_INIT;
  depth.view = msaa ? targets_.msaaDepthView : targets_.depthView;
  depth.depthLoadOp = WGPULoadOp_Clear;
  depth.depthStoreOp = WGPUStoreOp_Discard;
  depth.depthClearValue = 0.0f;
  WGPURenderPassDescriptor rp = WGPU_RENDER_PASS_DESCRIPTOR_INIT;
  rp.label = {"main", WGPU_STRLEN};
  rp.colorAttachmentCount = 1;
  rp.colorAttachments = &color;
  rp.depthStencilAttachment = &depth;
  WGPURenderPassEncoder pass = wgpuCommandEncoderBeginRenderPass(enc, &rp);
  wgpuRenderPassEncoderSetPipeline(pass, pipelines_.render(msaa ? mainMsaaPipeline_ : mainPipeline_));
  const uint32_t drawn = drawObjects(pass, cache, world, viewGroup_, objectGroup);
  wgpuRenderPassEncoderSetPipeline(pass, pipelines_.render(msaa ? skyMsaaPipeline_ : skyPipeline_));
  wgpuRenderPassEncoderDraw(pass, 3, 1, 0, 0);
  wgpuRenderPassEncoderEnd(pass);
  wgpuRenderPassEncoderRelease(pass);
  return drawn;
}

void Renderer::encodePost(WGPUCommandEncoder enc)
{
  WGPURenderPassColorAttachment colors[2] = {WGPU_RENDER_PASS_COLOR_ATTACHMENT_INIT,
                                             WGPU_RENDER_PASS_COLOR_ATTACHMENT_INIT};
  colors[0].view = targets_.toneMappedView;
  colors[1].view = targets_.displayView;
  for (WGPURenderPassColorAttachment &c : colors) {
    c.loadOp = WGPULoadOp_Clear;
    c.storeOp = WGPUStoreOp_Store;
    c.clearValue = {0.0, 0.0, 0.0, 1.0};
  }
  WGPURenderPassDescriptor rp = WGPU_RENDER_PASS_DESCRIPTOR_INIT;
  rp.label = {"post", WGPU_STRLEN};
  rp.colorAttachmentCount = 2;
  rp.colorAttachments = colors;
  WGPURenderPassEncoder pass = wgpuCommandEncoderBeginRenderPass(enc, &rp);
  wgpuRenderPassEncoderSetPipeline(pass, pipelines_.render(postPipeline_));
  wgpuRenderPassEncoderSetBindGroup(pass, 0, targets_.post, 0, nullptr);
  wgpuRenderPassEncoderDraw(pass, 3, 1, 0, 0);
  wgpuRenderPassEncoderEnd(pass);
  wgpuRenderPassEncoderRelease(pass);
}

} // namespace forgedcc::render
