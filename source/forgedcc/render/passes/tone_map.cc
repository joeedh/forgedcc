/* The pass `tone_map`: exposure and a tone map, into tone-mapped floats and sRGB (renderer.h). */
#include "forgedcc/render/pipeline/handles.h"
#include "forgedcc/render/pipeline/plan.h"
#include "forgedcc/render/renderer.h"

namespace forgedcc::render {

namespace {

/* The pool's key for the bind group of `radiance` and the post uniform. */
constexpr uint64_t kPostGroup = 1;

} // namespace

void Renderer::encodeToneMap(pipeline::FrameContext &c, WGPUCommandEncoder enc)
{
  Renderer &r = c.renderer;
  WGPURenderPassColorAttachment colors[2] = {WGPU_RENDER_PASS_COLOR_ATTACHMENT_INIT,
                                             WGPU_RENDER_PASS_COLOR_ATTACHMENT_INIT};
  const char *const names[2] = {"tone_mapped", "display"};
  for (int i = 0; i < 2; i++) {
    colors[i].view = c.view(names[i]);
    colors[i].loadOp = WGPULoadOp_Clear;
    colors[i].storeOp = c.store(names[i]);
    colors[i].clearValue = {0.0, 0.0, 0.0, 1.0};
  }
  /* With back faces marked, the mask is bound too. That group is made each frame, as it holds two pooled textures. */
  WGPUTextureView mask = c.view("back_mask");
  WGPUBindGroup marked = nullptr;
  if (mask != nullptr) {
    marked = pipeline::makeGroup(r.device_, "post, marked", r.postMarkedLayout_.group(0),
                                 {pipeline::viewEntry(0, c.view("radiance")), pipeline::bufferEntry(1, r.post_.buffer()),
                                  pipeline::viewEntry(2, mask)});
  }
  WGPUBindGroup group = marked != nullptr ? marked : c.pool.group(pipeline::targetIndex(c.targets, "radiance"), kPostGroup,
                                     [&r](WGPUTextureView radiance) {
                                       return pipeline::makeGroup(r.device_, "post", r.postLayout_.group(0),
                                                                  {pipeline::viewEntry(0, radiance),
                                                                   pipeline::bufferEntry(1, r.post_.buffer())});
                                     });
  WGPURenderPassDescriptor rp = WGPU_RENDER_PASS_DESCRIPTOR_INIT;
  rp.label = {"post", WGPU_STRLEN};
  rp.colorAttachmentCount = 2;
  rp.colorAttachments = colors;
  WGPURenderPassEncoder pass = wgpuCommandEncoderBeginRenderPass(enc, &rp);
  wgpuRenderPassEncoderSetPipeline(pass, r.pipelines_.render(marked != nullptr ? r.postMarkedPipeline_ : r.postPipeline_));
  wgpuRenderPassEncoderSetBindGroup(pass, 0, group, 0, nullptr);
  wgpuRenderPassEncoderDraw(pass, 3, 1, 0, 0);
  wgpuRenderPassEncoderEnd(pass);
  wgpuRenderPassEncoderRelease(pass);
  if (marked != nullptr) {
    wgpuBindGroupRelease(marked);
  }
}

} // namespace forgedcc::render
