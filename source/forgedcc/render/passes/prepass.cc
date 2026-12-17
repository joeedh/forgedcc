/* The pass `prepass`: linear depth, world normals and ids, one sample (renderer.h). */
#include "forgedcc/render/renderer.h"

namespace forgedcc::render {

void Renderer::encodePrepass(pipeline::FrameContext &c, WGPUCommandEncoder enc)
{
  WGPURenderPassColorAttachment colors[3] = {WGPU_RENDER_PASS_COLOR_ATTACHMENT_INIT,
                                             WGPU_RENDER_PASS_COLOR_ATTACHMENT_INIT,
                                             WGPU_RENDER_PASS_COLOR_ATTACHMENT_INIT};
  const char *const names[3] = {"depth", "normal", "id"};
  for (int i = 0; i < 3; i++) {
    colors[i].view = c.view(names[i]);
    colors[i].loadOp = WGPULoadOp_Clear;
    colors[i].storeOp = c.store(names[i]);
    colors[i].clearValue = {0.0, 0.0, 0.0, 0.0};
  }
  WGPURenderPassDepthStencilAttachment depth = WGPU_RENDER_PASS_DEPTH_STENCIL_ATTACHMENT_INIT;
  depth.view = c.view("prepass_depth");
  depth.depthLoadOp = WGPULoadOp_Clear;
  depth.depthStoreOp = c.store("prepass_depth");
  depth.depthClearValue = 0.0f;
  WGPURenderPassDescriptor rp = WGPU_RENDER_PASS_DESCRIPTOR_INIT;
  rp.label = {"prepass", WGPU_STRLEN};
  rp.colorAttachmentCount = 3;
  rp.colorAttachments = colors;
  rp.depthStencilAttachment = &depth;
  WGPURenderPassEncoder pass = wgpuCommandEncoderBeginRenderPass(enc, &rp);
  c.renderer.drawLists(pass, c.cache, PassKind::Prepass, c.camera, c.out);
  wgpuRenderPassEncoderEnd(pass);
  wgpuRenderPassEncoderRelease(pass);
}

} // namespace forgedcc::render
