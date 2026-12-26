#include "forgedcc/render/renderer.h"

#include "forgedcc/gpu/embedded_files.h"
#include "forgedcc/render/formats.h"
#include "forgedcc/render/gpu_data.h"
#include "forgedcc/render/lights/area_table.h"
#include "forgedcc/render/lights/samples.h"
#include "forgedcc/render/pipeline/handles.h"
#include "forgedcc/render/pipeline/plan.h"
#include "forgedcc/render/view.h"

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
/* Stage 6c: above this many lights with a size times samples, the frame warns that it can be slow. */
constexpr uint32_t kManySizedSamples = 256;
/* Up to fifteen outputs are read back in one frame, the sun's map included: a slot each, since the ring refuses a copy
 * when every slot holds one not yet submitted. */
constexpr int kReadbackSlots = 15;

/* Says which visible objects the cache left out, one text for each limit. The world has no names, only ids. */
void addLeftOut(const RenderWorld &world, const RenderCache &cache, FrameOutputs *out)
{
  for (const bool copies : {false, true}) {
    const RenderCache::LeftOut *first = nullptr;
    int more = -1;
    for (const RenderCache::LeftOut &l : cache.leftOut()) {
      if (l.copies == copies && world.objects[int(l.object)].visible) {
        first = first == nullptr ? &l : first;
        more++;
      }
    }
    if (first == nullptr) {
      continue;
    }
    char others[48] = "";
    if (more > 0) {
      snprintf(others, sizeof(others), ", nor %s %d more", more == 1 ? "is" : "are", more);
    }
    char text[320];
    snprintf(text, sizeof(text), "Object %u isn't drawn%s: with it the scene would have %llu %s, and the most is %u. %s",
             world.objects[int(first->object)].id, others, static_cast<unsigned long long>(first->wanted),
             copies ? "copies" : "pieces to draw", copies ? kMaxCopies : kMaxSlots,
             copies ? "Use fewer copies, or let objects share a list of them."
                    : "Join meshes that have few copies each, or use fewer materials.");
    out->problems.append(string(text));
  }
}

} // namespace

Renderer::Renderer(gpu::Device &device)
    : device_(device), pipelines_(device), ring_(device, kReadbackSlots), environment_(device), images_(device),
      bounced_(device), pool_(device)
{
}

Renderer::~Renderer()
{
  release(viewGroup_, wgpuBindGroupRelease);
  release(shadowMapView_, wgpuTextureViewRelease);
  release(noShadowView_, wgpuTextureViewRelease);
  release(environmentMapView_, wgpuTextureViewRelease);
  destroyTexture(environmentMap_);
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
  release(averageTwoModule_, wgpuShaderModuleRelease);
  release(combineModule_, wgpuShaderModuleRelease);
  release(scatterModule_, wgpuShaderModuleRelease);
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
  Status s = compiler_.init(device_.cache());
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
  Vector<FixedEntry> mainEntries = {uniformEntry(0, 0, kVertexFragment, sizeof(GpuView)),
                        textureEntry(0, 1, WGPUTextureViewDimension_2D),
                        samplerEntry(0, 2),
                        textureEntry(0, 3, WGPUTextureViewDimension_2D, WGPUTextureSampleType_Depth),
                        samplerEntry(0, 4, WGPUSamplerBindingType_Comparison),
                        textureEntry(0, 5, WGPUTextureViewDimension_Cube),
                        textureEntry(0, 6, WGPUTextureViewDimension_Cube),
                        textureEntry(0, 7, WGPUTextureViewDimension_2D, WGPUTextureSampleType_UnfilterableFloat),
                        textureEntry(0, 8, WGPUTextureViewDimension_CubeArray, WGPUTextureSampleType_Depth),
                        textureEntry(0, 9, WGPUTextureViewDimension_2D),
                        textureEntry(0, 10, WGPUTextureViewDimension_2D, WGPUTextureSampleType_Depth),
                        textureEntry(0, 11, WGPUTextureViewDimension_2D, WGPUTextureSampleType_UnfilterableFloat),
                        textureEntry(0, 12, WGPUTextureViewDimension_2D, WGPUTextureSampleType_UnfilterableFloat),
                        storageBufferEntry(1, 0, true),
                        storageBufferEntry(2, 0, true),
                        storageBufferEntry(2, 1, true)};
  ImageTextures::layoutEntries(&mainEntries);
  s = mainLayout_.init(device_, mainEntries, "main");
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
                          "backFaceFragment", "meshFaceVertex", "prepassFacesFragment", "separateFragment",
                          "skySeparateFragment", "scatterFragment", "scatterSeparateFragment", "scatterTintFragment",
                          "scatterTintSeparateFragment"},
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
    s = initScatter();
  }
  if (s.ok()) {
    s = initCombine();
  }
  if (s.ok()) {
    s = environment_.init(compiler_);
  }
  if (s.ok()) {
    s = images_.init(compiler_, mainLayout_.group(3));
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
    s = bounced_.init();
  }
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
    all.depth = all.normal = all.id = all.backMask = all.face = all.copy = all.factor = true;
    all.radiance = all.radianceSum = all.radianceMean = true;
    Vector<const char *> outputs = outputNames(all, 2);
    outputs.append(sumTarget("radiance", 0)); /* an odd number of samples ends in the other sum */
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
                          viewEntry(6, sky), viewEntry(7, ao), viewEntry(8, cubes), viewEntry(9, areaTableView_),
                          viewEntry(10, environmentMapView_ != nullptr ? environmentMapView_ : noShadowView_),
                          viewEntry(11, bounced_.light()), viewEntry(12, bounced_.points())});
  Status s = device_.popErrorScopes("the view's bind groups");
  viewGroupsStale_ = !s.ok();
  viewGeneration_++;
  return s;
}

Status Renderer::makeShadowMap(const char *label, uint32_t size, WGPUTexture *map, WGPUTextureView *view,
                               uint32_t *have, uint32_t columns, uint32_t rows)
{
  if (size == *have) {
    return Status();
  }
  release(viewGroup_, wgpuBindGroupRelease);
  release(*view, wgpuTextureViewRelease);
  destroyTexture(*map);
  *have = 0;
  viewGroupsStale_ = true;
  device_.pushErrorScopes();
  *map = makeTexture(device_, label, size * columns, size * rows, kDepthFormat,
                     WGPUTextureUsage(WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_TextureBinding |
                                      WGPUTextureUsage_CopySrc));
  *view = wgpuTextureCreateView(*map, nullptr);
  Status s = device_.popErrorScopes(label);
  if (s.ok()) {
    *have = size;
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
  bool synced = false;
  Status s = drawFrame(cache, world, settings, out, &synced);
  if (!s.ok() && synced) {
    /* The cache counts as uploaded what the GPU may not have: one buffer that wasn't made is a whole page of meshes. */
    cache.clear();
  }
  return s;
}

Status Renderer::drawFrame(RenderCache &cache, const RenderWorld &world, const FrameSettings &settings,
                           FrameOutputs *out, bool *synced)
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
  if (settings.environmentShadowSize < 16 || settings.environmentShadowSize > maxSize) {
    char buf[128];
    snprintf(buf, sizeof(buf), "an environment shadow map of %u texels: it goes from 16 to %u",
             settings.environmentShadowSize, maxSize);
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
  if (s.ok()) {
    s = BouncedLight::check(settings.bouncedLight);
  }
  if (!s.ok()) {
    return s;
  }
  const bool picture = settings.picture;
  const bool ao = picture && settings.ao.on;
  /* Stage 3b: lines and sharpening are part of the picture. */
  const bool lines = picture && (settings.outline.on || settings.cavity.on);
  const bool sharpen = picture && settings.sharpen.on;
  out->counts = FrameCounts();
  out->problems.clear();
  out->passes.clear();
  out->aoRadius = 0.0f;
  /* Stage 4b: a point light's shadow is in the full version only. Whether it casts is settled once the casters are
   * known (fitCubes); a light that turns out to have none still draws with the full version. */
  bool pointShadows = false, sized = false, soft = false;
  uint32_t withSize = 0;
  for (int i = 0; i < int(world.lights.points.size()) && i < kMaxPointLights; i++) {
    const PointLight &p = world.lights.points[i];
    pointShadows = pointShadows || (picture && p.shadowed && p.intensity > 0.0f);
    sized = sized || (picture && p.sized() && p.intensity > 0.0f);
    soft = soft || (picture && accumulate > 1 && p.soft());
    withSize += picture && p.shape != LightShape::Point && p.intensity > 0.0f ? 1 : 0;
  }
  /* Stage 6c: with soft shadows the main pass draws four targets, through pipelines of their own. */
  mainTargets_ = soft ? 4 : 1;
  /* A scene too large for bounced light is drawn without it, and says so. */
  gathered_ = picture && settings.bouncedLight.on;
  if (gathered_) {
    const string refusal = BouncedLight::refusal(world);
    if (refusal.size() > 0) {
      gathered_ = false;
      out->problems.append(refusal);
    }
  }
  out->bouncedLight = gathered_;
  const bool copies = hasCopies(world);
  if (gathered_ && copies) {
    out->problems.append(string("Bounced light leaves copies out: they block none and give none, and it may be wrong on "
                                "them."));
  }
  /* Stage 7: one sample would be one direction's shadow, so a single frame has none. Bounced light has them already. */
  environmentShadows_ = picture && !gathered_ && accumulate > 1 && settings.environmentShadows &&
                        world.lights.environment.intensity > 0.0f;
  if (accumulate > 1 && withSize * accumulate > kManySizedSamples) {
    char buf[240];
    snprintf(buf, sizeof(buf),
             "%u light%s with a size and %u samples: every sample works each of them out, which can be slow. Lower "
             "accumulate, or give fewer lights a size, to make it quicker.",
             withSize, withSize > 1 ? "s" : "", accumulate);
    out->problems.append(string(buf));
  }
  version_ = sized ? ProgramVersion::Sized : (ao || pointShadows ? ProgramVersion::Full : ProgramVersion::Plain);
  Vector<uint32_t> programs;
  programIds(world, picture, &programs);
  int fixed = -1;
  /* Scattering: on, and something drawn scatters (docs/plans/2026-12-21-subsurface-scattering.md). */
  scatter_ = picture && settings.scatter.on && worldScatters(world);
  scatterTint_ = scatter_ && settings.scatter.colorAfter;
  /* Outlines draw face numbers. The same prepass says which copy a pixel shows, for lines and scattering. */
  const bool faces = settings.outputs.face || (picture && settings.outline.on) ||
                     (copies && (settings.outputs.copy || lines || scatter_));
  if (picture) {
    fixed = pipelineFor(frameKey(0, version_, msaa, mainTargets_));
    requestScatter(0, msaa);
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
  const ViewMatrices v = viewMatrices(world.camera, settings.width, settings.height);
  /* The view's bytes don't depend on the picture: the sun's fit is worked out either way. */
  const ShadowView shadow = fitShadow(world, v, settings.shadowMapSize, settings.sunFit);
  sunMaps_ = shadow.maps > 1 ? shadow.maps : 1;
  if (s.ok() && picture) {
    const uint32_t textures = settings.sunFit.within ? 1 : sunMaps_;
    sunPart_ = settings.sunFit.mapTexels(settings.shadowMapSize, sunMaps_);
    if (sunMapsMade_ != textures) {
      shadowMapSize_ = 0;
    }
    s = makeShadowMap("the shadow map", settings.shadowMapSize, &shadowMap_, &shadowMapView_, &shadowMapSize_,
                      textures > 1 ? 2 : 1, textures > 2 ? 2 : 1);
    sunMapsMade_ = s.ok() ? textures : 0;
  }
  if (s.ok() && environmentShadows_) {
    s = makeShadowMap("the environment's shadow map", settings.environmentShadowSize, &environmentMap_,
                      &environmentMapView_, &environmentMapSize_);
  }
  if (s.ok() && picture) {
    s = environment_.update(world.lights.environment, settings.environmentSize, settings.specularSize,
                            &environmentChanged);
  }
  if (s.ok() && environmentShadows_ && environmentPointsOf_ != environment_.builds()) {
    environmentPoints_.build(world.lights.environment);
    environmentPointsOf_ = environment_.builds();
  }
  if (s.ok() && gathered_) {
    bool remade = false;
    s = bounced_.update(cache, world, settings, environment_.builds(), &out->counts, &remade);
    viewGroupsStale_ = viewGroupsStale_ || remade;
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
  SyncCounts written;
  /* Without the picture no image is read: the lists then have magenta, which only the main pass would show. */
  Vector<Vector<uint64_t>> images;
  if (picture) {
    s = images_.prepare(world, &images, &out->counts.imagesUploaded);
  }
  if (s.ok()) {
    *synced = true;
    s = cache.sync(world, v.origin, std::span<const uint32_t>(programs.data(), programs.size()),
                   {mainLayout_.group(1), mainLayout_.group(2)}, &written, faces,
                   std::span<const Vector<uint64_t>>(images.data(), images.size()));
  }
  for (RenderCache::DrawList &l : cache.lists()) {
    if (s.ok() && l.imageGroup == nullptr && l.images.size() > 0) {
      l.imageGroup = images_.makeGroup(std::span<const uint64_t>(l.images.data(), l.images.size()));
      if (l.imageGroup == nullptr) {
        s = Status::error(StatusCode::Internal, "a list's image textures are gone");
      }
    }
  }
  if (!s.ok()) {
    device_.popErrorScopes("the frame").ignore();
    return s;
  }
  out->counts.objectsWritten = written.objectsWritten;
  out->counts.copiesWritten = written.copiesWritten;
  out->counts.meshesUploaded = written.meshesUploaded;
  out->counts.bytesUploaded += written.bytesUploaded;
  out->counts.buffersCreated = written.buffersCreated;
  out->counts.lists = uint32_t(cache.lists().size());
  out->counts.castGroups = uint32_t(cache.castGroups().size());
  addLeftOut(world, cache, out);
  if (picture) {
    checkPrograms(cache, msaa, out);
  }
  /* The view's group binds the cube array, so it is made, or grown, before any pass encodes a bundle. */
  s = fitCubes(world, cache, v, settings, out);
  if (!s.ok()) {
    device_.popErrorScopes("the frame").ignore();
    return s;
  }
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

  GpuView view = makeGpuView(v, world.lights, shadow, settings.sunFit.mapTexels(settings.shadowMapSize, sunMaps_));
  for (int i = 0, cube = 0; i < int(out->cubes.size()); i++) {
    if (out->cubes[i].valid) {
      storeCube(&view, i, out->cubes[i], uint32_t(cube++), v.origin, settings.pointShadowSize);
    }
  }
  storeEnvironment(&view, environment_.irradiance(), world.lights.environment.intensity,
                   environment_.specularLevels());
  if (gathered_) {
    storeBouncedLight(&view, settings.width, settings.height);
  }
  storeShading(&view, world.shading, v.origin);
  storeScatter(&view, v, settings.height, scatter_, settings.scatter.colorAfter, accumulate);
  if (scatter_) {
    const string small = scatterTooSmall(world, v, settings.height);
    if (small.size() > 0) {
      out->problems.append(small);
    }
  }
  if (ao) {
    out->aoRadius = aoRadius(world, settings.ao);
    storeAo(&view, settings.ao, out->aoRadius, aoWidth_, aoHeight_, aoTextureWidth_, aoTextureHeight_);
    /* With bounced light AO only darkens the environment's highlights, so its light needn't be stronger. */
    const string weak = gathered_ ? string() : aoTooWeak(world);
    if (weak.size() > 0) {
      out->problems.append(weak);
    }
  }
  s = writeSamples(world, v, view, shadow, settings, out);
  if (!s.ok()) {
    device_.popErrorScopes("the frame").ignore();
    return s;
  }

  FrameInfo info;
  info.picture = picture;
  info.sunShadow = picture && shadow.valid;
  info.localShadows = picture && out->counts.shadowedLights > 0;
  info.sunTurns = sunViews_.size() > size_t(sunMaps_);
  info.softShadows = mainTargets_ > 1;
  info.environmentShadows = environmentShadows_;
  const bool combined = info.softShadows || info.environmentShadows;
  info.backFaces = settings.backFaces;
  info.ao = ao;
  info.faces = faces;
  info.lines = lines;
  info.sharpen = sharpen;
  info.accumulate = accumulate;
  info.samples = msaa;
  info.scatter = scatter_;
  info.scatterTint = scatterTint_;
  OutputSet wanted = settings.outputs;
  wanted.copy = wanted.copy && copies;
  Vector<const char *> outputs = outputNames(wanted, accumulate);
  if (settings.outputs.hdr) {
    outputs.append(toneMapSource(accumulate));
  }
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
  }
  if (picture) {
    /* The tone map reads the sums: the exposure, and the lines' factor, are divided by the samples. With soft shadows
     * or shadows from the environment, the pass `combine` has divided the radiance already. */
    const float over = 1.0f / float(accumulate);
    const float exposure = combined ? settings.exposure : settings.exposure / float(accumulate);
    /* Stage 6d: the alpha of those sums, or of what is no sum, as the pixel's coverage. */
    const float coverage = !settings.transparent ? 0.0f : combined ? 1.0f : over;
    const GpuPost post = {{exposure, float(int(settings.toneMap)), over, coverage}};
    out->counts.bytesUploaded += post_.write(device_, &post);
  }
  if (lines || sharpen) {
    const GpuLines l = makeGpuLines(settings);
    out->counts.bytesUploaded += lines_.write(device_, &l);
  }

  out->ids.clear();
  cache.forEachDrawn([&](uint32_t object) {
    const RenderObject &o = world.objects[int(object)];
    out->ids.append({o.id, o.source});
  });
  out->copyRows.clear();
  for (const RenderCache::HeldList &l : cache.copyLists()) {
    if (copies) {
      out->copyRows.append({l.id, l.first, l.count});
    }
  }
  out->samples = accumulate;
  FrameContext context{*this, cache, v, fromSun, out, plan, spanOf(targets_), pool_, msaa};
  context.accumulate = accumulate;
  context.transparent = settings.transparent;
  s = submitSamples(context, settings, info.sunShadow);
  return s;
}

} // namespace forgedcc::render
