#include "forgedcc/render/renderer.h"

#include "forgedcc/gpu/embedded_files.h"
#include "forgedcc/render/formats.h"
#include "forgedcc/render/gpu_data.h"
#include "forgedcc/render/lights/area_table.h"
#include "forgedcc/render/lights/samples.h"
#include "forgedcc/render/pipeline/handles.h"
#include "forgedcc/render/pipeline/plan.h"
#include "forgedcc/render/view.h"

#include <chrono>
#include <cstdio>
#include <cstring>

FORGEDCC_EMBEDDED_FILES(render_shaders)

namespace forgedcc::render {

using coredcc::Result;
using coredcc::Status;
using coredcc::StatusCode;
using litestl::util::string;
using litestl::util::Vector;
using namespace pipeline;

namespace {

constexpr uint32_t kLutSize = 128;
/* Up to twelve outputs are read back in one frame, the sun's map included: a slot each, since the ring refuses a copy
 * when every slot holds one not yet submitted. */
constexpr int kReadbackSlots = 12;
/* Stage 5: the process waits for every 8th sample's submit (experiment B8), each wait at most this long. */
constexpr uint32_t kSamplesBetweenWaits = 8;
constexpr double kSampleWaitSeconds = 300.0;

} // namespace

Renderer::Renderer(gpu::Device &device)
    : device_(device), pipelines_(device), ring_(device, kReadbackSlots), environment_(device), pool_(device)
{
}

Renderer::~Renderer()
{
  release(viewGroup_, wgpuBindGroupRelease);
  release(shadowMapView_, wgpuTextureViewRelease);
  release(noShadowView_, wgpuTextureViewRelease);
  destroyTexture(shadowMap_);
  destroyTexture(noShadow_);
  release(aoView_, wgpuTextureViewRelease);
  release(noAoView_, wgpuTextureViewRelease);
  destroyTexture(aoTexture_);
  destroyTexture(noAo_);
  for (WGPUTextureView &v : cubeFaceViews_) {
    release(v, wgpuTextureViewRelease);
  }
  release(cubesView_, wgpuTextureViewRelease);
  release(noCubeView_, wgpuTextureViewRelease);
  destroyTexture(cubes_);
  destroyTexture(noCube_);
  release(cubeCastGroup_, wgpuBindGroupRelease);
  release(aoModule_, wgpuShaderModuleRelease);
  release(aoBlurModule_, wgpuShaderModuleRelease);
  release(shadowSampler_, wgpuSamplerRelease);
  release(lutView_, wgpuTextureViewRelease);
  destroyTexture(lut_);
  release(areaTableView_, wgpuTextureViewRelease);
  destroyTexture(areaTable_);
  release(linearClamp_, wgpuSamplerRelease);
  release(meshModule_, wgpuShaderModuleRelease);
  release(postModule_, wgpuShaderModuleRelease);
  release(postMarkedModule_, wgpuShaderModuleRelease);
  release(iblModule_, wgpuShaderModuleRelease);
  release(linesModule_, wgpuShaderModuleRelease);
  release(postLinesModule_, wgpuShaderModuleRelease);
  release(sharpenModule_, wgpuShaderModuleRelease);
  release(castModule_, wgpuShaderModuleRelease);
  release(averageModule_, wgpuShaderModuleRelease);
  release(sunCastGroup_, wgpuBindGroupRelease);
  release(noMaskView_, wgpuTextureViewRelease);
  release(noFaceView_, wgpuTextureViewRelease);
  destroyTexture(noMask_);
  destroyTexture(noFace_);
  for (Program &p : programs_) {
    releaseProgram(p);
  }
}

Status Renderer::init()
{
  Status s = compiler_.init();
  if (s.ok()) {
    s = compiler_.newSession(Vector<const gpu::EmbeddedFiles *>({&embedded::render_shaders}));
  }
  if (s.ok()) {
    s = compiler_.newSession(Vector<const gpu::EmbeddedFiles *>({&embedded::render_shaders}),
                             gpu::SessionKind::Generated);
    sessions_ = 1;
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
                        textureEntry(0, 7, WGPUTextureViewDimension_2D, WGPUTextureSampleType_UnfilterableFloat),
                        textureEntry(0, 8, WGPUTextureViewDimension_CubeArray, WGPUTextureSampleType_Depth),
                        textureEntry(0, 9, WGPUTextureViewDimension_2D),
                        storageBufferEntry(1, 0, true),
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
    s = postMarkedLayout_.init(device_,
                               {textureEntry(0, 0, WGPUTextureViewDimension_2D, WGPUTextureSampleType_UnfilterableFloat,
                                             WGPUShaderStage_Fragment),
                                uniformEntry(0, 1, WGPUShaderStage_Fragment, sizeof(GpuPost)),
                                textureEntry(0, 2, WGPUTextureViewDimension_2D, WGPUTextureSampleType_Uint,
                                             WGPUShaderStage_Fragment)},
                               "post, marked");
  }
  if (s.ok()) {
    s = aoLayout_.init(device_,
                       {uniformEntry(0, 0, WGPUShaderStage_Fragment, sizeof(GpuView)),
                        textureEntry(0, 1, WGPUTextureViewDimension_2D, WGPUTextureSampleType_UnfilterableFloat,
                                     WGPUShaderStage_Fragment),
                        textureEntry(0, 2, WGPUTextureViewDimension_2D, WGPUTextureSampleType_UnfilterableFloat,
                                     WGPUShaderStage_Fragment)},
                       "ao");
  }
  if (s.ok()) {
    s = aoBlurLayout_.init(device_,
                           {uniformEntry(0, 0, WGPUShaderStage_Fragment, sizeof(GpuView)),
                            textureEntry(0, 1, WGPUTextureViewDimension_2D, WGPUTextureSampleType_UnfilterableFloat,
                                         WGPUShaderStage_Fragment)},
                           "ao blur");
  }
  if (s.ok()) {
    s = lutLayout_.init(device_,
                        {storageTextureEntry(0, 0, kHdrFormat, WGPUStorageTextureAccess_WriteOnly,
                                             WGPUTextureViewDimension_2D)},
                        "lut");
  }
  if (s.ok()) {
    s = compileForLayout(device_, compiler_, "mesh",
                         {"meshVertex", "prepassFragment", "mainFragment", "skyVertex", "skyFragment",
                          "backFaceFragment", "meshFaceVertex", "prepassFacesFragment"},
                         mainLayout_,
                         &meshModule_);
  }
  if (s.ok()) {
    s = compileForLayout(device_, compiler_, "post", {"fullscreenVertex", "toneMapFragment"}, postLayout_,
                         &postModule_);
  }
  if (s.ok()) {
    s = compileForLayout(device_, compiler_, "post", {"fullscreenVertex", "toneMapMarkedFragment"},
                         postMarkedLayout_, &postMarkedModule_);
  }
  if (s.ok()) {
    s = compileForLayout(device_, compiler_, "ibl", {"brdfLutCompute"}, lutLayout_, &iblModule_);
  }
  if (s.ok()) {
    s = compileForLayout(device_, compiler_, "ao", {"fullscreenVertex", "aoFragment"}, aoLayout_, &aoModule_);
  }
  if (s.ok()) {
    s = compileForLayout(device_, compiler_, "ao_blur", {"fullscreenVertex", "aoBlurFragment"}, aoBlurLayout_,
                         &aoBlurModule_);
  }
  if (s.ok()) {
    s = initLines();
  }
  if (s.ok()) {
    s = initCast();
  }
  if (s.ok()) {
    s = initCubes();
  }
  if (s.ok()) {
    s = initAverage();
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
  noShadow_ = makeTexture(device_, "no shadow", 1, 1, kDepthFormat,
                          WGPUTextureUsage(WGPUTextureUsage_TextureBinding | WGPUTextureUsage_RenderAttachment));
  noShadowView_ = wgpuTextureCreateView(noShadow_, nullptr);
  noAo_ = makeTexture(device_, "no ao", 1, 1, kAoFormat,
                      WGPUTextureUsage(WGPUTextureUsage_TextureBinding | WGPUTextureUsage_RenderAttachment));
  noAoView_ = wgpuTextureCreateView(noAo_, nullptr);
  s = device_.popErrorScopes("the renderer's samplers");
  if (s.ok()) {
    s = view_.init(device_, "view", sizeof(GpuView), 1);
  }
  if (s.ok()) {
    s = post_.init(device_, "post", sizeof(GpuPost));
  }
  if (s.ok()) {
    s = makeLut();
  }
  if (s.ok()) {
    Result<WGPUTexture> table = makeAreaTable(device_);
    s = table.status();
    if (s.ok()) {
      areaTable_ = *table;
      areaTableView_ = wgpuTextureCreateView(areaTable_, nullptr);
    }
  }
  if (s.ok()) {
    passes_ = framePasses();
    targets_ = frameTargets();
    s = checkPasses(spanOf(passes_), spanOf(targets_));
  }
  if (s.ok()) {
    OutputSet all;
    all.depth = all.normal = all.id = all.backMask = all.face = all.factor = all.radiance = all.radianceSum = true;
    const Vector<const char *> outputs = outputNames(all, 2);
    usages_ = targetUsages(spanOf(passes_), spanOf(targets_), spanOf(outputs));
  }
  if (!s.ok()) {
    return s;
  }
  makePipelines();
  return Status();
}

Status Renderer::makeViewGroups()
{
  release(viewGroup_, wgpuBindGroupRelease);
  device_.pushErrorScopes();
  /* Until the first picture: the environment's black stand-in cubes, and no shadow map. */
  const WGPUTextureView specular = environment_.specularView(), sky = environment_.environmentView();
  const WGPUTextureView map = shadowMapView_ != nullptr ? shadowMapView_ : noShadowView_;
  const WGPUTextureView ao = aoView_ != nullptr ? aoView_ : noAoView_;
  const WGPUTextureView cubes = cubesView_ != nullptr ? cubesView_ : noCubeView_;
  viewGroup_ = makeGroup(device_, "view", mainLayout_.group(0),
                         {bufferEntry(0, view_.buffer()), viewEntry(1, lutView_), samplerBinding(2, linearClamp_),
                          viewEntry(3, map), samplerBinding(4, shadowSampler_), viewEntry(5, specular),
                          viewEntry(6, sky), viewEntry(7, ao), viewEntry(8, cubes), viewEntry(9, areaTableView_)});
  Status s = device_.popErrorScopes("the view's bind groups");
  viewGroupsStale_ = !s.ok();
  viewGeneration_++;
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
                           WGPUTextureUsage(WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_TextureBinding |
                                            WGPUTextureUsage_CopySrc));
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
  if (settings.pointShadowSize < 128 || settings.pointShadowSize > 2048 || settings.pointShadowSize > maxSize) {
    char buf[128];
    snprintf(buf, sizeof(buf), "pointShadowSize is %u: it goes from 128 to 2048", settings.pointShadowSize);
    return Status::error(StatusCode::InvalidArgument, buf);
  }
  if (settings.samples != 1 && settings.samples != 4) {
    char buf[96];
    snprintf(buf, sizeof(buf), "%u samples a pixel: it must be 1 or 4", settings.samples);
    return Status::error(StatusCode::InvalidArgument, buf);
  }
  s = checkAccumulate(settings);
  if (!s.ok()) {
    return s;
  }
  /* Stage 5: accumulated samples replace the main pass's multisampling. */
  const uint32_t accumulate = settings.accumulate;
  const uint32_t msaa = accumulate > 1 ? 1 : settings.samples;
  /* AO's values are checked with AO off too: a NaN or out-of-range value is the script's mistake either way. */
  if (!(settings.ao.radius >= 0.0f && settings.ao.radius < 1e30f)) {
    char buf[128];
    snprintf(buf, sizeof(buf), "ao.radius is %g: give a distance in scene units, or 0 for 5%% of the scene's size",
             double(settings.ao.radius));
    return Status::error(StatusCode::InvalidArgument, buf);
  }
  if (!(settings.ao.strength >= 0.0f && settings.ao.strength <= 1.0f)) {
    char buf[96];
    snprintf(buf, sizeof(buf), "ao.strength is %g: it must be from 0 to 1", double(settings.ao.strength));
    return Status::error(StatusCode::InvalidArgument, buf);
  }
  s = checkLines(settings);
  if (!s.ok()) {
    return s;
  }
  const bool picture = settings.picture;
  const bool ao = picture && settings.ao.on;
  /* Stage 3b: lines and sharpening are part of the picture. Outlines draw face numbers. */
  const bool lines = picture && (settings.outline.on || settings.cavity.on);
  const bool sharpen = picture && settings.sharpen.on;
  const bool faces = settings.outputs.face || (picture && settings.outline.on);
  out->counts = FrameCounts();
  out->problems.clear();
  out->passes.clear();
  out->aoRadius = 0.0f;
  /* Stage 4b: a point light's shadow is in the full version only. Whether it casts is settled once the casters are
   * known (fitCubes); a light that turns out to have none still draws with the full version. */
  bool pointShadows = false, sized = false;
  for (int i = 0; i < int(world.lights.points.size()) && i < kMaxPointLights; i++) {
    const PointLight &p = world.lights.points[i];
    pointShadows = pointShadows || (picture && p.shadowed && p.intensity > 0.0f);
    sized = sized || (picture && p.sized() && p.intensity > 0.0f);
  }
  version_ = sized ? ProgramVersion::Sized : (ao || pointShadows ? ProgramVersion::Full : ProgramVersion::Plain);
  Vector<uint32_t> programs;
  programIds(world, picture, &programs);
  int fixed = -1;
  if (picture) {
    fixed = pipelineFor({0, version_, msaa, 1});
    requestPrograms(world, msaa, version_, out);
  }
  agePrograms();
  s = pipelinesReady(settings.pipelineWaitSeconds);
  if (s.ok() && fixed >= 0 && pipelines_.state(fixed) != gpu::PipelineState::Ready) {
    s = Status::error(StatusCode::Internal, string("a pipeline failed: ") + pipelines_.error(fixed));
  }
  if (s.ok() && ao) {
    s = makeAoTexture(settings.width, settings.height);
  }
  /* Without the picture, group 0 keeps what it has: the stand-ins until the first picture. */
  bool environmentChanged = false;
  if (s.ok() && picture) {
    s = makeShadowMap(settings.shadowMapSize);
  }
  if (s.ok() && picture) {
    s = environment_.update(world.lights.environment, settings.environmentSize, settings.specularSize,
                            &environmentChanged);
  }
  if (s.ok() && (environmentChanged || viewGroupsStale_)) {
    s = makeViewGroups();
  }
  if (s.ok()) {
    s = view_.reserve(device_, accumulate);
  }
  if (!s.ok()) {
    return s;
  }

  device_.pushErrorScopes();
  const ViewMatrices v = viewMatrices(world.camera, settings.width, settings.height);
  SyncCounts synced;
  s = cache.sync(world, v.origin, std::span<const uint32_t>(programs.data(), programs.size()),
                 {mainLayout_.group(1), mainLayout_.group(2)}, &synced, faces);
  if (!s.ok()) {
    device_.popErrorScopes("the frame").ignore();
    return s;
  }
  out->counts.objectsWritten = synced.objectsWritten;
  out->counts.meshesUploaded = synced.meshesUploaded;
  out->counts.bytesUploaded = synced.bytesUploaded;
  out->counts.lists = uint32_t(cache.lists().size());
  out->counts.castGroups = uint32_t(cache.castGroups().size());
  if (picture) {
    checkPrograms(cache, msaa, out);
  }
  /* The view's group binds the cube array, so it is made, or grown, before any pass encodes a bundle. */
  fitCubes(world, cache, v, settings, out);
  if (out->counts.shadowedLights > 0) {
    s = makeCubes(settings.pointShadowSize, out->counts.shadowedLights);
    if (s.ok() && viewGroupsStale_) {
      s = makeViewGroups();
    }
    if (!s.ok()) {
      device_.popErrorScopes("the frame").ignore();
      return s;
    }
  }

  /* The view's bytes don't depend on the picture: the sun's fit is worked out either way. */
  const ShadowView shadow = fitShadow(world, v, settings.shadowMapSize);
  GpuView view = makeGpuView(v, world.lights, shadow, settings.shadowMapSize);
  for (int i = 0, cube = 0; i < int(out->cubes.size()); i++) {
    if (out->cubes[i].valid) {
      storeCube(&view, i, out->cubes[i], uint32_t(cube++), v.origin, settings.pointShadowSize);
    }
  }
  storeEnvironment(&view, environment_.irradiance(), world.lights.environment.intensity,
                   environment_.specularLevels());
  storeShading(&view, world.shading, v.origin);
  if (ao) {
    out->aoRadius = aoRadius(world, settings.ao);
    storeAo(&view, settings.ao, out->aoRadius, aoWidth_, aoHeight_, aoTextureWidth_, aoTextureHeight_);
    const string weak = aoTooWeak(world);
    if (weak.size() > 0) {
      out->problems.append(weak);
    }
  }
  /* Stage 5: a record a sample, all written before the first submit. Only the matrices and AO's turn differ. */
  for (uint32_t i = 0; i < accumulate; i++) {
    const uint32_t number = settings.firstSample + i;
    GpuView record = view;
    if (number != 0) {
      const PixelShift shift = pixelShift(number);
      storeViewProjection(&record, shiftedView(v, shift.x, shift.y, settings.width, settings.height));
      record.ao[3] = ao ? aoTurn(number) : 0.0f;
    }
    out->counts.bytesUploaded += view_.set(device_, i, &record);
  }

  FrameInfo info;
  info.picture = picture;
  info.sunShadow = picture && shadow.valid;
  info.localShadows = picture && out->counts.shadowedLights > 0;
  info.backFaces = settings.backFaces;
  info.ao = ao;
  info.faces = faces;
  info.lines = lines;
  info.sharpen = sharpen;
  info.accumulate = accumulate;
  info.samples = msaa;
  const Vector<const char *> outputs = outputNames(settings.outputs, accumulate);
  Result<FramePlan> planned = planFrame(spanOf(passes_), spanOf(targets_), info, spanOf(outputs));
  if (planned.ok()) {
    s = pool_.assign(*planned, spanOf(targets_), spanOf(usages_), settings.width, settings.height, msaa);
  }
  else {
    s = planned.status();
  }
  if (!s.ok()) {
    device_.popErrorScopes("the frame").ignore();
    return s;
  }
  const FramePlan &plan = *planned;
  out->shadow = info.sunShadow ? shadow : ShadowView();
  ViewMatrices fromSun = v;
  if (info.sunShadow) {
    fromSun.viewProjection = shadow.viewProjection;
    /* The matrix as the camera's view would hold it, so the map's bytes are the ones meshVertex drew. */
    const GpuView sunView = makeGpuView(fromSun, world.lights);
    GpuCast cast;
    memcpy(cast.viewProj, sunView.viewProj, sizeof(cast.viewProj));
    out->counts.bytesUploaded += sunCasts_.set(device_, 0, &cast);
  }
  if (picture) {
    /* The tone map reads the sums: the exposure, and the lines' factor, are divided by the samples. */
    const float over = 1.0f / float(accumulate);
    const GpuPost post = {{settings.exposure / float(accumulate), float(int(settings.toneMap)), over, 0.0f}};
    out->counts.bytesUploaded += post_.write(device_, &post);
  }
  if (lines || sharpen) {
    const GpuLines l = makeGpuLines(settings);
    out->counts.bytesUploaded += lines_.write(device_, &l);
  }

  out->ids.clear();
  for (const RenderObject &o : world.objects) {
    const RenderCache::MeshBuffers *m = cache.mesh(o.mesh);
    if (m != nullptr && m->indexCount > 0 && o.visible) {
      out->ids.append({o.id, o.source});
    }
  }
  out->samples = accumulate;
  FrameContext context{*this, cache, v, fromSun, out, plan, spanOf(targets_), pool_, msaa};
  context.accumulate = accumulate;
  s = submitSamples(context, settings, info.sunShadow);
  return s;
}

/*
 * One submit a sample (stage 5). Sample 0's encoder also holds the passes before the samples and the copies of the
 * data outputs; the last one's the passes after them and the other copies. With one sample this is the frame of
 * before stage 5, with one more command: the copy of record 0 into the view's small buffer.
 */
Status Renderer::submitSamples(FrameContext &context, const FrameSettings &settings, bool sunShadow)
{
  const FramePlan &plan = context.plan;
  FrameOutputs *out = context.out;
  const uint32_t n = context.accumulate;
  const int from = plan.firstSample, to = plan.lastSample;
  struct Copy {
    const char *target;
    gpu::Readback *into;
    bool asked;
    int ticket;
  };
  const OutputSet &want = settings.outputs;
  Copy copies[] = {{"tone_mapped", &out->toneMapped, want.toneMapped, -1},
                   {"display", &out->display, want.display, -1},
                   {"depth", &out->depth, want.depth, -1},
                   {"normal", &out->normal, want.normal, -1},
                   {"id", &out->id, want.id, -1},
                   {"back_mask", &out->backMask, want.backMask, -1},
                   {"ao", &out->ao, want.ao, -1},
                   {"face", &out->face, want.face, -1},
                   {"factor", &out->factor, want.factor, -1},
                   {"sun_map", &out->sunMap, want.sunMap && sunShadow, -1},
                   {"radiance", &out->radiance, want.radiance, -1},
                   {sumTarget("radiance", n - 1), &out->radianceSum, want.radianceSum && n > 1, -1}};
  for (Copy &c : copies) {
    *c.into = gpu::Readback();
  }
  Status copied, waited;
  const auto started = std::chrono::steady_clock::now();
  for (uint32_t i = 0; i < n && waited.ok(); i++) {
    const bool first = i == 0, last = i + 1 == n;
    context.sample = i;
    WGPUCommandEncoder enc = wgpuDeviceCreateCommandEncoder(device_.device(), nullptr);
    view_.copyTo(enc, i);
    for (int pos = 0; pos < int(plan.passes.size()); pos++) {
      const bool inSamples = from >= 0 && pos >= from && pos <= to;
      const bool before = from < 0 || pos < from;
      if (inSamples ? (!first && plan.rates[pos] == PassRate::FirstSample) : !(before ? first : last)) {
        continue;
      }
      const PassDesc &p = passes_[plan.passes[pos]];
      context.position = pos;
      p.encode(context, enc);
      if (!inSamples || first) {
        out->passes.append(p.name);
      }
    }
    /* The data outputs at the end of sample 0, the rest at the end of the last: each into a ring slot. */
    for (Copy &c : copies) {
      const FramePlan::Life *life = plan.life(targetIndex(spanOf(targets_), c.target));
      const bool early = life != nullptr && life->early;
      if (!c.asked || !copied.ok() || (early ? !first : !last)) {
        continue;
      }
      gpu::TextureRegion region;
      region.texture = pool_.texture(targetIndex(spanOf(targets_), c.target));
      if (strcmp(c.target, "sun_map") == 0) {
        region.texture = shadowMap_; /* the renderer's own, not the pool's */
      }
      if (strcmp(c.target, "ao") == 0) {
        region.texture = aoTexture_; /* the renderer's own, perhaps larger than this frame's */
        region.width = aoWidth_;
        region.height = aoHeight_;
      }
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
    ring_.submitted();
    /* B8: waiting for every 8th submit keeps the GPU's queue short and costs nothing measurable. */
    if (!last && (i + 1) % kSamplesBetweenWaits == 0) {
      WGPUQueueWorkDoneCallbackInfo done = WGPU_QUEUE_WORK_DONE_CALLBACK_INFO_INIT;
      done.mode = WGPUCallbackMode_WaitAnyOnly;
      done.callback = [](WGPUQueueWorkDoneStatus, WGPUStringView, void *, void *) {};
      waited = device_.wait(wgpuQueueOnSubmittedWorkDone(device_.queue(), done), "the samples", kSampleWaitSeconds);
    }
  }
  Status s = device_.popErrorScopes("the frame");
  if (s.ok()) {
    s = waited;
  }
  if (s.ok()) {
    s = copied;
  }
  /* Every ticket is taken, so no slot stays held after a failure. */
  for (Copy &c : copies) {
    if (c.ticket < 0) {
      continue;
    }
    Status taken = ring_.take(c.ticket, c.into, kSampleWaitSeconds);
    if (s.ok()) {
      s = taken;
    }
  }
  const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
  if (s.ok() && n > 1 && seconds > tuning.slowCallSeconds) {
    char buf[320];
    snprintf(buf, sizeof(buf),
             "Accumulating %u samples at %ux%u took %.1f s, %.0f ms a sample. Lower accumulate, or the picture's "
             "size, to make it quicker.",
             n, settings.width, settings.height, seconds, 1000.0 * seconds / double(n));
    out->problems.append(string(buf));
  }
  return s;
}

Status Renderer::checkAccumulate(const FrameSettings &settings)
{
  char buf[200];
  if (settings.accumulate < 1 || settings.accumulate > kMaxAccumulate) {
    snprintf(buf, sizeof(buf), "accumulate is %u: it goes from 1 (a single frame) to %u samples", settings.accumulate,
             kMaxAccumulate);
    return Status::error(StatusCode::InvalidArgument, buf);
  }
  if (settings.firstSample > (1u << 24)) {
    snprintf(buf, sizeof(buf), "firstSample is %u: it goes from 0 to %u", settings.firstSample, 1u << 24);
    return Status::error(StatusCode::InvalidArgument, buf);
  }
  if (settings.outputs.radianceSum && settings.accumulate == 1) {
    return Status::error(StatusCode::InvalidArgument,
                         "outputs.radianceSum is the sum of accumulated samples: set accumulate above 1, or read "
                         "outputs.radiance");
  }
  return Status();
}

} // namespace forgedcc::render
