/* The passes of an accumulated frame with soft shadows (renderer.h; stage 6c of
 * docs/plans/2026-12-17-renderer-pipeline-implementation.md): the running sums of the main pass's four targets, two at
 * a time, since WebGPU allows 32 color bytes a sample (`average` for radiance and formula, `average_ratio` for the
 * other two), and `combine`, which makes the samples' mean of the sums once all are drawn. */
#include "forgedcc/render/formats.h"
#include "forgedcc/render/gpu_data.h"
#include "forgedcc/render/pipeline/handles.h"
#include "forgedcc/render/pipeline/plan.h"
#include "forgedcc/render/renderer.h"

#include <cstring>

namespace forgedcc::render {

using coredcc::Status;
using namespace pipeline;

Status Renderer::initCombine()
{
  using namespace gpu;
  const WGPUShaderStage frag = WGPUShaderStage_Fragment;
  const WGPUTextureSampleType unfilterable = WGPUTextureSampleType_UnfilterableFloat;
  const WGPUTextureViewDimension d2 = WGPUTextureViewDimension_2D;
  Status s = averageTwoLayout_.init(device_,
                                    {textureEntry(0, 0, d2, unfilterable, frag), textureEntry(0, 1, d2, unfilterable, frag),
                                     textureEntry(0, 2, d2, unfilterable, frag), textureEntry(0, 3, d2, unfilterable, frag)},
                                    "average two");
  if (s.ok()) {
    s = compileForLayout(device_, compiler_, "average",
                         {"fullscreenVertex", "averageTwoFirstFragment", "averageTwoFragment"}, averageTwoLayout_,
                         &averageTwoModule_);
  }
  if (s.ok()) {
    s = combineLayout_.init(device_,
                            {textureEntry(0, 0, d2, unfilterable, frag), textureEntry(0, 1, d2, unfilterable, frag),
                             textureEntry(0, 2, d2, unfilterable, frag), textureEntry(0, 3, d2, unfilterable, frag),
                             uniformEntry(0, 4, frag, sizeof(GpuPost))},
                            "combine");
  }
  if (s.ok()) {
    s = compileForLayout(device_, compiler_, "combine", {"fullscreenVertex", "combineFragment"}, combineLayout_,
                         &combineModule_);
  }
  return s;
}

void Renderer::addCombinePipelines()
{
  WGPURenderPipelineDescriptor desc = WGPU_RENDER_PIPELINE_DESCRIPTOR_INIT;
  WGPUFragmentState frag = WGPU_FRAGMENT_STATE_INIT;
  WGPUColorTargetState targets[2] = {WGPU_COLOR_TARGET_STATE_INIT, WGPU_COLOR_TARGET_STATE_INIT};
  targets[0].format = targets[1].format = kSumFormat;
  desc.layout = averageTwoLayout_.pipelineLayout();
  desc.vertex.module = frag.module = averageTwoModule_;
  desc.vertex.entryPoint = {"fullscreenVertex", WGPU_STRLEN};
  desc.fragment = &frag;
  frag.targets = targets;
  frag.targetCount = 2;
  desc.label = {"average two, sample 0", WGPU_STRLEN};
  frag.entryPoint = {"averageTwoFirstFragment", WGPU_STRLEN};
  averageTwoPipelines_[0] = pipelines_.addRender(desc);
  desc.label = {"average two", WGPU_STRLEN};
  frag.entryPoint = {"averageTwoFragment", WGPU_STRLEN};
  averageTwoPipelines_[1] = pipelines_.addRender(desc);

  targets[0].format = kHdrFormat;
  desc.label = {"combine", WGPU_STRLEN};
  desc.layout = combineLayout_.pipelineLayout();
  desc.vertex.module = frag.module = combineModule_;
  frag.entryPoint = {"combineFragment", WGPU_STRLEN};
  frag.targetCount = 1;
  combinePipeline_ = pipelines_.addRender(desc);
}

void Renderer::encodeAverageRatio(FrameContext &c, WGPUCommandEncoder enc)
{
  encodeTwoSums(c, enc, "shadowed", "unshadowed");
}

void Renderer::encodeTwoSums(FrameContext &c, WGPUCommandEncoder enc, const char *first, const char *second)
{
  Renderer &r = c.renderer;
  const char *const drawn[2] = {first, second};
  WGPURenderPassColorAttachment colors[2];
  for (int i = 0; i < 2; i++) {
    const char *into = sumTarget(drawn[i], c.sample);
    colors[i] = WGPU_RENDER_PASS_COLOR_ATTACHMENT_INIT;
    colors[i].view = c.view(into);
    colors[i].loadOp = WGPULoadOp_Clear;
    colors[i].storeOp = c.store(into);
    colors[i].clearValue = {0.0, 0.0, 0.0, 0.0};
  }
  /* Made each sample, as encodeAnyAverage's. Sample 0 binds the other sums without reading them. */
  WGPUBindGroup group = makeGroup(r.device_, "average two", r.averageTwoLayout_.group(0),
                                  {viewEntry(0, c.view(first)), viewEntry(1, c.view(sumTarget(first, c.sample + 1))),
                                   viewEntry(2, c.view(second)), viewEntry(3, c.view(sumTarget(second, c.sample + 1)))});
  WGPURenderPassDescriptor rp = WGPU_RENDER_PASS_DESCRIPTOR_INIT;
  rp.label = {strcmp(first, "radiance") == 0 ? "average" : "average ratio", WGPU_STRLEN};
  rp.colorAttachmentCount = 2;
  rp.colorAttachments = colors;
  WGPURenderPassEncoder pass = wgpuCommandEncoderBeginRenderPass(enc, &rp);
  wgpuRenderPassEncoderSetPipeline(pass, r.pipelines_.render(r.averageTwoPipelines_[c.sample > 0 ? 1 : 0]));
  wgpuRenderPassEncoderSetBindGroup(pass, 0, group, 0, nullptr);
  wgpuRenderPassEncoderDraw(pass, 3, 1, 0, 0);
  wgpuRenderPassEncoderEnd(pass);
  wgpuRenderPassEncoderRelease(pass);
  wgpuBindGroupRelease(group);
}

void Renderer::encodeCombine(FrameContext &c, WGPUCommandEncoder enc)
{
  Renderer &r = c.renderer;
  const uint32_t last = c.accumulate - 1;
  /* Without soft shadows there is one sum: noAo_ stands in for the others, a texel whose red, green and blue are 0. */
  auto sum = [&](const char *of) { return r.mainTargets_ > 1 ? c.view(sumTarget(of, last)) : r.noAoView_; };
  WGPURenderPassColorAttachment color = WGPU_RENDER_PASS_COLOR_ATTACHMENT_INIT;
  color.view = c.view("radiance_mean");
  color.loadOp = WGPULoadOp_Clear;
  color.storeOp = c.store("radiance_mean");
  color.clearValue = {0.0, 0.0, 0.0, 1.0};
  WGPUBindGroup group =
      makeGroup(r.device_, "combine", r.combineLayout_.group(0),
                {viewEntry(0, c.view(sumTarget("radiance", last))), viewEntry(1, sum("formula")),
                 viewEntry(2, sum("shadowed")), viewEntry(3, sum("unshadowed")),
                 bufferEntry(4, r.post_.buffer())});
  WGPURenderPassDescriptor rp = WGPU_RENDER_PASS_DESCRIPTOR_INIT;
  rp.label = {"combine", WGPU_STRLEN};
  rp.colorAttachmentCount = 1;
  rp.colorAttachments = &color;
  WGPURenderPassEncoder pass = wgpuCommandEncoderBeginRenderPass(enc, &rp);
  wgpuRenderPassEncoderSetPipeline(pass, r.pipelines_.render(r.combinePipeline_));
  wgpuRenderPassEncoderSetBindGroup(pass, 0, group, 0, nullptr);
  wgpuRenderPassEncoderDraw(pass, 3, 1, 0, 0);
  wgpuRenderPassEncoderEnd(pass);
  wgpuRenderPassEncoderRelease(pass);
  wgpuBindGroupRelease(group);
}

} // namespace forgedcc::render
