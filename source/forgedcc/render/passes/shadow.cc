/* The pass `sun_shadow`: the groups of casters from the sun into its map (renderer.h), through cast.slang and a layout
 * of its own (docs/renderer/shadows.md). And `environment_shadow`: the
 * same along each sample's direction into the environment (stage 7). */
#include "forgedcc/render/renderer.h"

#include "forgedcc/render/formats.h"
#include "forgedcc/render/gpu_data.h"
#include "forgedcc/render/pipeline/handles.h"

namespace forgedcc::render {

using coredcc::Status;
using namespace pipeline;

Status Renderer::initCast()
{
  using namespace gpu;
  /* Group 1 holds the cache's object group, made with mainLayout_'s group 2: the same entry, visibility included. */
  Status s = castLayout_.init(device_,
                              {uniformEntry(0, 0, WGPUShaderStage_Vertex, sizeof(GpuCast)),
                               storageBufferEntry(1, 0, true, kVertexFragment),
                               storageBufferEntry(1, 1, true, kVertexFragment)},
                              "cast");
  if (s.ok()) {
    s = compileForLayout(device_, compiler_, "cast", {"castVertex"}, castLayout_, &castModule_);
  }
  if (s.ok()) {
    s = sunCasts_.init(device_, "sun casters", sizeof(GpuCast), 1);
  }
  if (!s.ok()) {
    return s;
  }
  device_.pushErrorScopes();
  sunCastGroup_ = makeGroup(device_, "sun casters", castLayout_.group(0), {bufferEntry(0, sunCasts_.buffer())});
  return device_.popErrorScopes("the sun casters' group");
}

void Renderer::encodeShadow(pipeline::FrameContext &c, WGPUCommandEncoder enc)
{
  Renderer &r = c.renderer;
  /* A sun with an angle has a matrix a sample (stage 6c). */
  const uint32_t which = c.sample < r.sunViews_.size() ? c.sample : 0;
  const ShadowView &seen = r.sunViews_[int(which)];
  if (!seen.split) {
    r.encodeSunMap(c, enc, "shadow", r.shadowMapView_, which, &seen.viewProjection);
    return;
  }
  bool clears = true;
  for (uint32_t i = 0; i < kSunQuarters; i++) {
    if (seen.quarters[i].valid) {
      r.encodeSunMap(c, enc, "shadow quarter", r.shadowMapView_, which * kSunQuarters + i,
                     &seen.quarters[i].viewProjection, int(i), clears);
      clears = false;
    }
  }
}

/* The sun's bundles and bias into a map of its own. The map is only cleared when nothing in view can receive. */
void Renderer::encodeEnvironmentShadow(pipeline::FrameContext &c, WGPUCommandEncoder enc)
{
  Renderer &r = c.renderer;
  const bool any = c.sample < r.environmentViews_.size();
  r.encodeSunMap(c, enc, "environment shadow", r.environmentMapView_, r.environmentCasts_ + c.sample,
                 any ? &r.environmentViews_[int(c.sample)] : nullptr);
}

/* Without @p seen the map is only cleared. */
void Renderer::encodeSunMap(pipeline::FrameContext &c, WGPUCommandEncoder enc, const char *label, WGPUTextureView map,
                            uint32_t record, const Mat4d *seen, int quarter, bool clears)
{
  if (seen != nullptr) {
    sunCasts_.copyTo(enc, record);
  }
  WGPURenderPassDepthStencilAttachment depth = WGPU_RENDER_PASS_DEPTH_STENCIL_ATTACHMENT_INIT;
  depth.view = map;
  depth.depthLoadOp = clears ? WGPULoadOp_Clear : WGPULoadOp_Load;
  depth.depthStoreOp = WGPUStoreOp_Store;
  depth.depthClearValue = 0.0f;
  WGPURenderPassDescriptor rp = WGPU_RENDER_PASS_DESCRIPTOR_INIT;
  rp.label = {label, WGPU_STRLEN};
  rp.depthStencilAttachment = &depth;
  WGPURenderPassEncoder pass = wgpuCommandEncoderBeginRenderPass(enc, &rp);
  if (quarter >= 0) {
    const uint32_t n = shadowMapSize_ / kSunQuarterSide;
    const uint32_t x = uint32_t(quarter) % kSunQuarterSide * n, y = uint32_t(quarter) / kSunQuarterSide * n;
    wgpuRenderPassEncoderSetViewport(pass, float(x), float(y), float(n), float(n), 0.0f, 1.0f);
    wgpuRenderPassEncoderSetScissorRect(pass, x, y, n, n);
  }
  if (seen != nullptr) {
    ViewMatrices cull = c.sun;
    cull.viewProjection = *seen;
    drawCasts(pass, c.cache, CastKind::Sun, cull, c.out);
    c.out->counts.shadowMaps++;
  }
  wgpuRenderPassEncoderEnd(pass);
  wgpuRenderPassEncoderRelease(pass);
}

} // namespace forgedcc::render
