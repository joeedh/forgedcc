/* The pass `local_shadows`: each casting point light's cube, fitted to the casters (lights/cube_shadow.h), drawn face
 * by face from the cache's groups of casters (docs/renderer/shadows.md). */
#include "forgedcc/render/renderer.h"

#include "forgedcc/render/formats.h"
#include "forgedcc/render/gpu_data.h"
#include "forgedcc/render/lights/cast_groups.h"
#include "forgedcc/render/pipeline/handles.h"

#include <cmath>
#include <cstdio>

namespace forgedcc::render {

using coredcc::Status;
using litestl::util::string;
using namespace pipeline;

namespace {

/* Lights warned about in one frame, at most; and a texel's largest share of the smallest caster's longest side. */
constexpr int kMaxCoarseWarnings = 3;
constexpr double kCoarseShare = 1.0 / 50.0;

/* The drawn caster in view of @p v with the shortest longest side; false when there is none. */
bool smallestCaster(const RenderWorld &world, const ViewMatrices &v, Bounds3d *out)
{
  double best = INFINITY;
  const MeshIndex index(world);
  for (const RenderObject &o : world.objects) {
    if (!o.visible || !o.castsShadows) {
      continue;
    }
    /* Of a clump its smallest copy, though in the middle: the box in view is the whole clump's. */
    forEachPlaced(index, o, [&](const Placed &p) {
      if (p.mesh == nullptr || p.mesh->indices.size() == 0) {
        return;
      }
      const Bounds3d b = p.clump == nullptr ? p.bounds() : worldBounds(p.clump->smallest, p.world);
      const double side = longestSide(b);
      if (side > 0.0 && side < best && boundsInView(v, p.clump == nullptr ? b : p.bounds())) {
        best = side;
        *out = b;
      }
    });
  }
  return best < INFINITY;
}

} // namespace

Status Renderer::initCubes()
{
  Status s = cubeCasts_.init(device_, "cube faces", sizeof(GpuCast), 6 * kMaxPointLights);
  if (!s.ok()) {
    return s;
  }
  device_.pushErrorScopes();
  cubeCastGroup_ = makeGroup(device_, "cube faces", castLayout_.group(0), {bufferEntry(0, cubeCasts_.buffer())});
  WGPUTextureDescriptor td = WGPU_TEXTURE_DESCRIPTOR_INIT;
  td.label = {"no cube", WGPU_STRLEN};
  td.size = {1, 1, 6};
  td.format = kDepthFormat;
  td.usage = WGPUTextureUsage(WGPUTextureUsage_TextureBinding | WGPUTextureUsage_RenderAttachment);
  noCube_ = wgpuDeviceCreateTexture(device_.device(), &td);
  WGPUTextureViewDescriptor vd = WGPU_TEXTURE_VIEW_DESCRIPTOR_INIT;
  vd.dimension = WGPUTextureViewDimension_CubeArray;
  vd.arrayLayerCount = 6;
  noCubeView_ = wgpuTextureCreateView(noCube_, &vd);
  return device_.popErrorScopes("the cubes' stand-in");
}

Status Renderer::makeCubes(uint32_t size, uint32_t cubes)
{
  if (size == cubeSize_ && cubes <= cubeCapacity_) {
    return Status();
  }
  /* A new size starts again from the cubes this frame needs; the same size only grows. */
  const uint32_t capacity = size == cubeSize_ && cubeCapacity_ > cubes ? cubeCapacity_ : cubes;
  release(viewGroup_, wgpuBindGroupRelease);
  for (WGPUTextureView &v : cubeFaceViews_) {
    release(v, wgpuTextureViewRelease);
  }
  cubeFaceViews_.clear();
  release(cubesView_, wgpuTextureViewRelease);
  destroyTexture(cubes_);
  cubeSize_ = cubeCapacity_ = 0;
  viewGroupsStale_ = true;
  device_.pushErrorScopes();
  WGPUTextureDescriptor td = WGPU_TEXTURE_DESCRIPTOR_INIT;
  td.label = {"point light cubes", WGPU_STRLEN};
  td.size = {size, size, 6 * capacity};
  td.format = kDepthFormat;
  td.usage = WGPUTextureUsage(WGPUTextureUsage_TextureBinding | WGPUTextureUsage_RenderAttachment |
                              WGPUTextureUsage_CopySrc);
  cubes_ = wgpuDeviceCreateTexture(device_.device(), &td);
  WGPUTextureViewDescriptor vd = WGPU_TEXTURE_VIEW_DESCRIPTOR_INIT;
  vd.dimension = WGPUTextureViewDimension_CubeArray;
  vd.arrayLayerCount = 6 * capacity;
  cubesView_ = wgpuTextureCreateView(cubes_, &vd);
  for (uint32_t layer = 0; layer < 6 * capacity; layer++) {
    WGPUTextureViewDescriptor fd = WGPU_TEXTURE_VIEW_DESCRIPTOR_INIT;
    fd.dimension = WGPUTextureViewDimension_2D;
    fd.baseArrayLayer = layer;
    fd.arrayLayerCount = 1;
    cubeFaceViews_.append(wgpuTextureCreateView(cubes_, &fd));
  }
  Status s = device_.popErrorScopes("the point lights' cubes");
  if (s.ok()) {
    cubeSize_ = size;
    cubeCapacity_ = capacity;
  }
  return s;
}

Status Renderer::fitCubes(const RenderWorld &world, RenderCache &cache, const ViewMatrices &v,
                          const FrameSettings &settings, FrameOutputs *out)
{
  out->cubes.clear();
  cubeDraws_.clear();
  castCubes_ = softCubes_ = 0;
  Bounds3d casters;
  for (const RenderCache::CastGroup &g : cache.castGroups()) {
    if (!g.bounds.empty()) {
      casters.add(g.bounds.min);
      casters.add(g.bounds.max);
    }
  }
  const int count = int(world.lights.points.size()) < kMaxPointLights ? int(world.lights.points.size()) : kMaxPointLights;
  /* Stage 6c: with soft shadows, each sample has its own point on each light with a size, and its own fit there. */
  const bool soft = mainTargets_ > 1;
  auto fitAt = [&](int i, uint32_t sample) {
    const PointLight &p = world.lights.points[i];
    CubeDraw d;
    d.light = i;
    d.place = lightPlace(p, i, soft ? settings.firstSample + sample : 0);
    if (settings.picture && p.shadowed && p.intensity > 0.0f) {
      const float3 axis = p.direction;
      const CubeCone cone{double3(axis[0], axis[1], axis[2]), 0.5 * double(p.spotAngle)};
      d.shadow = fitCube(d.place.position, casters, cone, tuning.fitCubes);
    }
    return d;
  };
  for (int i = 0; i < count; i++) {
    CubeDraw d = fitAt(i, 0);
    out->cubes.append(d.shadow);
    if (d.shadow.valid) {
      d.cube = castCubes_++;
      softCubes_ += soft && world.lights.points[i].soft() ? 1 : 0;
      cubeDraws_.append(d);
    }
  }
  for (uint32_t sample = 1; softCubes_ > 0 && sample < settings.accumulate; sample++) {
    for (uint32_t k = 0; k < castCubes_; k++) {
      const int light = cubeDraws_[int(k)].light;
      if (world.lights.points[light].soft()) {
        CubeDraw d = fitAt(light, sample);
        d.cube = k;
        cubeDraws_.append(d);
      }
    }
  }
  const Status s = cubeCasts_.reserve(device_, 6 * uint32_t(cubeDraws_.size()));
  if (!s.ok()) {
    return s;
  }
  for (int k = 0; k < int(cubeDraws_.size()); k++) {
    for (int face = 0; face < 6; face++) {
      GpuCast cast;
      storeRows(cast.viewProj, cubeDraws_[k].shadow.faceViewProjection(face, v.origin));
      out->counts.bytesUploaded += cubeCasts_.set(device_, uint32_t(6 * k + face), &cast);
    }
  }
  out->counts.shadowedLights = castCubes_;

  /* "Too coarse": a texel at the smallest caster in view is over a fiftieth of its longest side. */
  Bounds3d smallest;
  if (castCubes_ == 0 || !smallestCaster(world, v, &smallest)) {
    return Status();
  }
  const double3 centre = (smallest.min + smallest.max) * 0.5;
  int warned = 0;
  for (int i = 0; i < int(out->cubes.size()) && warned < kMaxCoarseWarnings; i++) {
    const CubeShadow &c = out->cubes[i];
    if (!c.valid || c.texelWorld(centre, settings.pointShadowSize) <= kCoarseShare * longestSide(smallest)) {
      continue;
    }
    const PointLight &p = world.lights.points[i];
    const string name = p.name.size() > 0 ? string("'") + p.name + "'" : string("a point light");
    char text[256];
    snprintf(text, sizeof(text), "The shadows of %s are too coarse for small parts. %s", name.c_str(),
             settings.pointShadowSize < 2048 ? "Raise pointShadowSize to 2048, or move the light closer."
                                             : "Move the light closer.");
    out->problems.append(string(text));
    warned++;
  }
  return Status();
}

void Renderer::encodeLocalShadows(pipeline::FrameContext &c, WGPUCommandEncoder enc)
{
  Renderer &r = c.renderer;
  const std::span<const CubeDraw> cubes = r.cubesOf(c.sample);
  const uint32_t first = r.firstCubeOf(c.sample);
  for (uint32_t k = 0; k < uint32_t(cubes.size()); k++) {
    for (uint32_t face = 0; face < 6; face++) {
      r.cubeCasts_.copyTo(enc, 6 * (first + k) + face);
      ViewMatrices cull;
      cull.origin = c.camera.origin;
      cull.viewProjection = cubes[k].shadow.faceViewProjection(int(face), cull.origin);
      WGPURenderPassDepthStencilAttachment depth = WGPU_RENDER_PASS_DEPTH_STENCIL_ATTACHMENT_INIT;
      depth.view = r.cubeFaceViews_[int(6 * cubes[k].cube + face)];
      depth.depthLoadOp = WGPULoadOp_Clear;
      depth.depthStoreOp = WGPUStoreOp_Store;
      depth.depthClearValue = 0.0f;
      WGPURenderPassDescriptor rp = WGPU_RENDER_PASS_DESCRIPTOR_INIT;
      rp.label = {"cube face", WGPU_STRLEN};
      rp.depthStencilAttachment = &depth;
      WGPURenderPassEncoder pass = wgpuCommandEncoderBeginRenderPass(enc, &rp);
      r.drawCasts(pass, c.cache, CastKind::Cube, cull, c.out);
      wgpuRenderPassEncoderEnd(pass);
      wgpuRenderPassEncoderRelease(pass);
    }
  }
  c.out->counts.shadowMaps += uint32_t(cubes.size());
}

} // namespace forgedcc::render
