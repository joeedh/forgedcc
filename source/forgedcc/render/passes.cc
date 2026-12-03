/* The renderer's passes (C2, docs/plans/2026-12-01-c2-offscreen-pbr.md, "The frame"), drawn from the cache's
 * lists through render bundles (renderer.h, cache.h). */
#include "forgedcc/render/formats.h"
#include "forgedcc/render/renderer.h"

#include <cstdio>
#include <cstring>

namespace forgedcc::render {

using coredcc::Status;
using litestl::util::string;
using litestl::util::Vector;

namespace {

uint64_t bundleKey(uint64_t viewGeneration, int pipeline)
{
  return viewGeneration * 0x9e3779b97f4a7c15ull ^ uint64_t(uint32_t(pipeline));
}

} // namespace

/* ---- Programs and uniforms ---- */

int Renderer::mainPipelineFor(uint32_t program, bool msaa)
{
  for (const Program &p : programs_) {
    if (p.id == program && p.main >= 0) {
      const int pipeline = msaa ? p.mainMsaa : p.main;
      if (pipelines_.state(pipeline) == gpu::PipelineState::Ready) {
        return pipeline;
      }
    }
  }
  return msaa ? mainMsaaPipeline_ : mainPipeline_;
}

void Renderer::checkPrograms(RenderCache &cache, FrameOutputs *out)
{
  for (const RenderCache::DrawList &l : cache.lists()) {
    if (l.program == 0) {
      continue;
    }
    const Program *p = nullptr;
    for (const Program &have : programs_) {
      p = have.id == l.program ? &have : p;
    }
    char buf[512];
    if (p == nullptr) {
      snprintf(buf, sizeof(buf), "Material program %u doesn't exist, so its objects are drawn with the fixed material.",
               l.program);
    }
    else if (p->main < 0 || pipelines_.state(p->main) == gpu::PipelineState::Failed) {
      snprintf(buf, sizeof(buf), "Material program %u failed, so its objects are drawn with the fixed material: %s",
               l.program, p->main < 0 ? p->error.c_str() : pipelines_.error(p->main).c_str());
    }
    else if (pipelines_.state(p->main) == gpu::PipelineState::Pending) {
      snprintf(buf, sizeof(buf),
               "Material program %u isn't ready yet, so its objects are drawn with the fixed material.", l.program);
      out->counts.programsPending++;
      out->problems.append(string(buf));
      continue;
    }
    else {
      continue;
    }
    out->counts.programsFailed++;
    out->problems.append(string(buf));
  }
}

void Renderer::writeUniform(WGPUBuffer buffer, void *last, bool *valid, const void *data, size_t bytes,
                            FrameOutputs *out)
{
  if (*valid && memcmp(last, data, bytes) == 0) {
    return;
  }
  wgpuQueueWriteBuffer(device_.queue(), buffer, 0, data, bytes);
  memcpy(last, data, bytes);
  *valid = true;
  out->counts.bytesUploaded += bytes;
}

/* ---- Lists and bundles ---- */

WGPURenderBundle Renderer::encodeBundle(RenderCache &cache, const RenderCache::DrawList &list, PassKind kind,
                                        int pipeline)
{
  static const char *const kLabels[kPassKinds] = {"shadow list", "prepass list", "main list", "main list, 4 samples"};
  const WGPUTextureFormat prepassFormats[3] = {kLinearDepthFormat, kHdrFormat, kIdFormat};
  WGPURenderBundleEncoderDescriptor d = WGPU_RENDER_BUNDLE_ENCODER_DESCRIPTOR_INIT;
  d.label = {kLabels[int(kind)], WGPU_STRLEN};
  d.depthStencilFormat = kDepthFormat;
  d.sampleCount = kind == PassKind::MainMsaa ? 4 : 1;
  if (kind == PassKind::Prepass) {
    d.colorFormatCount = 3;
    d.colorFormats = prepassFormats;
  }
  else if (kind != PassKind::Shadow) {
    d.colorFormatCount = 1;
    d.colorFormats = &kHdrFormat;
  }
  WGPURenderBundleEncoder enc = wgpuDeviceCreateRenderBundleEncoder(device_.device(), &d);
  wgpuRenderBundleEncoderSetPipeline(enc, pipelines_.render(pipeline));
  wgpuRenderBundleEncoderSetBindGroup(enc, 0, kind == PassKind::Shadow ? shadowViewGroup_ : viewGroup_, 0, nullptr);
  wgpuRenderBundleEncoderSetBindGroup(enc, 1, materialGroup_, 0, nullptr);
  wgpuRenderBundleEncoderSetBindGroup(enc, 2, cache.objectGroup(), 0, nullptr);
  for (const RenderCache::DrawItem &item : list.items) {
    const RenderCache::MeshBuffers *m = cache.mesh(item.mesh);
    wgpuRenderBundleEncoderSetVertexBuffer(enc, 0, m->positions, 0, WGPU_WHOLE_SIZE);
    wgpuRenderBundleEncoderSetVertexBuffer(enc, 1, m->normals, 0, WGPU_WHOLE_SIZE);
    wgpuRenderBundleEncoderSetIndexBuffer(enc, m->indices, WGPUIndexFormat_Uint32, 0, WGPU_WHOLE_SIZE);
    wgpuRenderBundleEncoderDrawIndexed(enc, m->indexCount, 1, 0, 0, item.slot);
  }
  WGPURenderBundleDescriptor bd = WGPU_RENDER_BUNDLE_DESCRIPTOR_INIT;
  bd.label = {kLabels[int(kind)], WGPU_STRLEN};
  WGPURenderBundle bundle = wgpuRenderBundleEncoderFinish(enc, &bd);
  wgpuRenderBundleEncoderRelease(enc);
  return bundle;
}

uint32_t Renderer::drawLists(WGPURenderPassEncoder pass, RenderCache &cache, PassKind kind, const ViewMatrices &cull,
                             FrameOutputs *out)
{
  Vector<WGPURenderBundle> bundles;
  uint32_t drawn = 0;
  for (RenderCache::DrawList &l : cache.lists()) {
    if (!boundsInView(cull, l.bounds)) {
      if (kind == PassKind::Main || kind == PassKind::MainMsaa) {
        out->counts.listsCulled++;
      }
      continue;
    }
    int pipeline;
    switch (kind) {
      case PassKind::Shadow: pipeline = shadowPipeline_; break;
      case PassKind::Prepass: pipeline = prepassPipeline_; break;
      default: pipeline = mainPipelineFor(l.program, kind == PassKind::MainMsaa); break;
    }
    const uint64_t key = bundleKey(viewGeneration_, pipeline);
    RenderCache::Bundle &b = l.bundles[int(kind)];
    if (b.bundle == nullptr || b.version != l.version || b.key != key) {
      if (b.bundle != nullptr) {
        wgpuRenderBundleRelease(b.bundle);
      }
      b.bundle = encodeBundle(cache, l, kind, pipeline);
      b.version = l.version;
      b.key = key;
      out->counts.bundlesEncoded++;
    }
    bundles.append(b.bundle);
    drawn += uint32_t(l.items.size());
  }
  if (bundles.size() > 0) {
    wgpuRenderPassEncoderExecuteBundles(pass, bundles.size(), bundles.data());
  }
  return drawn;
}

/* ---- The passes ---- */

void Renderer::encodeShadow(WGPUCommandEncoder enc, RenderCache &cache, const ViewMatrices &sun, FrameOutputs *out)
{
  WGPURenderPassDepthStencilAttachment depth = WGPU_RENDER_PASS_DEPTH_STENCIL_ATTACHMENT_INIT;
  depth.view = shadowMapView_;
  depth.depthLoadOp = WGPULoadOp_Clear;
  depth.depthStoreOp = WGPUStoreOp_Store;
  depth.depthClearValue = 0.0f;
  WGPURenderPassDescriptor rp = WGPU_RENDER_PASS_DESCRIPTOR_INIT;
  rp.label = {"shadow", WGPU_STRLEN};
  rp.depthStencilAttachment = &depth;
  WGPURenderPassEncoder pass = wgpuCommandEncoderBeginRenderPass(enc, &rp);
  drawLists(pass, cache, PassKind::Shadow, sun, out);
  wgpuRenderPassEncoderEnd(pass);
  wgpuRenderPassEncoderRelease(pass);
}

void Renderer::encodePrepass(WGPUCommandEncoder enc, RenderCache &cache, const ViewMatrices &v, FrameOutputs *out)
{
  WGPURenderPassColorAttachment colors[3] = {WGPU_RENDER_PASS_COLOR_ATTACHMENT_INIT,
                                             WGPU_RENDER_PASS_COLOR_ATTACHMENT_INIT,
                                             WGPU_RENDER_PASS_COLOR_ATTACHMENT_INIT};
  colors[0].view = targets_.linearDepthView;
  colors[1].view = targets_.normalView;
  colors[2].view = targets_.idView;
  for (WGPURenderPassColorAttachment &c : colors) {
    c.loadOp = WGPULoadOp_Clear;
    c.storeOp = WGPUStoreOp_Store;
    c.clearValue = {0.0, 0.0, 0.0, 0.0};
  }
  WGPURenderPassDepthStencilAttachment depth = WGPU_RENDER_PASS_DEPTH_STENCIL_ATTACHMENT_INIT;
  depth.view = targets_.prepassDepthView;
  depth.depthLoadOp = WGPULoadOp_Clear;
  depth.depthStoreOp = WGPUStoreOp_Discard;
  depth.depthClearValue = 0.0f;
  WGPURenderPassDescriptor rp = WGPU_RENDER_PASS_DESCRIPTOR_INIT;
  rp.label = {"prepass", WGPU_STRLEN};
  rp.colorAttachmentCount = 3;
  rp.colorAttachments = colors;
  rp.depthStencilAttachment = &depth;
  WGPURenderPassEncoder pass = wgpuCommandEncoderBeginRenderPass(enc, &rp);
  drawLists(pass, cache, PassKind::Prepass, v, out);
  wgpuRenderPassEncoderEnd(pass);
  wgpuRenderPassEncoderRelease(pass);
}

void Renderer::encodeMain(WGPUCommandEncoder enc, RenderCache &cache, const ViewMatrices &v, FrameOutputs *out)
{
  /* With 4 samples, into the multisampled targets, resolved into `hdr` at the end of the pass. */
  const bool msaa = targets_.samples > 1;
  WGPURenderPassColorAttachment color = WGPU_RENDER_PASS_COLOR_ATTACHMENT_INIT;
  color.view = msaa ? targets_.msaaColorView : targets_.hdrView;
  color.resolveTarget = msaa ? targets_.hdrView : nullptr;
  color.loadOp = WGPULoadOp_Clear;
  color.storeOp = msaa ? WGPUStoreOp_Discard : WGPUStoreOp_Store;
  color.clearValue = {0.0, 0.0, 0.0, 1.0};
  WGPURenderPassDepthStencilAttachment depth = WGPU_RENDER_PASS_DEPTH_STENCIL_ATTACHMENT_INIT;
  depth.view = msaa ? targets_.msaaDepthView : targets_.depthView;
  depth.depthLoadOp = WGPULoadOp_Clear;
  depth.depthStoreOp = WGPUStoreOp_Discard;
  depth.depthClearValue = 0.0f;
  WGPURenderPassDescriptor rp = WGPU_RENDER_PASS_DESCRIPTOR_INIT;
  rp.label = {"main", WGPU_STRLEN};
  rp.colorAttachmentCount = 1;
  rp.colorAttachments = &color;
  rp.depthStencilAttachment = &depth;
  WGPURenderPassEncoder pass = wgpuCommandEncoderBeginRenderPass(enc, &rp);
  out->counts.objectsDrawn = drawLists(pass, cache, msaa ? PassKind::MainMsaa : PassKind::Main, v, out);
  /* The background, after the bundles (which leave the pass's state unset). */
  wgpuRenderPassEncoderSetPipeline(pass, pipelines_.render(msaa ? skyMsaaPipeline_ : skyPipeline_));
  wgpuRenderPassEncoderSetBindGroup(pass, 0, viewGroup_, 0, nullptr);
  wgpuRenderPassEncoderSetBindGroup(pass, 1, materialGroup_, 0, nullptr);
  if (cache.objectGroup() != nullptr) {
    wgpuRenderPassEncoderSetBindGroup(pass, 2, cache.objectGroup(), 0, nullptr);
  }
  wgpuRenderPassEncoderDraw(pass, 3, 1, 0, 0);
  wgpuRenderPassEncoderEnd(pass);
  wgpuRenderPassEncoderRelease(pass);
}

void Renderer::encodePost(WGPUCommandEncoder enc)
{
  WGPURenderPassColorAttachment colors[2] = {WGPU_RENDER_PASS_COLOR_ATTACHMENT_INIT,
                                             WGPU_RENDER_PASS_COLOR_ATTACHMENT_INIT};
  colors[0].view = targets_.toneMappedView;
  colors[1].view = targets_.displayView;
  for (WGPURenderPassColorAttachment &c : colors) {
    c.loadOp = WGPULoadOp_Clear;
    c.storeOp = WGPUStoreOp_Store;
    c.clearValue = {0.0, 0.0, 0.0, 1.0};
  }
  WGPURenderPassDescriptor rp = WGPU_RENDER_PASS_DESCRIPTOR_INIT;
  rp.label = {"post", WGPU_STRLEN};
  rp.colorAttachmentCount = 2;
  rp.colorAttachments = colors;
  WGPURenderPassEncoder pass = wgpuCommandEncoderBeginRenderPass(enc, &rp);
  wgpuRenderPassEncoderSetPipeline(pass, pipelines_.render(postPipeline_));
  wgpuRenderPassEncoderSetBindGroup(pass, 0, targets_.post, 0, nullptr);
  wgpuRenderPassEncoderDraw(pass, 3, 1, 0, 0);
  wgpuRenderPassEncoderEnd(pass);
  wgpuRenderPassEncoderRelease(pass);
}

} // namespace forgedcc::render
