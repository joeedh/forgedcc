/* The pass `back_faces` (renderer.h; stage 2b of docs/plans/2026-12-17-renderer-pipeline-implementation.md): the
 * lists with front faces culled, against the prepass's depth, which it reads and doesn't write, into the mask. */
#include "forgedcc/render/renderer.h"

namespace forgedcc::render {

void Renderer::encodeBackFaces(pipeline::FrameContext &c, WGPUCommandEncoder enc)
{
  WGPURenderPassColorAttachment mask = WGPU_RENDER_PASS_COLOR_ATTACHMENT_INIT;
  mask.view = c.view("back_mask");
  mask.loadOp = WGPULoadOp_Clear;
  mask.storeOp = c.store("back_mask");
  mask.clearValue = {0.0, 0.0, 0.0, 0.0};
  WGPURenderPassDepthStencilAttachment depth = WGPU_RENDER_PASS_DEPTH_STENCIL_ATTACHMENT_INIT;
  depth.view = c.view("prepass_depth");
  depth.depthReadOnly = true;
  WGPURenderPassDescriptor rp = WGPU_RENDER_PASS_DESCRIPTOR_INIT;
  rp.label = {"back faces", WGPU_STRLEN};
  rp.colorAttachmentCount = 1;
  rp.colorAttachments = &mask;
  rp.depthStencilAttachment = &depth;
  WGPURenderPassEncoder pass = wgpuCommandEncoderBeginRenderPass(enc, &rp);
  c.renderer.drawLists(pass, c.cache, PassKind::BackFaces, c.camera, c.out);
  wgpuRenderPassEncoderEnd(pass);
  wgpuRenderPassEncoderRelease(pass);
}

} // namespace forgedcc::render
