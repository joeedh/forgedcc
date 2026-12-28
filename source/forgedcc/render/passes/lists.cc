/* How the drawing passes draw the cache's lists: through render bundles kept per list and pass (renderer.h,
 * cache.h). */
#include "forgedcc/render/formats.h"
#include "forgedcc/render/gpu_data.h"
#include "forgedcc/render/renderer.h"

namespace forgedcc::render {

using litestl::util::Vector;

namespace {

uint64_t bundleKey(uint64_t viewGeneration, int pipeline)
{
  return viewGeneration * 0x9e3779b97f4a7c15ull ^ uint64_t(uint32_t(pipeline));
}

/* A bundle's and a pass's calls under one name, for MeshDraws. */
void setVertexBuffer(WGPURenderBundleEncoder enc, uint32_t slot, WGPUBuffer buffer)
{
  wgpuRenderBundleEncoderSetVertexBuffer(enc, slot, buffer, 0, WGPU_WHOLE_SIZE);
}
void setVertexBuffer(WGPURenderPassEncoder enc, uint32_t slot, WGPUBuffer buffer)
{
  wgpuRenderPassEncoderSetVertexBuffer(enc, slot, buffer, 0, WGPU_WHOLE_SIZE);
}
void setIndexBuffer(WGPURenderBundleEncoder enc, WGPUBuffer buffer)
{
  wgpuRenderBundleEncoderSetIndexBuffer(enc, buffer, WGPUIndexFormat_Uint32, 0, WGPU_WHOLE_SIZE);
}
void setIndexBuffer(WGPURenderPassEncoder enc, WGPUBuffer buffer)
{
  wgpuRenderPassEncoderSetIndexBuffer(enc, buffer, WGPUIndexFormat_Uint32, 0, WGPU_WHOLE_SIZE);
}
void drawIndexed(WGPURenderBundleEncoder enc, uint32_t count, uint32_t copies, uint32_t first, int32_t baseVertex,
                 uint32_t instance)
{
  wgpuRenderBundleEncoderDrawIndexed(enc, count, copies, first, baseVertex, instance);
}
void drawIndexed(WGPURenderPassEncoder enc, uint32_t count, uint32_t copies, uint32_t first, int32_t baseVertex,
                 uint32_t instance)
{
  wgpuRenderPassEncoderDrawIndexed(enc, count, copies, first, baseVertex, instance);
}

/* The draws of one bundle or pass. Meshes share pages, so a buffer is set only when it isn't the one set last. */
template <typename Encoder> class MeshDraws {
public:
  MeshDraws(Encoder enc, const MeshPages &pages) : enc_(enc), pages_(pages) {}

  /* Binds a stream of the mesh's vertex page to a vertex buffer slot. */
  void bind(uint32_t slot, const RenderCache::MeshRanges &m, int stream)
  {
    const WGPUBuffer buffer = pages_.buffer(pages_.range(m.vertices).page, stream);
    if (buffer != vertex_[slot]) {
      setVertexBuffer(enc_, slot, buffer);
      vertex_[slot] = buffer;
    }
  }
  /* Draws @p count of the mesh's indices from @p first, in one of its ranges of them, @p copies times as slot @p slot. */
  void draw(const RenderCache::MeshRanges &m, RangeId indices, uint32_t first, uint32_t count, uint32_t slot,
            uint32_t copies)
  {
    const PageRange &range = pages_.range(indices);
    const WGPUBuffer buffer = pages_.buffer(range.page, kIndexStream);
    if (buffer != index_) {
      setIndexBuffer(enc_, buffer);
      index_ = buffer;
    }
    drawIndexed(enc_, count, copies, range.first + first, int32_t(pages_.range(m.vertices).first),
                firstInstanceOf(slot));
  }

private:
  Encoder enc_;
  const MeshPages &pages_;
  WGPUBuffer vertex_[2 + kMaxUvSets] = {};
  WGPUBuffer index_ = nullptr;
};

} // namespace

WGPURenderBundle Renderer::encodeBundle(RenderCache &cache, const RenderCache::DrawList &list, PassKind kind,
                                        int pipeline)
{
  static const char *const kLabels[kPassKinds] = {"prepass list",           "main list",
                                                  "main list, 4 samples",   "back-face list",
                                                  "prepass list with faces", "main list, soft shadows",
                                                  "scatter_light list",     "scatter_light list, 4 samples"};
  const WGPUTextureFormat prepassFormats[6] = {kLinearDepthFormat, kHdrFormat,  kIdFormat,
                                               kFaceFormat,        kCopyFormat, kPlaneFormat};
  const WGPUTextureFormat separateFormats[4] = {kHdrFormat, kHdrFormat, kHdrFormat, kHdrFormat};
  const bool scatter = kind == PassKind::Scatter || kind == PassKind::ScatterMsaa;
  WGPURenderBundleEncoderDescriptor d = WGPU_RENDER_BUNDLE_ENCODER_DESCRIPTOR_INIT;
  d.label = {kLabels[int(kind)], WGPU_STRLEN};
  d.depthStencilFormat = kDepthFormat;
  d.sampleCount = kind == PassKind::MainMsaa || kind == PassKind::ScatterMsaa ? 4 : 1;
  if (kind == PassKind::Prepass || kind == PassKind::PrepassFaces) {
    d.colorFormatCount = kind == PassKind::Prepass ? 3 : 6;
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
  MeshDraws draws(enc, cache.pages());
  for (const RenderCache::DrawItem &item : list.items) {
    if (scatter && !item.scatters) {
      continue;
    }
    const RenderCache::MeshRanges *m = cache.mesh(item.mesh);
    draws.bind(0, *m, kPositionStream);
    draws.bind(1, *m, kNormalStream);
    if (kind == PassKind::PrepassFaces) {
      draws.bind(2, *m, kFaceStream);
    }
    if (kind == PassKind::Main || kind == PassKind::MainMsaa || kind == PassKind::MainSeparate || scatter) {
      for (int k = 0; k < int(list.uvSets.size()); k++) {
        draws.bind(uint32_t(2 + k), *m, m->uvStream(list.uvSets[k]));
      }
    }
    draws.draw(*m, item.mirrored ? m->turned : m->indices, item.firstIndex, item.indexCount, item.slot, item.copies);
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
  Vector<const RenderCache::DrawList *> drawn;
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
    drawn.append(&l);
  }
  if (bundles.size() > 0) {
    wgpuRenderPassEncoderExecuteBundles(pass, bundles.size(), bundles.data());
  }
  return cache.objectsIn(std::span<const RenderCache::DrawList *const>(drawn.data(), drawn.size()), scatter);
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
  MeshDraws draws(enc, cache.pages());
  for (const RenderCache::CastItem &item : group.items) {
    const RenderCache::MeshRanges *m = cache.mesh(item.mesh);
    draws.bind(0, *m, kPositionStream);
    draws.draw(*m, m->indices, 0, m->indexCount, item.slot, item.copies);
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
  MeshDraws draws(pass, cache.pages());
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
      const RenderCache::MeshRanges *m = cache.mesh(item.mesh);
      draws.bind(0, *m, kPositionStream);
      draws.draw(*m, m->indices, 0, m->indexCount, item.slot, item.copies);
      out->counts.castersDrawn++;
    }
  }
  /* After the direct draws: executing bundles resets the pass's state. */
  if (bundles.size() > 0) {
    wgpuRenderPassEncoderExecuteBundles(pass, bundles.size(), bundles.data());
  }
}

} // namespace forgedcc::render
