/* The pass `main`: the picture's radiance, then the background (renderer.h). */
#include "forgedcc/render/renderer.h"

namespace forgedcc::render {

void Renderer::encodeMain(pipeline::FrameContext &c, WGPUCommandEncoder enc)
{
  Renderer &r = c.renderer;
  /* With 4 samples, into the multisampled targets, resolved into `radiance` at the end of the pass. */
  const bool msaa = c.samples > 1;
  const char *colorTarget = msaa ? "color_msaa" : "radiance", *depthTarget = msaa ? "depth_msaa" : "depth_main";
  WGPURenderPassColorAttachment color = WGPU_RENDER_PASS_COLOR_ATTACHMENT_INIT;
  color.view = c.view(colorTarget);
  color.resolveTarget = msaa ? c.view("radiance") : nullptr;
  color.loadOp = WGPULoadOp_Clear;
  color.storeOp = c.store(colorTarget);
  color.clearValue = {0.0, 0.0, 0.0, 1.0};
  WGPURenderPassDepthStencilAttachment depth = WGPU_RENDER_PASS_DEPTH_STENCIL_ATTACHMENT_INIT;
  depth.view = c.view(depthTarget);
  depth.depthLoadOp = WGPULoadOp_Clear;
  depth.depthStoreOp = c.store(depthTarget);
  depth.depthClearValue = 0.0f;
  WGPURenderPassDescriptor rp = WGPU_RENDER_PASS_DESCRIPTOR_INIT;
  rp.label = {"main", WGPU_STRLEN};
  rp.colorAttachmentCount = 1;
  rp.colorAttachments = &color;
  rp.depthStencilAttachment = &depth;
  WGPURenderPassEncoder pass = wgpuCommandEncoderBeginRenderPass(enc, &rp);
  /* Culled with the camera as it is: a shift of less than half a pixel keeps every pixel's centre in its frustum. The
   * lists culled are counted in sample 0 only. */
  const uint32_t culled = c.out->counts.listsCulled;
  c.out->counts.objectsDrawn = r.drawLists(pass, c.cache, msaa ? PassKind::MainMsaa : PassKind::Main, c.camera, c.out);
  if (c.sample > 0) {
    c.out->counts.listsCulled = culled;
  }
  /* The background, after the bundles (which leave the pass's state unset). */
  wgpuRenderPassEncoderSetPipeline(pass, r.pipelines_.render(msaa ? r.skyMsaaPipeline_ : r.skyPipeline_));
  wgpuRenderPassEncoderSetBindGroup(pass, 0, r.viewGroup_, 0, nullptr);
  if (c.cache.valuesGroup() != nullptr) {
    wgpuRenderPassEncoderSetBindGroup(pass, 1, c.cache.valuesGroup(), 0, nullptr);
  }
  if (c.cache.objectGroup() != nullptr) {
    wgpuRenderPassEncoderSetBindGroup(pass, 2, c.cache.objectGroup(), 0, nullptr);
  }
  wgpuRenderPassEncoderDraw(pass, 3, 1, 0, 0);
  wgpuRenderPassEncoderEnd(pass);
  wgpuRenderPassEncoderRelease(pass);
}

} // namespace forgedcc::render
