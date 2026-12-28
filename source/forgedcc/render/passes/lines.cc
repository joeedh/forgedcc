/* Outlines, cavity and sharpening (renderer.h; docs/renderer/readable-data.md):
 * the passes `lines` and `sharpen`, their settings' check, and what they need made once.
 *
 * `lines` (shaders/lines.slang) makes `factor`, which the tone map multiplies the picture by, from the depth, normals,
 * ids, face numbers, copies (a copy is told apart as another object is) and triangles' planes of `prepass_faces`:
 * - Outline: a pixel is on a line when a neighbour within the width has another object or face, or isn't on the
 *   pixel's surface; the nearer of the two takes the line, so lines don't double. Two neighbours are on one surface
 *   when 1 / depth changes between them by what the triangles' planes around there give. The shading normals don't
 *   count, as they can lean away from the triangles. Behind a crest, where the ground is seen nearly edge-on and its
 *   plane reaches any depth, the ground beyond has to go about as steeply. Between faces that meet at less than the
 *   smooth angle the line fades, and is gone at half of it.
 * - Cavity: the change of normal across the width, along x and along y, signed by whether the normals turn away from
 *   each other (convex, lightened) or towards each other (concave, darkened). Neighbours not on the pixel's surface
 *   or of another object are left out, so a jump in depth has no effect.
 * `sharpen` (shaders/sharpen.slang) makes `display` from `display_soft`: the pixel pushed away from the mean of its 4
 * neighbours, then kept within the range of the 5. */
#include "forgedcc/render/formats.h"
#include "forgedcc/render/pipeline/handles.h"
#include "forgedcc/render/pipeline/plan.h"
#include "forgedcc/render/renderer.h"

#include <cmath>
#include <cstdio>

namespace forgedcc::render {

using coredcc::Status;
using coredcc::StatusCode;
using namespace pipeline;

namespace {

/* The pool's key for the sharpen pass's bind group of `display_soft` and the uniform. */
constexpr uint64_t kSharpenGroup = 3;
constexpr float kHalfPi = 1.5707963267948966f;

void drawFullscreen(WGPURenderPassEncoder pass, WGPURenderPipeline pipeline, WGPUBindGroup group)
{
  wgpuRenderPassEncoderSetPipeline(pass, pipeline);
  wgpuRenderPassEncoderSetBindGroup(pass, 0, group, 0, nullptr);
  wgpuRenderPassEncoderDraw(pass, 3, 1, 0, 0);
  wgpuRenderPassEncoderEnd(pass);
  wgpuRenderPassEncoderRelease(pass);
}

Status outOfRange(const char *name, float value, const char *range)
{
  char buf[160];
  snprintf(buf, sizeof(buf), "%s is %g: %s", name, double(value), range);
  return Status::error(StatusCode::InvalidArgument, buf);
}

bool within(float v, float lo, float hi)
{
  return v >= lo && v <= hi; /* false for NaN */
}

} // namespace

Status Renderer::checkLines(const FrameSettings &s)
{
  /* Checked with the effects off too, as AO's are: a wrong value is the script's mistake either way. */
  if (!within(s.outline.strength, 0.0f, 1.0f)) {
    return outOfRange("outline.strength", s.outline.strength, "it goes from 0 (no line) to 1 (black)");
  }
  if (!within(s.outline.width, 0.25f, 8.0f)) {
    return outOfRange("outline.width", s.outline.width, "give pixels at a picture height of 512, from 0.25 to 8");
  }
  if (!within(s.outline.smoothAngle, 0.0f, kHalfPi)) {
    return outOfRange("outline.smoothAngle", s.outline.smoothAngle, "give radians from 0 to 1.5708 (90 degrees)");
  }
  if (!within(s.cavity.ridge, 0.0f, 1.0f)) {
    return outOfRange("cavity.ridge", s.cavity.ridge, "it goes from 0 to 1");
  }
  if (!within(s.cavity.valley, 0.0f, 1.0f)) {
    return outOfRange("cavity.valley", s.cavity.valley, "it goes from 0 to 1");
  }
  if (!within(s.cavity.width, 0.25f, 8.0f)) {
    return outOfRange("cavity.width", s.cavity.width, "give pixels at a picture height of 512, from 0.25 to 8");
  }
  if (!within(s.sharpen.strength, 0.0f, 1.0f)) {
    return outOfRange("sharpen.strength", s.sharpen.strength, "it goes from 0 to 1");
  }
  return Status();
}

GpuLines Renderer::makeGpuLines(const FrameSettings &s)
{
  const float scale = float(s.height) / 512.0f;
  GpuLines g = {};
  g.outline[0] = s.outline.strength;
  g.outline[1] = s.outline.width * scale;
  g.outline[2] = s.outline.smoothAngle;
  g.outline[3] = s.outline.on ? 1.0f : 0.0f;
  g.cavity[0] = s.cavity.ridge;
  g.cavity[1] = s.cavity.valley;
  g.cavity[2] = s.cavity.width * scale;
  g.cavity[3] = s.cavity.on ? 1.0f : 0.0f;
  g.sharpen[0] = s.sharpen.strength;
  return g;
}

Status Renderer::initLines()
{
  using namespace gpu;
  const WGPUShaderStage frag = WGPUShaderStage_Fragment;
  const WGPUTextureSampleType unfilterable = WGPUTextureSampleType_UnfilterableFloat;
  const WGPUTextureViewDimension d2 = WGPUTextureViewDimension_2D;
  Status s = linesLayout_.init(device_,
                               {uniformEntry(0, 0, frag, sizeof(GpuView)), uniformEntry(0, 1, frag, sizeof(GpuLines)),
                                textureEntry(0, 2, d2, unfilterable, frag), textureEntry(0, 3, d2, unfilterable, frag),
                                textureEntry(0, 4, d2, WGPUTextureSampleType_Uint, frag),
                                textureEntry(0, 5, d2, WGPUTextureSampleType_Uint, frag),
                                textureEntry(0, 6, d2, WGPUTextureSampleType_Uint, frag),
                                textureEntry(0, 7, d2, WGPUTextureSampleType_Uint, frag)},
                               "lines");
  if (s.ok()) {
    s = postLinesLayout_.init(device_,
                              {textureEntry(0, 0, d2, unfilterable, frag), uniformEntry(0, 1, frag, sizeof(GpuPost)),
                               textureEntry(0, 2, d2, WGPUTextureSampleType_Uint, frag),
                               textureEntry(0, 3, d2, unfilterable, frag)},
                              "post, lines");
  }
  if (s.ok()) {
    s = sharpenLayout_.init(device_,
                            {textureEntry(0, 0, d2, unfilterable, frag), uniformEntry(0, 1, frag, sizeof(GpuLines))},
                            "sharpen");
  }
  if (s.ok()) {
    s = compileForLayout(device_, compiler_, "lines", {"fullscreenVertex", "linesFragment"}, linesLayout_,
                         &linesModule_);
  }
  if (s.ok()) {
    s = compileForLayout(device_, compiler_, "post", {"fullscreenVertex", "toneMapLinesFragment"}, postLinesLayout_,
                         &postLinesModule_);
  }
  if (s.ok()) {
    s = compileForLayout(device_, compiler_, "sharpen", {"fullscreenVertex", "sharpenFragment"}, sharpenLayout_,
                         &sharpenModule_);
  }
  if (s.ok()) {
    s = lines_.init(device_, "lines", sizeof(GpuLines));
  }
  if (!s.ok()) {
    return s;
  }
  device_.pushErrorScopes();
  const WGPUTextureUsage usage = WGPUTextureUsage(WGPUTextureUsage_TextureBinding | WGPUTextureUsage_RenderAttachment);
  noMask_ = makeTexture(device_, "no back faces", 1, 1, kMaskFormat, usage);
  noMaskView_ = wgpuTextureCreateView(noMask_, nullptr);
  noFace_ = makeTexture(device_, "no faces", 1, 1, kFaceFormat, usage);
  noFaceView_ = wgpuTextureCreateView(noFace_, nullptr);
  return device_.popErrorScopes("the lines' stand-ins");
}

void Renderer::addLinesPipelines()
{
  WGPURenderPipelineDescriptor desc = WGPU_RENDER_PIPELINE_DESCRIPTOR_INIT;
  WGPUFragmentState frag = WGPU_FRAGMENT_STATE_INIT;
  WGPUColorTargetState targets[2] = {WGPU_COLOR_TARGET_STATE_INIT, WGPU_COLOR_TARGET_STATE_INIT};
  desc.vertex.entryPoint = {"fullscreenVertex", WGPU_STRLEN};
  desc.fragment = &frag;
  frag.targets = targets;

  desc.label = {"lines", WGPU_STRLEN};
  desc.layout = linesLayout_.pipelineLayout();
  desc.vertex.module = frag.module = linesModule_;
  frag.entryPoint = {"linesFragment", WGPU_STRLEN};
  targets[0].format = kFactorFormat;
  frag.targetCount = 1;
  linesPipeline_ = pipelines_.addRender(desc);

  desc.label = {"post, lines", WGPU_STRLEN};
  desc.layout = postLinesLayout_.pipelineLayout();
  desc.vertex.module = frag.module = postLinesModule_;
  frag.entryPoint = {"toneMapLinesFragment", WGPU_STRLEN};
  targets[0].format = kHdrFormat;
  targets[1].format = kDisplayFormat;
  frag.targetCount = 2;
  postLinesPipeline_ = pipelines_.addRender(desc);

  desc.label = {"sharpen", WGPU_STRLEN};
  desc.layout = sharpenLayout_.pipelineLayout();
  desc.vertex.module = frag.module = sharpenModule_;
  frag.entryPoint = {"sharpenFragment", WGPU_STRLEN};
  targets[0].format = kDisplayFormat;
  frag.targetCount = 1;
  sharpenPipeline_ = pipelines_.addRender(desc);
}

void Renderer::encodeLines(FrameContext &c, WGPUCommandEncoder enc)
{
  Renderer &r = c.renderer;
  WGPURenderPassColorAttachment color = WGPU_RENDER_PASS_COLOR_ATTACHMENT_INIT;
  color.view = c.view("factor");
  color.loadOp = WGPULoadOp_Clear;
  color.storeOp = c.store("factor");
  color.clearValue = {1.0, 1.0, 1.0, 1.0};
  /* Made each frame: it holds pooled textures. */
  WGPUBindGroup group = makeGroup(r.device_, "lines", r.linesLayout_.group(0),
                                  {bufferEntry(0, r.view_.buffer()), bufferEntry(1, r.lines_.buffer()),
                                   viewEntry(2, c.view("depth")), viewEntry(3, c.view("normal")),
                                   viewEntry(4, c.view("id")), viewEntry(5, c.view("face")),
                                   viewEntry(6, c.view("copy")), viewEntry(7, c.view("plane"))});
  WGPURenderPassDescriptor rp = WGPU_RENDER_PASS_DESCRIPTOR_INIT;
  rp.label = {"lines", WGPU_STRLEN};
  rp.colorAttachmentCount = 1;
  rp.colorAttachments = &color;
  drawFullscreen(wgpuCommandEncoderBeginRenderPass(enc, &rp), r.pipelines_.render(r.linesPipeline_), group);
  wgpuBindGroupRelease(group);
}

void Renderer::encodeSharpen(FrameContext &c, WGPUCommandEncoder enc)
{
  Renderer &r = c.renderer;
  WGPURenderPassColorAttachment color = WGPU_RENDER_PASS_COLOR_ATTACHMENT_INIT;
  color.view = c.view("display");
  color.loadOp = WGPULoadOp_Clear;
  color.storeOp = c.store("display");
  color.clearValue = {0.0, 0.0, 0.0, 1.0};
  WGPUBindGroup group =
      c.pool.group(targetIndex(c.targets, "display_soft"), kSharpenGroup, [&r](WGPUTextureView soft) {
        return makeGroup(r.device_, "sharpen", r.sharpenLayout_.group(0),
                         {viewEntry(0, soft), bufferEntry(1, r.lines_.buffer())});
      });
  WGPURenderPassDescriptor rp = WGPU_RENDER_PASS_DESCRIPTOR_INIT;
  rp.label = {"sharpen", WGPU_STRLEN};
  rp.colorAttachmentCount = 1;
  rp.colorAttachments = &color;
  drawFullscreen(wgpuCommandEncoderBeginRenderPass(enc, &rp), r.pipelines_.render(r.sharpenPipeline_), group);
}

} // namespace forgedcc::render
