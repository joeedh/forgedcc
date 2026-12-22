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
  static const char *const kLabels[kPassKinds] = {"prepass list",           "main list",
                                                  "main list, 4 samples",   "back-face list",
                                                  "prepass list with faces", "main list, soft shadows",
                                                  "scatter_light list",     "scatter_light list, 4 samples"};
  const WGPUTextureFormat prepassFormats[4] = {kLinearDepthFormat, kHdrFormat, kIdFormat, kFaceFormat};
  const WGPUTextureFormat separateFormats[4] = {kHdrFormat, kHdrFormat, kHdrFormat, kHdrFormat};
  const bool scatter = kind == PassKind::Scatter || kind == PassKind::ScatterMsaa;
  WGPURenderBundleEncoderDescriptor d = WGPU_RENDER_BUNDLE_ENCODER_DESCRIPTOR_INIT;
  d.label = {kLabels[int(kind)], WGPU_STRLEN};
  d.depthStencilFormat = kDepthFormat;
  d.sampleCount = kind == PassKind::MainMsaa || kind == PassKind::ScatterMsaa ? 4 : 1;
  if (kind == PassKind::Prepass || kind == PassKind::PrepassFaces) {
    d.colorFormatCount = kind == PassKind::Prepass ? 3 : 4;
    d.colorFormats = prepassFormats;
  }
  else if (kind == PassKind::BackFaces) {
    d.colorFormatCount = 1;
    d.colorFormats = &kMaskFormat;
    d.depthReadOnly = true;
  }
  else if (kind == PassKind::MainSeparate) {
    d.colorFormatCount = 4;
    d.colorFormats = separateFormats;
  }
  else if (scatter) {
    /* Its light, its distances, and with the base color after the blur its color (passes/scatter.cc). */
    d.colorFormatCount = scatterTint_ ? 3 : 2;
    d.colorFormats = separateFormats;
    d.depthReadOnly = true;
  }
  else {
    d.colorFormatCount = 1;
    d.colorFormats = &kHdrFormat;
  }
  WGPURenderBundleEncoder enc = wgpuDeviceCreateRenderBundleEncoder(device_.device(), &d);
  wgpuRenderBundleEncoderSetPipeline(enc, pipelines_.render(pipeline));
  wgpuRenderBundleEncoderSetBindGroup(enc, 0, viewGroup_, 0, nullptr);
  wgpuRenderBundleEncoderSetBindGroup(enc, 1, cache.valuesGroup(), 0, nullptr);
  wgpuRenderBundleEncoderSetBindGroup(enc, 2, cache.objectGroup(), 0, nullptr);
  wgpuRenderBundleEncoderSetBindGroup(enc, 3, list.imageGroup != nullptr ? list.imageGroup : images_.standIn(), 0,
                                      nullptr);
  for (const RenderCache::DrawItem &item : list.items) {
    if (scatter && !item.scatters) {
      continue;
    }
    const RenderCache::MeshBuffers *m = cache.mesh(item.mesh);
    wgpuRenderBundleEncoderSetVertexBuffer(enc, 0, m->positions, 0, WGPU_WHOLE_SIZE);
    wgpuRenderBundleEncoderSetVertexBuffer(enc, 1, m->normals, 0, WGPU_WHOLE_SIZE);
    if (kind == PassKind::PrepassFaces) {
      wgpuRenderBundleEncoderSetVertexBuffer(enc, 2, m->faces, 0, WGPU_WHOLE_SIZE);
    }
    if (kind == PassKind::Main || kind == PassKind::MainMsaa || kind == PassKind::MainSeparate || scatter) {
      for (int k = 0; k < int(list.uvSets.size()); k++) {
        wgpuRenderBundleEncoderSetVertexBuffer(enc, uint32_t(2 + k), m->uvSet(list.uvSets[k]), 0, WGPU_WHOLE_SIZE);
      }
    }
    wgpuRenderBundleEncoderSetIndexBuffer(enc, item.mirrored ? m->turned : m->indices, WGPUIndexFormat_Uint32, 0,
                                          WGPU_WHOLE_SIZE);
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
  const bool scatter = kind == PassKind::Scatter || kind == PassKind::ScatterMsaa;
  for (RenderCache::DrawList &l : cache.lists()) {
    int pipeline = -1;
    if (scatter) {
      /* Only the list's objects that scatter, and none when its program draws as the fixed material. */
      pipeline = l.scattering > 0 && boundsInView(cull, l.scatterBounds) ? scatterPipelineFor(l.program, kind) : -1;
      if (pipeline < 0) {
        continue;
      }
    }
    else if (!boundsInView(cull, l.bounds)) {
      if (kind == PassKind::Main || kind == PassKind::MainMsaa || kind == PassKind::MainSeparate) {
        out->counts.listsCulled++;
      }
      continue;
    }
    switch (kind) {
      case PassKind::Prepass: pipeline = prepassPipeline_; break;
      case PassKind::PrepassFaces: pipeline = prepassFacesPipeline_; break;
      case PassKind::BackFaces: pipeline = backFacePipeline_; break;
      case PassKind::Scatter:
      case PassKind::ScatterMsaa: break;
      default: pipeline = mainPipelineFor(l.program, kind); break;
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
    drawn += scatter ? l.scattering : uint32_t(l.items.size());
  }
  if (bundles.size() > 0) {
    wgpuRenderPassEncoderExecuteBundles(pass, bundles.size(), bundles.data());
  }
  return drawn;
}

WGPURenderBundle Renderer::encodeCastBundle(RenderCache &cache, const RenderCache::CastGroup &group, CastKind kind,
                                            int pipeline)
{
  const char *label = kind == CastKind::Sun ? "sun casters" : "cube casters";
  WGPURenderBundleEncoderDescriptor d = WGPU_RENDER_BUNDLE_ENCODER_DESCRIPTOR_INIT;
  d.label = {label, WGPU_STRLEN};
  d.depthStencilFormat = kDepthFormat;
  d.sampleCount = 1;
  WGPURenderBundleEncoder enc = wgpuDeviceCreateRenderBundleEncoder(device_.device(), &d);
  wgpuRenderBundleEncoderSetPipeline(enc, pipelines_.render(pipeline));
  /* A cube's bundle serves its 6 faces and every light: each face's matrix is copied into the group's buffer. */
  wgpuRenderBundleEncoderSetBindGroup(enc, 0, kind == CastKind::Sun ? sunCastGroup_ : cubeCastGroup_, 0, nullptr);
  wgpuRenderBundleEncoderSetBindGroup(enc, 1, cache.objectGroup(), 0, nullptr);
  for (const RenderCache::CastItem &item : group.items) {
    const RenderCache::MeshBuffers *m = cache.mesh(item.mesh);
    wgpuRenderBundleEncoderSetVertexBuffer(enc, 0, m->positions, 0, WGPU_WHOLE_SIZE);
    wgpuRenderBundleEncoderSetIndexBuffer(enc, m->indices, WGPUIndexFormat_Uint32, 0, WGPU_WHOLE_SIZE);
    wgpuRenderBundleEncoderDrawIndexed(enc, m->indexCount, 1, 0, 0, item.slot);
  }
  WGPURenderBundleDescriptor bd = WGPU_RENDER_BUNDLE_DESCRIPTOR_INIT;
  bd.label = {label, WGPU_STRLEN};
  WGPURenderBundle bundle = wgpuRenderBundleEncoderFinish(enc, &bd);
  wgpuRenderBundleEncoderRelease(enc);
  return bundle;
}

void Renderer::drawCasts(WGPURenderPassEncoder pass, RenderCache &cache, CastKind kind, const ViewMatrices &cull,
                         FrameOutputs *out)
{
  Vector<WGPURenderBundle> bundles;
  const int pipeline = kind == CastKind::Sun ? sunCastPipeline_ : cubeCastPipeline_;
  /* The cast layout's groups are the cache's and the renderer's own, made once: only the pipeline keys a bundle. */
  const uint64_t key = bundleKey(0, pipeline);
  bool direct = false;
  for (RenderCache::CastGroup &g : cache.castGroups()) {
    if (!boundsInView(cull, g.bounds)) {
      continue;
    }
    RenderCache::Bundle &b = g.bundles[int(kind)];
    if (b.bundle == nullptr || b.version != g.version || b.key != key) {
      if (b.bundle != nullptr) {
        wgpuRenderBundleRelease(b.bundle);
      }
      b.bundle = encodeCastBundle(cache, g, kind, pipeline);
      b.version = g.version;
      b.key = key;
      out->counts.bundlesEncoded++;
    }
    /* A cube face that sees only some of a group draws those members itself, as the bundle would. The bundle is
     * encoded all the same, so what is encoded doesn't depend on the faces. */
    bool whole = true;
    if (kind == CastKind::Cube && g.items.size() > 1) {
      for (const RenderCache::CastItem &item : g.items) {
        whole = whole && boundsInView(cull, item.bounds);
      }
    }
    if (whole) {
      bundles.append(b.bundle);
      out->counts.castersDrawn += uint32_t(g.items.size());
      continue;
    }
    if (!direct) {
      wgpuRenderPassEncoderSetPipeline(pass, pipelines_.render(pipeline));
      wgpuRenderPassEncoderSetBindGroup(pass, 0, cubeCastGroup_, 0, nullptr);
      wgpuRenderPassEncoderSetBindGroup(pass, 1, cache.objectGroup(), 0, nullptr);
      direct = true;
    }
    for (const RenderCache::CastItem &item : g.items) {
      if (!boundsInView(cull, item.bounds)) {
        continue;
      }
      const RenderCache::MeshBuffers *m = cache.mesh(item.mesh);
      wgpuRenderPassEncoderSetVertexBuffer(pass, 0, m->positions, 0, WGPU_WHOLE_SIZE);
      wgpuRenderPassEncoderSetIndexBuffer(pass, m->indices, WGPUIndexFormat_Uint32, 0, WGPU_WHOLE_SIZE);
      wgpuRenderPassEncoderDrawIndexed(pass, m->indexCount, 1, 0, 0, item.slot);
      out->counts.castersDrawn++;
    }
  }
  /* After the direct draws: executing bundles resets the pass's state. */
  if (bundles.size() > 0) {
    wgpuRenderPassEncoderExecuteBundles(pass, bundles.size(), bundles.data());
  }
}

} // namespace forgedcc::render
