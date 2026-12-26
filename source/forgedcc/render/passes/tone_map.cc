/* The pass `tone_map`: exposure and a tone map, into tone-mapped floats and sRGB (renderer.h). */
#include "forgedcc/render/pipeline/handles.h"
#include "forgedcc/render/pipeline/plan.h"
#include "forgedcc/render/renderer.h"

namespace forgedcc::render {

namespace {

/* The pool's key for the bind group of `radiance` and the post uniform. */
constexpr uint64_t kPostGroup = 1;

} // namespace

const char *Renderer::toneMapSource(uint32_t accumulate) const
{
  if (mainTargets_ > 1 || environmentShadows_) {
    return "radiance_mean";
  }
  return accumulate > 1 ? sumTarget("radiance", accumulate - 1) : "radiance";
}

void Renderer::encodeToneMap(pipeline::FrameContext &c, WGPUCommandEncoder enc)
{
  Renderer &r = c.renderer;
  WGPURenderPassColorAttachment colors[2] = {WGPU_RENDER_PASS_COLOR_ATTACHMENT_INIT,
                                             WGPU_RENDER_PASS_COLOR_ATTACHMENT_INIT};
  /* With sharpening, the display picture is the pass `sharpen`'s to make, from this one (stage 3b). */
  const char *const names[2] = {"tone_mapped", c.view("display_soft") != nullptr ? "display_soft" : "display"};
  for (int i = 0; i < 2; i++) {
    colors[i].view = c.view(names[i]);
    colors[i].loadOp = WGPULoadOp_Load; /* every pixel is drawn; a clear can win (docs/renderer/frame.md) */
    colors[i].storeOp = c.store(names[i]);
  }
  /* With back faces marked, the mask is bound too. That group is made each frame, as it holds two pooled textures. */
  WGPUTextureView mask = c.view("back_mask");
  /* Stage 5: with accumulated samples, the last sample's sums; the post uniform divides them by the samples. With soft
   * shadows, or shadows from the environment, the mean that the pass `combine` made (stages 6c and 7). */
  const bool summed = c.accumulate > 1;
  const char *hdr = r.toneMapSource(c.accumulate);
  WGPUTextureView factor = c.view(summed ? Renderer::sumTarget("factor", c.accumulate - 1) : "factor");
  WGPUBindGroup marked = nullptr;
  if (factor != nullptr) {
    /* With lines (stage 3b): their factor, and the mask or a 1×1 stand-in; made each frame too. */
    marked = pipeline::makeGroup(r.device_, "post, lines", r.postLinesLayout_.group(0),
                                 {pipeline::viewEntry(0, c.view(hdr)), pipeline::bufferEntry(1, r.post_.buffer()),
                                  pipeline::viewEntry(2, mask != nullptr ? mask : r.noMaskView_),
                                  pipeline::viewEntry(3, factor)});
  }
  else if (mask != nullptr) {
    marked = pipeline::makeGroup(r.device_, "post, marked", r.postMarkedLayout_.group(0),
                                 {pipeline::viewEntry(0, c.view(hdr)), pipeline::bufferEntry(1, r.post_.buffer()),
                                  pipeline::viewEntry(2, mask)});
  }
  WGPUBindGroup group = marked != nullptr ? marked : c.pool.group(pipeline::targetIndex(c.targets, hdr), kPostGroup,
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
  const int pipeline = factor != nullptr ? r.postLinesPipeline_ : mask != nullptr ? r.postMarkedPipeline_ : r.postPipeline_;
  wgpuRenderPassEncoderSetPipeline(pass, r.pipelines_.render(pipeline));
  wgpuRenderPassEncoderSetBindGroup(pass, 0, group, 0, nullptr);
  wgpuRenderPassEncoderDraw(pass, 3, 1, 0, 0);
  wgpuRenderPassEncoderEnd(pass);
  wgpuRenderPassEncoderRelease(pass);
  if (marked != nullptr) {
    wgpuBindGroupRelease(marked);
  }
}

} // namespace forgedcc::render
