/* The pass `sun_shadow`: the groups of casters from the sun into its map (renderer.h), through cast.slang and a layout
 * of its own (stage 4a of docs/plans/2026-12-17-renderer-pipeline-implementation.md). */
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
                               storageBufferEntry(1, 0, true, kVertexFragment)},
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
  ViewMatrices cull = c.sun;
  cull.viewProjection = r.sunViews_[int(which)];
  r.sunCasts_.copyTo(enc, which);
  WGPURenderPassDepthStencilAttachment depth = WGPU_RENDER_PASS_DEPTH_STENCIL_ATTACHMENT_INIT;
  depth.view = r.shadowMapView_;
  depth.depthLoadOp = WGPULoadOp_Clear;
  depth.depthStoreOp = WGPUStoreOp_Store;
  depth.depthClearValue = 0.0f;
  WGPURenderPassDescriptor rp = WGPU_RENDER_PASS_DESCRIPTOR_INIT;
  rp.label = {"shadow", WGPU_STRLEN};
  rp.depthStencilAttachment = &depth;
  WGPURenderPassEncoder pass = wgpuCommandEncoderBeginRenderPass(enc, &rp);
  r.drawCasts(pass, c.cache, CastKind::Sun, cull, c.out);
  c.out->counts.shadowMaps++;
  wgpuRenderPassEncoderEnd(pass);
  wgpuRenderPassEncoderRelease(pass);
}

} // namespace forgedcc::render
