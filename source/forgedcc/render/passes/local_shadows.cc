/* The pass `local_shadows`: each casting point light's cube, fitted to the casters (lights/cube_shadow.h), drawn face
 * by face from the cache's groups of casters (stage 4b of docs/plans/2026-12-17-renderer-pipeline-implementation.md). */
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
  for (const RenderObject &o : world.objects) {
    const RenderMesh *m = world.findMesh(o.mesh);
    if (m == nullptr || m->indices.size() == 0 || !o.visible || !o.castsShadows) {
      continue;
    }
    const Bounds3d b = worldBounds(m->bounds, o.world);
    const double side = longestSide(b);
    if (side > 0.0 && side < best && boundsInView(v, b)) {
      best = side;
      *out = b;
    }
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

void Renderer::fitCubes(const RenderWorld &world, RenderCache &cache, const ViewMatrices &v,
                        const FrameSettings &settings, FrameOutputs *out)
{
  out->cubes.clear();
  cubeFaces_.clear();
  Bounds3d casters;
  for (const RenderCache::CastGroup &g : cache.castGroups()) {
    if (!g.bounds.empty()) {
      casters.add(g.bounds.min);
      casters.add(g.bounds.max);
    }
  }
  const int count = int(world.lights.points.size()) < kMaxPointLights ? int(world.lights.points.size()) : kMaxPointLights;
  uint32_t cube = 0;
  for (int i = 0; i < count; i++) {
    const PointLight &p = world.lights.points[i];
    CubeShadow c;
    if (settings.picture && p.shadowed && p.intensity > 0.0f) {
      const float3 d = p.direction;
      c = fitCube(p.position, casters, {double3(d[0], d[1], d[2]), 0.5 * double(p.spotAngle)});
    }
    out->cubes.append(c);
    if (!c.valid) {
      continue;
    }
    for (int face = 0; face < 6; face++) {
      CubeFace f;
      f.layer = cube * 6 + uint32_t(face);
      f.cull.origin = v.origin;
      f.cull.viewProjection = c.faceViewProjection(face, v.origin);
      GpuCast cast;
      storeRows(cast.viewProj, f.cull.viewProjection);
      out->counts.bytesUploaded += cubeCasts_.set(device_, int(cubeFaces_.size()), &cast);
      cubeFaces_.append(f);
    }
    cube++;
  }
  out->counts.shadowedLights = cube;

  /* "Too coarse": a texel at the smallest caster in view is over a fiftieth of its longest side. */
  Bounds3d smallest;
  if (cube == 0 || !smallestCaster(world, v, &smallest)) {
    return;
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
}

void Renderer::encodeLocalShadows(pipeline::FrameContext &c, WGPUCommandEncoder enc)
{
  Renderer &r = c.renderer;
  for (int k = 0; k < int(r.cubeFaces_.size()); k++) {
    const CubeFace &f = r.cubeFaces_[k];
    r.cubeCasts_.copyTo(enc, k);
    WGPURenderPassDepthStencilAttachment depth = WGPU_RENDER_PASS_DEPTH_STENCIL_ATTACHMENT_INIT;
    depth.view = r.cubeFaceViews_[f.layer];
    depth.depthLoadOp = WGPULoadOp_Clear;
    depth.depthStoreOp = WGPUStoreOp_Store;
    depth.depthClearValue = 0.0f;
    WGPURenderPassDescriptor rp = WGPU_RENDER_PASS_DESCRIPTOR_INIT;
    rp.label = {"cube face", WGPU_STRLEN};
    rp.depthStencilAttachment = &depth;
    WGPURenderPassEncoder pass = wgpuCommandEncoderBeginRenderPass(enc, &rp);
    r.drawCasts(pass, c.cache, CastKind::Cube, f.cull, c.out);
    wgpuRenderPassEncoderEnd(pass);
    wgpuRenderPassEncoderRelease(pass);
  }
  c.out->counts.shadowMaps += uint32_t(r.cubeFaces_.size() / 6);
}

} // namespace forgedcc::render
