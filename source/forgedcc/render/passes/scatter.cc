/* Subsurface scattering (renderer.h; docs/plans/2026-12-21-subsurface-scattering.md, "The two passes"):
 *
 * - `scatter_light` draws the scattering objects again, with the main pass's depth read only and compared Equal, into
 *   `scatter_light` (rgb the light that scatters times the weight, a the weight) and `scatter_shape` (rgb each
 *   channel's distance d in pixels, times the weight), and with the base color after the blur `scatter_tint` (the
 *   weight times the base color). With 4 samples they are resolved, so each value is also times the coverage. The
 *   main pass left that light out (view.scatter.x).
 * - `scatter_blur` (shaders/scatter.slang) spreads it over Burley's profile along the surface and adds it to
 *   `radiance` by additive blending, rgb only, before the samples' sums.
 *
 * Neither runs, nor do their targets exist, unless scattering is on and something drawn scatters (FrameInfo). */
#include "forgedcc/render/formats.h"
#include "forgedcc/render/gpu_data.h"
#include "forgedcc/render/pipeline/handles.h"
#include "forgedcc/render/pipeline/plan.h"
#include "forgedcc/render/renderer.h"

#include <cmath>
#include <optional>

namespace forgedcc::render {

using coredcc::Status;
using litestl::util::string;
using namespace pipeline;

namespace {

/* The blur's taps a pixel (owner, 2026-12-22, from B13): 24 in a single frame, 12 in each accumulated sample. */
constexpr uint32_t kTapsSingle = 24;
constexpr uint32_t kTapsAccumulated = 12;
/* The table's last share, as shaders/scatter.slang has it: the profile's tail past it is left out. */
constexpr double kTopShare = 0.9995;

/* r / d at share @p share of Burley's profile's light: the root of 1 − e^(−x) / 4 − 3 e^(−x/3) / 4 = share. */
double radiusOver(double share)
{
  double lo = 0.0, hi = 200.0;
  for (int i = 0; i < 100; i++) {
    const double mid = 0.5 * (lo + hi);
    const double f = 1.0 - 0.25 * std::exp(-mid) - 0.75 * std::exp(-mid / 3.0);
    (f < share ? lo : hi) = mid;
  }
  return 0.5 * (lo + hi);
}

/* What the objects are drawn with. The index is made for the first object that has several materials or copies. */
class PlacedMaterials {
public:
  explicit PlacedMaterials(const RenderWorld &world) : world_(world) {}
  /* fn(material, place): the place is the object's own matrix, or that of a clump's centre. */
  template <typename Fn> void of(const RenderObject &o, Fn &&fn)
  {
    if (o.partMaterials < 0 && o.placements == 0) {
      fn(o.material, o.world);
      return;
    }
    if (!index_) {
      index_.emplace(world_);
    }
    forEachPlaced(*index_, o, [&](const Placed &p) {
      forEachPlacedMaterial(world_, o, p, [&](const RenderMaterial &m, int) { fn(m, p.world); });
    });
  }

private:
  const RenderWorld &world_;
  std::optional<MeshIndex> index_;
};

} // namespace

bool Renderer::worldScatters(const RenderWorld &world)
{
  PlacedMaterials materials(world);
  bool any = false;
  for (int i = 0; i < int(world.objects.size()) && !any; i++) {
    const RenderObject &o = world.objects[i];
    if (o.visible) {
      materials.of(o, [&](const RenderMaterial &m, const Mat4d &) { any = any || world.scatters(m); });
    }
  }
  return any;
}

void Renderer::storeScatter(GpuView *g, const ViewMatrices &v, uint32_t height, bool on, bool colorAfter,
                            uint32_t accumulate)
{
  /* A pixel's height in scene units at linear depth z: 2 (z |P32| + P33) / (P11 height), both projections. */
  const double over = 2.0 / (v.projection.at(1, 1) * double(height));
  g->scatter[0] = on ? 1.0f : 0.0f;
  g->scatter[1] = on && colorAfter ? 1.0f : 0.0f;
  g->scatter[2] = 0.5f;
  g->scatter[3] = 0.0f;
  g->scatterPixel[0] = on ? float(over * std::fabs(v.projection.at(3, 2))) : 0.0f;
  g->scatterPixel[1] = on ? float(over * v.projection.at(3, 3)) : 0.0f;
  g->scatterPixel[2] = on ? float(accumulate > 1 ? kTapsAccumulated : kTapsSingle) : 0.0f;
  g->scatterPixel[3] = on && accumulate > 1 ? 1.0f : 0.0f;
}

void Renderer::storeScatterSample(GpuView *g, uint32_t number)
{
  /* Sample 0 has the single frame's middle radii and no turn; the others an R2 offset and turn (lights/samples.h). */
  if (g->scatter[0] == 0.0f || number == 0) {
    return;
  }
  const double a = 0.7548776662466927, b = 0.5698402909980532;
  const double offset = 0.5 + a * double(number), turn = b * double(number);
  g->scatter[2] = float(offset - std::floor(offset));
  g->scatter[3] = float(6.283185307179586 * (turn - std::floor(turn)));
}

Status Renderer::initScatter()
{
  using namespace gpu;
  const WGPUShaderStage frag = WGPUShaderStage_Fragment;
  const WGPUTextureSampleType unfilterable = WGPUTextureSampleType_UnfilterableFloat;
  const WGPUTextureSampleType uint = WGPUTextureSampleType_Uint;
  const WGPUTextureViewDimension d2 = WGPUTextureViewDimension_2D;
  Status s = scatterLayout_.init(
      device_,
      {uniformEntry(0, 0, frag, sizeof(GpuView)), uniformEntry(0, 1, frag, sizeof(float) * 1024),
       textureEntry(0, 2, d2, unfilterable, frag), textureEntry(0, 3, d2, unfilterable, frag),
       textureEntry(0, 4, d2, unfilterable, frag), textureEntry(0, 5, d2, unfilterable, frag),
       textureEntry(0, 6, d2, unfilterable, frag), textureEntry(0, 7, d2, uint, frag), textureEntry(0, 8, d2, uint, frag),
       textureEntry(0, 9, d2, uint, frag)},
      "scatter_blur");
  if (s.ok()) {
    s = compileForLayout(device_, compiler_, "scatter", {"fullscreenVertex", "scatterBlurFragment"}, scatterLayout_,
                         &scatterModule_);
  }
  if (s.ok()) {
    s = scatterTable_.init(device_, "scatter table", sizeof(float) * 1024);
  }
  if (s.ok()) {
    float table[1024];
    for (int i = 0; i < 1024; i++) {
      table[i] = float(radiusOver(double(i) / 1023.0 * kTopShare));
    }
    scatterTable_.write(device_, table);
  }
  return s;
}

void Renderer::addScatterPipelines()
{
  WGPURenderPipelineDescriptor desc = WGPU_RENDER_PIPELINE_DESCRIPTOR_INIT;
  WGPUFragmentState frag = WGPU_FRAGMENT_STATE_INIT;
  WGPUColorTargetState target = WGPU_COLOR_TARGET_STATE_INIT;
  /* Added to the radiance; alpha, the coverage a transparent background's tone map divides by, is left alone (B15). */
  WGPUBlendState blend = WGPU_BLEND_STATE_INIT;
  blend.color = {WGPUBlendOperation_Add, WGPUBlendFactor_One, WGPUBlendFactor_One};
  blend.alpha = {WGPUBlendOperation_Add, WGPUBlendFactor_Zero, WGPUBlendFactor_One};
  target.format = kHdrFormat;
  target.blend = &blend;
  target.writeMask = WGPUColorWriteMask(WGPUColorWriteMask_Red | WGPUColorWriteMask_Green | WGPUColorWriteMask_Blue);
  desc.label = {"scatter_blur", WGPU_STRLEN};
  desc.layout = scatterLayout_.pipelineLayout();
  desc.vertex.module = frag.module = scatterModule_;
  desc.vertex.entryPoint = {"fullscreenVertex", WGPU_STRLEN};
  frag.entryPoint = {"scatterBlurFragment", WGPU_STRLEN};
  frag.targetCount = 1;
  frag.targets = &target;
  desc.fragment = &frag;
  scatterBlurPipeline_ = pipelines_.addRender(desc);
}

ProgramKey Renderer::scatterKey(uint32_t program, uint32_t samples) const
{
  ProgramKey k = frameKey(program, version_, samples, mainTargets_);
  k.scatter = true;
  k.tint = scatterTint_;
  return k;
}

void Renderer::requestScatter(uint32_t program, uint32_t samples)
{
  if (scatter_) {
    pipelineFor(scatterKey(program, samples));
  }
}

int Renderer::scatterPipelineFor(uint32_t program, PassKind kind)
{
  const uint32_t samples = kind == PassKind::ScatterMsaa ? 4 : 1;
  /* A program drawn with the fixed material instead has id.z 0, so the main pass drew all its light: none here. */
  if (program != 0) {
    const int own = findPipeline(frameKey(program, version_, samples, mainTargets_));
    if (own < 0 || pipelines_.state(own) != gpu::PipelineState::Ready) {
      return -1;
    }
  }
  const int p = findPipeline(scatterKey(program, samples));
  return p >= 0 && pipelines_.state(p) == gpu::PipelineState::Ready ? p : -1;
}

void Renderer::encodeScatterLight(FrameContext &c, WGPUCommandEncoder enc)
{
  Renderer &r = c.renderer;
  const bool msaa = c.samples > 1;
  const char *const resolved[3] = {"scatter_light", "scatter_shape", "scatter_tint"};
  const char *const drawn[3] = {"scatter_light_msaa", "scatter_shape_msaa", "scatter_tint_msaa"};
  const uint32_t count = r.scatterTint_ ? 3 : 2;
  WGPURenderPassColorAttachment colors[3];
  for (uint32_t i = 0; i < count; i++) {
    colors[i] = WGPU_RENDER_PASS_COLOR_ATTACHMENT_INIT;
    colors[i].view = c.view(msaa ? drawn[i] : resolved[i]);
    colors[i].resolveTarget = msaa ? c.view(resolved[i]) : nullptr;
    colors[i].loadOp = WGPULoadOp_Clear;
    colors[i].storeOp = msaa ? WGPUStoreOp_Discard : c.store(resolved[i]);
    colors[i].clearValue = {0.0, 0.0, 0.0, 0.0};
  }
  WGPURenderPassDepthStencilAttachment depth = WGPU_RENDER_PASS_DEPTH_STENCIL_ATTACHMENT_INIT;
  depth.view = c.view(msaa ? "depth_msaa" : "depth_main");
  depth.depthReadOnly = true;
  WGPURenderPassDescriptor rp = WGPU_RENDER_PASS_DESCRIPTOR_INIT;
  rp.label = {"scatter_light", WGPU_STRLEN};
  rp.colorAttachmentCount = count;
  rp.colorAttachments = colors;
  rp.depthStencilAttachment = &depth;
  WGPURenderPassEncoder pass = wgpuCommandEncoderBeginRenderPass(enc, &rp);
  const uint32_t drawnObjects = r.drawLists(pass, c.cache, msaa ? PassKind::ScatterMsaa : PassKind::Scatter, c.camera,
                                            c.out);
  if (c.sample == 0) {
    c.out->counts.scatterObjects = drawnObjects;
  }
  wgpuRenderPassEncoderEnd(pass);
  wgpuRenderPassEncoderRelease(pass);
}

void Renderer::encodeScatterBlur(FrameContext &c, WGPUCommandEncoder enc)
{
  Renderer &r = c.renderer;
  WGPURenderPassColorAttachment color = WGPU_RENDER_PASS_COLOR_ATTACHMENT_INIT;
  color.view = c.view("radiance");
  color.loadOp = WGPULoadOp_Load;
  color.storeOp = c.store("radiance");
  /* Made each frame: it holds pooled textures. Without the base color's target its slot holds the light again, and
   * without marked back faces, or copies, a 1×1 stands in for theirs. */
  WGPUTextureView tint = c.view("scatter_tint"), mask = c.view("back_mask"), copy = c.view("copy");
  WGPUBindGroup group =
      makeGroup(r.device_, "scatter_blur", r.scatterLayout_.group(0),
                {bufferEntry(0, r.view_.buffer()), bufferEntry(1, r.scatterTable_.buffer()),
                 viewEntry(2, c.view("scatter_light")), viewEntry(3, c.view("scatter_shape")),
                 viewEntry(4, tint != nullptr ? tint : c.view("scatter_light")), viewEntry(5, c.view("depth")),
                 viewEntry(6, c.view("normal")), viewEntry(7, c.view("id")),
                 viewEntry(8, mask != nullptr ? mask : r.noMaskView_),
                 viewEntry(9, copy != nullptr ? copy : r.noFaceView_)});
  WGPURenderPassDescriptor rp = WGPU_RENDER_PASS_DESCRIPTOR_INIT;
  rp.label = {"scatter_blur", WGPU_STRLEN};
  rp.colorAttachmentCount = 1;
  rp.colorAttachments = &color;
  WGPURenderPassEncoder pass = wgpuCommandEncoderBeginRenderPass(enc, &rp);
  wgpuRenderPassEncoderSetPipeline(pass, r.pipelines_.render(r.scatterBlurPipeline_));
  wgpuRenderPassEncoderSetBindGroup(pass, 0, group, 0, nullptr);
  wgpuRenderPassEncoderDraw(pass, 3, 1, 0, 0);
  wgpuRenderPassEncoderEnd(pass);
  wgpuRenderPassEncoderRelease(pass);
  wgpuBindGroupRelease(group);
}

string Renderer::scatterTooSmall(const RenderWorld &world, const ViewMatrices &v, uint32_t height) const
{
  /* At the object's centre's depth: a scattering material whose widest d is under half a pixel shows nothing. An object
   * counts when one of its materials does, and an object with copies when all do, in every place. */
  const double over = 2.0 / (v.projection.at(1, 1) * double(height));
  const double3 forward(-v.view.at(2, 0), -v.view.at(2, 1), -v.view.at(2, 2));
  int small = 0;
  PlacedMaterials materials(world);
  for (const RenderObject &o : world.objects) {
    if (!o.visible) {
      continue;
    }
    /* Whether a fixed material's scattering shows nothing in some place, and whether one's shows in some place. */
    bool narrow = false, shown = false;
    materials.of(o, [&](const RenderMaterial &m, const Mat4d &at) {
      if (m.shader >= 0 || !world.scatters(m)) {
        return;
      }
      const double widest = std::fmax(m.scatterDistance[0], std::fmax(m.scatterDistance[1], m.scatterDistance[2]));
      const double3 centre(at.at(0, 3) - v.origin[0], at.at(1, 3) - v.origin[1], at.at(2, 3) - v.origin[2]);
      const double depth = centre.dot(forward);
      const double pixel = over * (std::fabs(v.projection.at(3, 2)) * depth + v.projection.at(3, 3));
      const bool tooSmall = pixel > 0.0 && widest < 0.5 * pixel;
      (tooSmall ? narrow : shown) = true;
    });
    small += narrow && (o.placements == 0 || !shown) ? 1 : 0;
  }
  if (small == 0) {
    return string();
  }
  char buf[256];
  snprintf(buf, sizeof(buf),
           "%d object%s scatter%s light over less than half a pixel at this distance, so scattering shows nothing "
           "there. Raise Subsurface Scale, or move the camera closer.",
           small, small > 1 ? "s" : "", small > 1 ? "" : "s");
  return string(buf);
}

} // namespace forgedcc::render
