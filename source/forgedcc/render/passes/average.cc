/* The passes `average` and `average_lines` (renderer.h; stage 5 of
 * docs/plans/2026-12-17-renderer-pipeline-implementation.md): with accumulate above 1, each sample adds its radiance,
 * and its lines' factor, to a running sum (shaders/average.slang). Sample i writes sumTarget(name, i) from the other
 * one, which sample i − 1 wrote; sample 0 copies its own. The tone map reads the last sample's sums over N. */
#include "forgedcc/render/formats.h"
#include "forgedcc/render/pipeline/handles.h"
#include "forgedcc/render/pipeline/plan.h"
#include "forgedcc/render/renderer.h"

namespace forgedcc::render {

using coredcc::Status;
using namespace pipeline;

Status Renderer::initAverage()
{
  using namespace gpu;
  const WGPUShaderStage frag = WGPUShaderStage_Fragment;
  const WGPUTextureSampleType unfilterable = WGPUTextureSampleType_UnfilterableFloat;
  const WGPUTextureViewDimension d2 = WGPUTextureViewDimension_2D;
  Status s = averageLayout_.init(
      device_, {textureEntry(0, 0, d2, unfilterable, frag), textureEntry(0, 1, d2, unfilterable, frag)}, "average");
  if (s.ok()) {
    s = compileForLayout(device_, compiler_, "average", {"fullscreenVertex", "averageFirstFragment", "averageFragment"},
                         averageLayout_, &averageModule_);
  }
  return s;
}

void Renderer::addAveragePipelines()
{
  WGPURenderPipelineDescriptor desc = WGPU_RENDER_PIPELINE_DESCRIPTOR_INIT;
  WGPUFragmentState frag = WGPU_FRAGMENT_STATE_INIT;
  WGPUColorTargetState target = WGPU_COLOR_TARGET_STATE_INIT;
  desc.layout = averageLayout_.pipelineLayout();
  desc.vertex.module = frag.module = averageModule_;
  desc.vertex.entryPoint = {"fullscreenVertex", WGPU_STRLEN};
  desc.fragment = &frag;
  frag.targets = &target;
  frag.targetCount = 1;
  const char *labels[2][2] = {{"average, sample 0", "average"}, {"average lines, sample 0", "average lines"}};
  const char *entries[2] = {"averageFirstFragment", "averageFragment"};
  for (int lines = 0; lines < 2; lines++) {
    target.format = lines != 0 ? kFactorSumFormat : kSumFormat;
    for (int later = 0; later < 2; later++) {
      desc.label = {labels[lines][later], WGPU_STRLEN};
      frag.entryPoint = {entries[later], WGPU_STRLEN};
      averagePipelines_[lines][later] = pipelines_.addRender(desc);
    }
  }
}

void Renderer::encodeAverage(FrameContext &c, WGPUCommandEncoder enc)
{
  if (c.renderer.mainTargets_ > 1) {
    encodeTwoSums(c, enc, "radiance", "formula"); /* soft shadows: passes/combine.cc */
    return;
  }
  encodeAnyAverage(c, enc, false);
}

void Renderer::encodeAverageLines(FrameContext &c, WGPUCommandEncoder enc)
{
  encodeAnyAverage(c, enc, true);
}

void Renderer::encodeAnyAverage(FrameContext &c, WGPUCommandEncoder enc, bool lines)
{
  Renderer &r = c.renderer;
  const char *drawn = lines ? "factor" : "radiance";
  const char *into = sumTarget(drawn, c.sample), *from = sumTarget(drawn, c.sample + 1);
  WGPURenderPassColorAttachment color = WGPU_RENDER_PASS_COLOR_ATTACHMENT_INIT;
  color.view = c.view(into);
  color.loadOp = WGPULoadOp_Clear;
  color.storeOp = c.store(into);
  color.clearValue = {0.0, 0.0, 0.0, 0.0};
  /* Made each sample: it holds two pooled textures. Sample 0 binds the other sum without reading it. */
  WGPUBindGroup group =
      makeGroup(r.device_, "average", r.averageLayout_.group(0), {viewEntry(0, c.view(drawn)), viewEntry(1, c.view(from))});
  WGPURenderPassDescriptor rp = WGPU_RENDER_PASS_DESCRIPTOR_INIT;
  rp.label = {lines ? "average lines" : "average", WGPU_STRLEN};
  rp.colorAttachmentCount = 1;
  rp.colorAttachments = &color;
  WGPURenderPassEncoder pass = wgpuCommandEncoderBeginRenderPass(enc, &rp);
  wgpuRenderPassEncoderSetPipeline(pass, r.pipelines_.render(r.averagePipelines_[lines ? 1 : 0][c.sample > 0 ? 1 : 0]));
  wgpuRenderPassEncoderSetBindGroup(pass, 0, group, 0, nullptr);
  wgpuRenderPassEncoderDraw(pass, 3, 1, 0, 0);
  wgpuRenderPassEncoderEnd(pass);
  wgpuRenderPassEncoderRelease(pass);
  wgpuBindGroupRelease(group);
}

} // namespace forgedcc::render
