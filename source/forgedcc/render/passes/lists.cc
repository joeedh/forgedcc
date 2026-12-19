/* How the drawing passes draw the cache's lists: through render bundles kept per list and pass (renderer.h,
 * cache.h). */
#include "forgedcc/render/formats.h"
#include "forgedcc/render/renderer.h"

namespace forgedcc::render {

using litestl::util::Vector;

namespace {

uint64_t bundleKey(uint64_t viewGeneration, int pipeline)
{
  return viewGeneration * 0x9e3779b97f4a7c15ull ^ uint64_t(uint32_t(pipeline));
}

} // namespace

WGPURenderBundle Renderer::encodeBundle(RenderCache &cache, const RenderCache::DrawList &list, PassKind kind,
                                        int pipeline)
{
  static const char *const kLabels[kPassKinds] = {"shadow list",          "prepass list",   "main list",
                                                  "main list, 4 samples", "back-face list", "prepass list with faces"};
  const WGPUTextureFormat prepassFormats[4] = {kLinearDepthFormat, kHdrFormat, kIdFormat, kFaceFormat};
  WGPURenderBundleEncoderDescriptor d = WGPU_RENDER_BUNDLE_ENCODER_DESCRIPTOR_INIT;
  d.label = {kLabels[int(kind)], WGPU_STRLEN};
  d.depthStencilFormat = kDepthFormat;
  d.sampleCount = kind == PassKind::MainMsaa ? 4 : 1;
  if (kind == PassKind::Prepass || kind == PassKind::PrepassFaces) {
    d.colorFormatCount = kind == PassKind::Prepass ? 3 : 4;
    d.colorFormats = prepassFormats;
  }
  else if (kind == PassKind::BackFaces) {
    d.colorFormatCount = 1;
    d.colorFormats = &kMaskFormat;
    d.depthReadOnly = true;
  }
  else if (kind != PassKind::Shadow) {
    d.colorFormatCount = 1;
    d.colorFormats = &kHdrFormat;
  }
  WGPURenderBundleEncoder enc = wgpuDeviceCreateRenderBundleEncoder(device_.device(), &d);
  wgpuRenderBundleEncoderSetPipeline(enc, pipelines_.render(pipeline));
  const bool cast = kind == PassKind::Shadow;
  if (cast) {
    wgpuRenderBundleEncoderSetBindGroup(enc, 0, sunCastGroup_, 0, nullptr);
    wgpuRenderBundleEncoderSetBindGroup(enc, 1, cache.objectGroup(), 0, nullptr);
  }
  else {
    wgpuRenderBundleEncoderSetBindGroup(enc, 0, viewGroup_, 0, nullptr);
    wgpuRenderBundleEncoderSetBindGroup(enc, 1, cache.valuesGroup(), 0, nullptr);
    wgpuRenderBundleEncoderSetBindGroup(enc, 2, cache.objectGroup(), 0, nullptr);
  }
  for (const RenderCache::DrawItem &item : list.items) {
    const RenderCache::MeshBuffers *m = cache.mesh(item.mesh);
    wgpuRenderBundleEncoderSetVertexBuffer(enc, 0, m->positions, 0, WGPU_WHOLE_SIZE);
    if (!cast) {
      wgpuRenderBundleEncoderSetVertexBuffer(enc, 1, m->normals, 0, WGPU_WHOLE_SIZE);
    }
    if (kind == PassKind::PrepassFaces) {
      wgpuRenderBundleEncoderSetVertexBuffer(enc, 2, m->faces, 0, WGPU_WHOLE_SIZE);
    }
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
      case PassKind::Shadow: pipeline = sunCastPipeline_; break;
      case PassKind::Prepass: pipeline = prepassPipeline_; break;
      case PassKind::PrepassFaces: pipeline = prepassFacesPipeline_; break;
      case PassKind::BackFaces: pipeline = backFacePipeline_; break;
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

} // namespace forgedcc::render
