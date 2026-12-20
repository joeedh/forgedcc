/* The pass `main`: the picture's radiance, then the background (renderer.h). */
#include "forgedcc/render/renderer.h"

namespace forgedcc::render {

void Renderer::encodeMain(pipeline::FrameContext &c, WGPUCommandEncoder enc)
{
  Renderer &r = c.renderer;
  /* With 4 samples, into the multisampled targets, resolved into `radiance` at the end of the pass. */
  const bool msaa = c.samples > 1;
  const char *colorTarget = msaa ? "color_msaa" : "radiance", *depthTarget = msaa ? "depth_msaa" : "depth_main";
  /* With soft shadows, into four (stage 6c, shaders/soft.slang); never multisampled. */
  const char *const targets[4] = {colorTarget, "formula", "shadowed", "unshadowed"};
  const uint32_t count = r.mainTargets_;
  WGPURenderPassColorAttachment colors[4];
  for (uint32_t i = 0; i < count; i++) {
    colors[i] = WGPU_RENDER_PASS_COLOR_ATTACHMENT_INIT;
    colors[i].view = c.view(targets[i]);
    colors[i].loadOp = WGPULoadOp_Clear;
    colors[i].storeOp = c.store(targets[i]);
    colors[i].clearValue = {0.0, 0.0, 0.0, i == 0 && !c.transparent ? 1.0 : 0.0};
  }
  colors[0].resolveTarget = msaa ? c.view("radiance") : nullptr;
  WGPURenderPassDepthStencilAttachment depth = WGPU_RENDER_PASS_DEPTH_STENCIL_ATTACHMENT_INIT;
  depth.view = c.view(depthTarget);
  depth.depthLoadOp = WGPULoadOp_Clear;
  depth.depthStoreOp = c.store(depthTarget);
  depth.depthClearValue = 0.0f;
  WGPURenderPassDescriptor rp = WGPU_RENDER_PASS_DESCRIPTOR_INIT;
  rp.label = {"main", WGPU_STRLEN};
  rp.colorAttachmentCount = count;
  rp.colorAttachments = colors;
  rp.depthStencilAttachment = &depth;
  WGPURenderPassEncoder pass = wgpuCommandEncoderBeginRenderPass(enc, &rp);
  const PassKind kind = count > 1 ? PassKind::MainSeparate : msaa ? PassKind::MainMsaa : PassKind::Main;
  /* Culled with the camera as it is: a shift of less than half a pixel keeps every pixel's centre in its frustum. The
   * lists culled are counted in sample 0 only. */
  const uint32_t culled = c.out->counts.listsCulled;
  c.out->counts.objectsDrawn = r.drawLists(pass, c.cache, kind, c.camera, c.out);
  if (c.sample > 0) {
    c.out->counts.listsCulled = culled;
  }
  /* The background, after the bundles (which leave the pass's state unset). A transparent one (stage 6d) is what the
   * pass was cleared to: surfaces write alpha 1, so the resolve or the samples' mean leaves their coverage in it. */
  if (!c.transparent) {
    const int sky = count > 1 ? r.skySeparatePipeline_ : msaa ? r.skyMsaaPipeline_ : r.skyPipeline_;
    wgpuRenderPassEncoderSetPipeline(pass, r.pipelines_.render(sky));
    wgpuRenderPassEncoderSetBindGroup(pass, 0, r.viewGroup_, 0, nullptr);
    if (c.cache.valuesGroup() != nullptr) {
      wgpuRenderPassEncoderSetBindGroup(pass, 1, c.cache.valuesGroup(), 0, nullptr);
    }
    if (c.cache.objectGroup() != nullptr) {
      wgpuRenderPassEncoderSetBindGroup(pass, 2, c.cache.objectGroup(), 0, nullptr);
    }
    wgpuRenderPassEncoderSetBindGroup(pass, 3, r.images_.standIn(), 0, nullptr);
    wgpuRenderPassEncoderDraw(pass, 3, 1, 0, 0);
  }
  wgpuRenderPassEncoderEnd(pass);
  wgpuRenderPassEncoderRelease(pass);
}

} // namespace forgedcc::render
