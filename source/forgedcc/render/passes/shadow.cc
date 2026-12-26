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
  const uint32_t maps = r.sunMaps_;
  const uint32_t which = c.sample * maps < r.sunViews_.size() ? c.sample * maps : 0;
  for (uint32_t k = 0; k < maps; k++) {
    r.encodeSunMap(c, enc, "shadow", r.shadowMapView_, which + k, &r.sunViews_[int(which + k)], k, maps);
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

/* The casters through record @p record of sunCasts_, whose matrix is @p seen, into @p map; none when it is null. */
void Renderer::encodeSunMap(pipeline::FrameContext &c, WGPUCommandEncoder enc, const char *label, WGPUTextureView map,
                            uint32_t record, const Mat4d *seen, uint32_t which, uint32_t maps)
{
  if (seen != nullptr) {
    sunCasts_.copyTo(enc, record);
  }
  WGPURenderPassDepthStencilAttachment depth = WGPU_RENDER_PASS_DEPTH_STENCIL_ATTACHMENT_INIT;
  depth.view = map;
  /* The first of several maps in one texture clears it all. */
  depth.depthLoadOp = which == 0 ? WGPULoadOp_Clear : WGPULoadOp_Load;
  depth.depthStoreOp = WGPUStoreOp_Store;
  depth.depthClearValue = 0.0f;
  WGPURenderPassDescriptor rp = WGPU_RENDER_PASS_DESCRIPTOR_INIT;
  rp.label = {label, WGPU_STRLEN};
  rp.depthStencilAttachment = &depth;
  WGPURenderPassEncoder pass = wgpuCommandEncoderBeginRenderPass(enc, &rp);
  if (maps > 1) {
    const uint32_t size = shadowMapSize_, x = (which % 2) * size, y = (which / 2) * size;
    wgpuRenderPassEncoderSetViewport(pass, float(x), float(y), float(size), float(size), 0.0f, 1.0f);
    wgpuRenderPassEncoderSetScissorRect(pass, x, y, size, size);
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
