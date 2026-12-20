/* Ambient occlusion (renderer.h; stage 3a of docs/plans/2026-12-17-renderer-pipeline-implementation.md): the passes
 * `ao` and `ao_blur`, the texture group 0 binds, the view's fields, and the warning when it can't show. */
#include "forgedcc/render/formats.h"
#include "forgedcc/render/pipeline/handles.h"
#include "forgedcc/render/pipeline/plan.h"
#include "forgedcc/render/renderer.h"

#include <algorithm>
#include <cmath>

namespace forgedcc::render {

using coredcc::Status;
using litestl::util::string;
using namespace pipeline;

namespace {

/* The pool's key for the blur's bind group of `ao_raw` and the view. */
constexpr uint64_t kAoBlurGroup = 2;
/* The automatic radius, as a fraction of the drawn objects' bounds' diagonal. */
constexpr double kAutoRadius = 0.05;
/* The warning's threshold: the environment's mean irradiance against the brightest direct light's. */
constexpr double kWeakEnvironment = 0.1;

void drawFullscreen(WGPURenderPassEncoder pass, WGPURenderPipeline pipeline, WGPUBindGroup group)
{
  wgpuRenderPassEncoderSetPipeline(pass, pipeline);
  wgpuRenderPassEncoderSetBindGroup(pass, 0, group, 0, nullptr);
  wgpuRenderPassEncoderDraw(pass, 3, 1, 0, 0);
  wgpuRenderPassEncoderEnd(pass);
  wgpuRenderPassEncoderRelease(pass);
}

} // namespace

Status Renderer::makeAoTexture(uint32_t width, uint32_t height)
{
  aoWidth_ = (width + 1) / 2;
  aoHeight_ = (height + 1) / 2;
  if (aoWidth_ <= aoTextureWidth_ && aoHeight_ <= aoTextureHeight_) {
    return Status();
  }
  const uint32_t w = std::max(aoWidth_, aoTextureWidth_), h = std::max(aoHeight_, aoTextureHeight_);
  release(viewGroup_, wgpuBindGroupRelease);
  release(aoView_, wgpuTextureViewRelease);
  destroyTexture(aoTexture_);
  aoTextureWidth_ = aoTextureHeight_ = 0;
  viewGroupsStale_ = true;
  device_.pushErrorScopes();
  aoTexture_ = makeTexture(device_, "ao", w, h, kAoFormat,
                           WGPUTextureUsage(WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_TextureBinding |
                                            WGPUTextureUsage_CopySrc));
  aoView_ = wgpuTextureCreateView(aoTexture_, nullptr);
  Status s = device_.popErrorScopes("the AO texture");
  if (s.ok()) {
    aoTextureWidth_ = w;
    aoTextureHeight_ = h;
  }
  return s;
}

float Renderer::aoRadius(const RenderWorld &world, const AoSettings &ao) const
{
  if (ao.radius > 0.0f) {
    return ao.radius;
  }
  const Bounds3d b = world.sceneBounds();
  if (b.empty()) {
    return 1.0f;
  }
  const double3 d = b.max - b.min;
  const double radius = kAutoRadius * std::sqrt(d.dot(d));
  return radius > 0.0 ? float(radius) : 1.0f;
}

void Renderer::storeAo(GpuView *view, const AoSettings &ao, float radius, uint32_t width, uint32_t height,
                       uint32_t textureWidth, uint32_t textureHeight)
{
  view->ao[0] = radius;
  view->ao[1] = ao.strength;
  view->ao[2] = 1.0f;
  view->ao[3] = 0.0f;
  view->aoSize[0] = float(width);
  view->aoSize[1] = float(height);
  view->aoSize[2] = 1.0f / float(textureWidth);
  view->aoSize[3] = 1.0f / float(textureHeight);
}

/* The environment's mean irradiance is its harmonics' constant term times Y00. The direct light's is the sun's
 * intensity, or a point light's at the centre of the drawn objects' bounds (no nearer than 1% of their diagonal). */
string Renderer::aoTooWeak(const RenderWorld &world) const
{
  const float3 w = world.shading.luminance;
  const double weights = double(w[0]) + double(w[1]) + double(w[2]);
  auto luminance = [&](double r, double g, double b) { return (w[0] * r + w[1] * g + w[2] * b) / weights; };
  const RenderLights &l = world.lights;
  const double3 &c0 = environment_.irradiance().c[0];
  const double environment = luminance(c0[0], c0[1], c0[2]) * 0.28209479177387814 * l.environment.intensity;
  double direct = l.sun.intensity * luminance(l.sun.color[0], l.sun.color[1], l.sun.color[2]);
  const Bounds3d b = world.sceneBounds();
  if (!b.empty()) {
    const double3 centre = (b.min + b.max) * 0.5, size = b.max - b.min;
    const double nearest = std::max(0.01 * std::sqrt(size.dot(size)), 1e-6);
    for (const PointLight &p : l.points) {
      const double3 d = p.position - centre;
      const double d2 = std::max(d.dot(d), nearest * nearest);
      direct = std::max(direct, p.radiantIntensity() * luminance(p.color[0], p.color[1], p.color[2]) / d2);
    }
  }
  if (direct > 0.0 && environment < kWeakEnvironment * direct) {
    return "Ambient occlusion is on, but the environment light is too weak to show it. Raise the environment's "
           "brightness.";
  }
  return string();
}

void Renderer::encodeAo(FrameContext &c, WGPUCommandEncoder enc)
{
  Renderer &r = c.renderer;
  WGPURenderPassColorAttachment color = WGPU_RENDER_PASS_COLOR_ATTACHMENT_INIT;
  color.view = c.view("ao_raw");
  color.loadOp = WGPULoadOp_Clear;
  color.storeOp = c.store("ao_raw");
  color.clearValue = {1.0, 0.0, 0.0, 0.0};
  /* Made each frame: it holds two pooled textures. */
  WGPUBindGroup group = makeGroup(r.device_, "ao", r.aoLayout_.group(0),
                                  {bufferEntry(0, r.view_.buffer()), viewEntry(1, c.view("depth")),
                                   viewEntry(2, c.view("normal"))});
  WGPURenderPassDescriptor rp = WGPU_RENDER_PASS_DESCRIPTOR_INIT;
  rp.label = {"ao", WGPU_STRLEN};
  rp.colorAttachmentCount = 1;
  rp.colorAttachments = &color;
  drawFullscreen(wgpuCommandEncoderBeginRenderPass(enc, &rp), r.pipelines_.render(r.aoPipeline_), group);
  wgpuBindGroupRelease(group);
}

void Renderer::encodeAoBlur(FrameContext &c, WGPUCommandEncoder enc)
{
  Renderer &r = c.renderer;
  WGPURenderPassColorAttachment color = WGPU_RENDER_PASS_COLOR_ATTACHMENT_INIT;
  color.view = r.aoView_;
  color.loadOp = WGPULoadOp_Clear;
  color.storeOp = WGPUStoreOp_Store;
  color.clearValue = {1.0, 0.0, 0.0, 0.0};
  WGPUBindGroup group = c.pool.group(targetIndex(c.targets, "ao_raw"), kAoBlurGroup, [&r](WGPUTextureView raw) {
    return makeGroup(r.device_, "ao blur", r.aoBlurLayout_.group(0),
                     {bufferEntry(0, r.view_.buffer()), viewEntry(1, raw)});
  });
  WGPURenderPassDescriptor rp = WGPU_RENDER_PASS_DESCRIPTOR_INIT;
  rp.label = {"ao blur", WGPU_STRLEN};
  rp.colorAttachmentCount = 1;
  rp.colorAttachments = &color;
  WGPURenderPassEncoder pass = wgpuCommandEncoderBeginRenderPass(enc, &rp);
  /* The texture may be larger than this frame's half size: only that corner is drawn, and read. */
  wgpuRenderPassEncoderSetViewport(pass, 0.0f, 0.0f, float(r.aoWidth_), float(r.aoHeight_), 0.0f, 1.0f);
  wgpuRenderPassEncoderSetScissorRect(pass, 0, 0, r.aoWidth_, r.aoHeight_);
  drawFullscreen(pass, r.pipelines_.render(r.aoBlurPipeline_), group);
}

} // namespace forgedcc::render
