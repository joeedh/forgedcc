/* The passes `prepass` and `prepass_faces`: linear depth, world normals, ids and, in the second, face numbers,
 * which copy it is and the triangle's own plane; one sample (renderer.h). */
#include "forgedcc/render/renderer.h"

namespace forgedcc::render {

void Renderer::encodeAnyPrepass(pipeline::FrameContext &c, WGPUCommandEncoder enc, bool faces)
{
  WGPURenderPassColorAttachment colors[6] = {
      WGPU_RENDER_PASS_COLOR_ATTACHMENT_INIT, WGPU_RENDER_PASS_COLOR_ATTACHMENT_INIT,
      WGPU_RENDER_PASS_COLOR_ATTACHMENT_INIT, WGPU_RENDER_PASS_COLOR_ATTACHMENT_INIT,
      WGPU_RENDER_PASS_COLOR_ATTACHMENT_INIT, WGPU_RENDER_PASS_COLOR_ATTACHMENT_INIT};
  const char *const names[6] = {"depth", "normal", "id", "face", "copy", "plane"};
  const int count = faces ? 6 : 3;
  for (int i = 0; i < count; i++) {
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
  rp.label = {faces ? "prepass with faces" : "prepass", WGPU_STRLEN};
  rp.colorAttachmentCount = size_t(count);
  rp.colorAttachments = colors;
  rp.depthStencilAttachment = &depth;
  WGPURenderPassEncoder pass = wgpuCommandEncoderBeginRenderPass(enc, &rp);
  c.renderer.drawLists(pass, c.cache, faces ? PassKind::PrepassFaces : PassKind::Prepass, c.camera, c.out);
  wgpuRenderPassEncoderEnd(pass);
  wgpuRenderPassEncoderRelease(pass);
}

void Renderer::encodePrepass(pipeline::FrameContext &c, WGPUCommandEncoder enc)
{
  encodeAnyPrepass(c, enc, false);
}

void Renderer::encodePrepassFaces(pipeline::FrameContext &c, WGPUCommandEncoder enc)
{
  encodeAnyPrepass(c, enc, true);
}

} // namespace forgedcc::render
