/* The renderer's pipelines (renderer.h): the fixed ones, made at init, and the main pass's by ProgramKey. */
#include "forgedcc/render/formats.h"
#include "forgedcc/render/renderer.h"

#include <cstdio>

namespace forgedcc::render {

using coredcc::Status;
using coredcc::StatusCode;
using litestl::util::string;

namespace {

/* The shadow pass's bias, away from the sun (reversed depth, so negative): the 3×3 filter with
 * bilinear taps compares a point with the map up to 2 texels away, so a surface needs 2 texels of
 * its own slope, and some to spare. The lookup allows for the slope of the surface it is for (planeTaps in lighting.slang). */
constexpr int32_t kShadowDepthBias = -16;
constexpr float kShadowSlopeBias = -3.0f;

} // namespace

int Renderer::addMainPipeline(WGPUShaderModule fragment, const ProgramKey &key, uint32_t uvSets)
{
  char label[128];
  snprintf(label, sizeof(label), "%s: program %u, %s, %u sample%s%s%s%s", key.scatter ? "scatter_light" : "main",
           key.program,
           key.version == ProgramVersion::Plain ? "plain" : (key.version == ProgramVersion::Full ? "full" : "sized"),
           key.samples, key.samples > 1 ? "s" : "", key.targets > 1 ? ", soft shadows" : "",
           key.tint ? ", base color after" : "", key.gathered ? ", bounced light" : "");
  /* Positions, normals, then a buffer a UV set. */
  WGPUVertexAttribute attributes[2 + kMaxUvSets];
  WGPUVertexBufferLayout buffers[2 + kMaxUvSets];
  for (uint32_t i = 0; i < 2 + uvSets; i++) {
    attributes[i] = WGPU_VERTEX_ATTRIBUTE_INIT;
    attributes[i].format = i < 2 ? WGPUVertexFormat_Float32x3 : WGPUVertexFormat_Float32x2;
    attributes[i].offset = 0;
    attributes[i].shaderLocation = i;
    buffers[i] = WGPU_VERTEX_BUFFER_LAYOUT_INIT;
    buffers[i].stepMode = WGPUVertexStepMode_Vertex;
    buffers[i].arrayStride = i < 2 ? 12 : 8;
    buffers[i].attributeCount = 1;
    buffers[i].attributes = &attributes[i];
  }
  WGPURenderPipelineDescriptor desc = WGPU_RENDER_PIPELINE_DESCRIPTOR_INIT;
  desc.label = {label, WGPU_STRLEN};
  desc.layout = mainLayout_.pipelineLayout();
  desc.vertex.module = uvSets > 0 ? fragment : meshModule_; /* programs.cc, withEntryPoints */
  desc.vertex.entryPoint = {uvSets > 0 ? "uvVertex" : "meshVertex", WGPU_STRLEN};
  desc.vertex.bufferCount = 2 + uvSets;
  desc.vertex.buffers = buffers;
  desc.primitive.topology = WGPUPrimitiveTopology_TriangleList;
  desc.primitive.frontFace = WGPUFrontFace_CCW;
  desc.primitive.cullMode = WGPUCullMode_Back;
  desc.multisample.count = key.samples;
  WGPUDepthStencilState depth = WGPU_DEPTH_STENCIL_STATE_INIT;
  depth.format = kDepthFormat;
  depth.depthWriteEnabled = WGPUOptionalBool_True;
  depth.depthCompare = WGPUCompareFunction_Greater;
  /* scatter_light draws again what the main pass drew, with its depth buffer read only: the same vertex shader
   * gives the same depths, so Equal keeps exactly the surfaces seen (docs/plans/2026-12-21-subsurface-scattering.md). */
  if (key.scatter) {
    depth.depthWriteEnabled = WGPUOptionalBool_False;
    depth.depthCompare = WGPUCompareFunction_Equal;
  }
  desc.depthStencil = &depth;
  WGPUColorTargetState colors[4];
  for (WGPUColorTargetState &c : colors) {
    c = WGPU_COLOR_TARGET_STATE_INIT;
    c.format = kHdrFormat;
  }
  WGPUFragmentState frag = WGPU_FRAGMENT_STATE_INIT;
  frag.module = fragment;
  frag.entryPoint = {key.targets > 1 ? "separateFragment" : "mainFragment", WGPU_STRLEN};
  frag.targetCount = key.targets;
  if (key.scatter) {
    const char *const entries[2][2] = {{"scatterFragment", "scatterSeparateFragment"},
                                       {"scatterTintFragment", "scatterTintSeparateFragment"}};
    frag.entryPoint = {entries[key.tint ? 1 : 0][key.targets > 1 ? 1 : 0], WGPU_STRLEN};
    frag.targetCount = key.tint ? 3 : 2;
  }
  frag.targets = colors;
  /* The version, mesh_interface.slang's kProgramVersion, by its id. The plain one is its default, and sets none:
   * a program whose code doesn't read the version has no such constant. separateFragment has one version (stage 6c). */
  WGPUConstantEntry constants[3] = {WGPU_CONSTANT_ENTRY_INIT, WGPU_CONSTANT_ENTRY_INIT, WGPU_CONSTANT_ENTRY_INIT};
  if (key.version != ProgramVersion::Plain && key.targets == 1) {
    constants[0].key = {"0", WGPU_STRLEN};
    constants[0].value = double(uint32_t(key.version));
    frag.constantCount = 1;
  }
  /* Stage 7: kEnvironmentShadows, by its id, in both entry points. */
  if (key.environment) {
    constants[frag.constantCount].key = {"65535", WGPU_STRLEN};
    constants[frag.constantCount].value = 1.0;
    frag.constantCount++;
  }
  /* kGatheredLight, likewise. */
  if (key.gathered) {
    constants[frag.constantCount].key = {"65534", WGPU_STRLEN};
    constants[frag.constantCount].value = 1.0;
    frag.constantCount++;
  }
  frag.constants = frag.constantCount > 0 ? constants : nullptr;
  desc.fragment = &frag;
  return pipelines_.addRender(desc);
}

ProgramKey Renderer::frameKey(uint32_t program, ProgramVersion version, uint32_t samples, uint32_t targets) const
{
  ProgramKey key{program, version, samples, targets, environmentShadows_};
  key.gathered = gathered_;
  return key;
}

ProgramKey Renderer::keyFor(const ProgramKey &asked) const
{
  ProgramKey key = asked;
  for (const Program &p : programs_) {
    if (p.id == key.program && !p.versioned) {
      key.version = ProgramVersion::Plain;
      key.environment = false;
      key.gathered = false;
    }
  }
  return key;
}

int Renderer::findPipeline(const ProgramKey &asked) const
{
  const ProgramKey key = keyFor(asked);
  for (const KeyedPipeline &k : keyed_) {
    if (k.key == key) {
      return k.pipeline;
    }
  }
  return -1;
}

int Renderer::pipelineFor(const ProgramKey &asked)
{
  const int have = findPipeline(asked);
  if (have >= 0) {
    return have;
  }
  WGPUShaderModule module = asked.program == 0 ? meshModule_ : nullptr;
  uint32_t uvSets = 0;
  for (const Program &p : programs_) {
    if (p.id == asked.program && asked.program != 0) {
      module = p.module;
      uvSets = p.uvSets;
    }
  }
  if (module == nullptr) {
    return -1;
  }
  const ProgramKey key = keyFor(asked);
  const int made = addMainPipeline(module, key, uvSets);
  keyed_.append({key, made});
  return made;
}

void Renderer::makePipelines()
{
  WGPUVertexAttribute attributes[2];
  WGPUVertexBufferLayout buffers[2];
  for (uint32_t i = 0; i < 2; i++) {
    attributes[i] = WGPU_VERTEX_ATTRIBUTE_INIT;
    attributes[i].format = WGPUVertexFormat_Float32x3;
    attributes[i].offset = 0;
    attributes[i].shaderLocation = i;
    buffers[i] = WGPU_VERTEX_BUFFER_LAYOUT_INIT;
    buffers[i].stepMode = WGPUVertexStepMode_Vertex;
    buffers[i].arrayStride = 12;
    buffers[i].attributeCount = 1;
    buffers[i].attributes = &attributes[i];
  }
  WGPURenderPipelineDescriptor desc = WGPU_RENDER_PIPELINE_DESCRIPTOR_INIT;
  desc.label = {"prepass", WGPU_STRLEN};
  desc.layout = mainLayout_.pipelineLayout();
  desc.vertex.module = meshModule_;
  desc.vertex.entryPoint = {"meshVertex", WGPU_STRLEN};
  desc.vertex.bufferCount = 2;
  desc.vertex.buffers = buffers;
  desc.primitive.topology = WGPUPrimitiveTopology_TriangleList;
  desc.primitive.frontFace = WGPUFrontFace_CCW;
  desc.primitive.cullMode = WGPUCullMode_Back;
  WGPUDepthStencilState depth = WGPU_DEPTH_STENCIL_STATE_INIT;
  depth.format = kDepthFormat;
  depth.depthWriteEnabled = WGPUOptionalBool_True;
  depth.depthCompare = WGPUCompareFunction_Greater;
  desc.depthStencil = &depth;

  WGPUColorTargetState prepassTargets[3] = {WGPU_COLOR_TARGET_STATE_INIT, WGPU_COLOR_TARGET_STATE_INIT,
                                            WGPU_COLOR_TARGET_STATE_INIT};
  prepassTargets[0].format = kLinearDepthFormat;
  prepassTargets[1].format = kHdrFormat;
  prepassTargets[2].format = kIdFormat;
  WGPUFragmentState frag = WGPU_FRAGMENT_STATE_INIT;
  frag.module = meshModule_;
  frag.entryPoint = {"prepassFragment", WGPU_STRLEN};
  frag.targetCount = 3;
  frag.targets = prepassTargets;
  desc.fragment = &frag;
  prepassPipeline_ = pipelines_.addRender(desc);

  /* The prepass with faces (stage 3b): a third buffer, a float a vertex, and three more targets. */
  WGPUVertexAttribute faceAttribute = WGPU_VERTEX_ATTRIBUTE_INIT;
  faceAttribute.format = WGPUVertexFormat_Float32;
  faceAttribute.shaderLocation = 2;
  WGPUVertexBufferLayout withFaces[3] = {buffers[0], buffers[1], WGPU_VERTEX_BUFFER_LAYOUT_INIT};
  withFaces[2].stepMode = WGPUVertexStepMode_Vertex;
  withFaces[2].arrayStride = 4;
  withFaces[2].attributeCount = 1;
  withFaces[2].attributes = &faceAttribute;
  WGPUColorTargetState facesTargets[6] = {prepassTargets[0], prepassTargets[1], prepassTargets[2],
                                          WGPU_COLOR_TARGET_STATE_INIT, WGPU_COLOR_TARGET_STATE_INIT,
                                          WGPU_COLOR_TARGET_STATE_INIT};
  facesTargets[3].format = kFaceFormat;
  facesTargets[4].format = kCopyFormat;
  facesTargets[5].format = kPlaneFormat;
  desc.label = {"prepass with faces", WGPU_STRLEN};
  desc.vertex.entryPoint = {"meshFaceVertex", WGPU_STRLEN};
  desc.vertex.bufferCount = 3;
  desc.vertex.buffers = withFaces;
  frag.entryPoint = {"prepassFacesFragment", WGPU_STRLEN};
  frag.targetCount = 6;
  frag.targets = facesTargets;
  prepassFacesPipeline_ = pipelines_.addRender(desc);
  desc.vertex.entryPoint = {"meshVertex", WGPU_STRLEN};
  desc.vertex.bufferCount = 2;
  desc.vertex.buffers = buffers;
  frag.entryPoint = {"prepassFragment", WGPU_STRLEN};
  frag.targetCount = 3;
  frag.targets = prepassTargets;

  /* Back faces (stage 2b): front faces culled, tested against the prepass's depth without writing it, and pushed
   * away from the camera by the tuned bias so that the edges of closed solids stay unmarked (experiment B1). */
  WGPUDepthStencilState backDepth = depth;
  backDepth.depthWriteEnabled = WGPUOptionalBool_False;
  backDepth.depthBias = tuning.backFaceDepthBias;
  backDepth.depthBiasSlopeScale = tuning.backFaceSlopeBias;
  WGPUColorTargetState mask = WGPU_COLOR_TARGET_STATE_INIT;
  mask.format = kMaskFormat;
  desc.label = {"back faces", WGPU_STRLEN};
  desc.depthStencil = &backDepth;
  desc.primitive.cullMode = WGPUCullMode_Front;
  frag.entryPoint = {"backFaceFragment", WGPU_STRLEN};
  frag.targetCount = 1;
  frag.targets = &mask;
  backFacePipeline_ = pipelines_.addRender(desc);
  desc.depthStencil = &depth;
  desc.primitive.cullMode = WGPUCullMode_Back;
  frag.entryPoint = {"prepassFragment", WGPU_STRLEN};

  mainPipeline_ = pipelineFor({0, ProgramVersion::Plain, 1, 1});
  mainMsaaPipeline_ = pipelineFor({0, ProgramVersion::Plain, 4, 1});

  WGPUColorTargetState color = WGPU_COLOR_TARGET_STATE_INIT;
  color.format = kHdrFormat;
  frag.targetCount = 1;
  frag.targets = &color;

  /* The background: no vertex buffers, and only where the depth is still the far plane's 0. */
  WGPUDepthStencilState skyDepth = depth;
  skyDepth.depthWriteEnabled = WGPUOptionalBool_False;
  skyDepth.depthCompare = WGPUCompareFunction_GreaterEqual;
  desc.label = {"sky", WGPU_STRLEN};
  desc.vertex.entryPoint = {"skyVertex", WGPU_STRLEN};
  desc.vertex.bufferCount = 0;
  desc.vertex.buffers = nullptr;
  desc.primitive.cullMode = WGPUCullMode_None;
  desc.depthStencil = &skyDepth;
  frag.entryPoint = {"skyFragment", WGPU_STRLEN};
  skyPipeline_ = pipelines_.addRender(desc);
  WGPUColorTargetState separate[4] = {color, color, color, color};
  desc.label = {"sky, soft shadows", WGPU_STRLEN};
  frag.entryPoint = {"skySeparateFragment", WGPU_STRLEN};
  frag.targetCount = 4;
  frag.targets = separate;
  skySeparatePipeline_ = pipelines_.addRender(desc);
  frag.entryPoint = {"skyFragment", WGPU_STRLEN};
  frag.targetCount = 1;
  frag.targets = &color;
  desc.label = {"sky, 4 samples", WGPU_STRLEN};
  desc.multisample.count = 4;
  skyMsaaPipeline_ = pipelines_.addRender(desc);

  WGPURenderPipelineDescriptor post = WGPU_RENDER_PIPELINE_DESCRIPTOR_INIT;
  post.label = {"post", WGPU_STRLEN};
  post.layout = postLayout_.pipelineLayout();
  post.vertex.module = postModule_;
  post.vertex.entryPoint = {"fullscreenVertex", WGPU_STRLEN};
  WGPUColorTargetState targets[2] = {WGPU_COLOR_TARGET_STATE_INIT, WGPU_COLOR_TARGET_STATE_INIT};
  targets[0].format = kHdrFormat;
  targets[1].format = kDisplayFormat;
  WGPUFragmentState postFrag = WGPU_FRAGMENT_STATE_INIT;
  postFrag.module = postModule_;
  postFrag.entryPoint = {"toneMapFragment", WGPU_STRLEN};
  postFrag.targetCount = 2;
  postFrag.targets = targets;
  post.fragment = &postFrag;
  postPipeline_ = pipelines_.addRender(post);
  post.label = {"post, marked", WGPU_STRLEN};
  post.layout = postMarkedLayout_.pipelineLayout();
  post.vertex.module = postMarkedModule_;
  postFrag.module = postMarkedModule_;
  postFrag.entryPoint = {"toneMapMarkedFragment", WGPU_STRLEN};
  postMarkedPipeline_ = pipelines_.addRender(post);

  /* AO's two passes (passes/ao.cc), at half size into `rg32float`. */
  WGPUColorTargetState aoTarget = WGPU_COLOR_TARGET_STATE_INIT;
  aoTarget.format = kAoFormat;
  postFrag.targetCount = 1;
  postFrag.targets = &aoTarget;
  post.label = {"ao", WGPU_STRLEN};
  post.layout = aoLayout_.pipelineLayout();
  post.vertex.module = aoModule_;
  postFrag.module = aoModule_;
  postFrag.entryPoint = {"aoFragment", WGPU_STRLEN};
  aoPipeline_ = pipelines_.addRender(post);
  post.label = {"ao blur", WGPU_STRLEN};
  post.layout = aoBlurLayout_.pipelineLayout();
  post.vertex.module = aoBlurModule_;
  postFrag.module = aoBlurModule_;
  postFrag.entryPoint = {"aoBlurFragment", WGPU_STRLEN};
  aoBlurPipeline_ = pipelines_.addRender(post);
  addLinesPipelines();
  addCastPipelines();
  addAveragePipelines();
  addCombinePipelines();
  addScatterPipelines();
}

/* The casters' pipelines (stage 4a): the shadow pipeline's state, with cast.slang's vertex shader reading positions
 * only, through castLayout_. The cubes' (stage 4b) differs only in its bias. */
void Renderer::addCastPipelines()
{
  WGPUVertexAttribute position = WGPU_VERTEX_ATTRIBUTE_INIT;
  position.format = WGPUVertexFormat_Float32x3;
  position.shaderLocation = 0;
  WGPUVertexBufferLayout buffer = WGPU_VERTEX_BUFFER_LAYOUT_INIT;
  buffer.stepMode = WGPUVertexStepMode_Vertex;
  buffer.arrayStride = 12;
  buffer.attributeCount = 1;
  buffer.attributes = &position;
  WGPUDepthStencilState depth = WGPU_DEPTH_STENCIL_STATE_INIT;
  depth.format = kDepthFormat;
  depth.depthWriteEnabled = WGPUOptionalBool_True;
  depth.depthCompare = WGPUCompareFunction_Greater;
  depth.depthBias = kShadowDepthBias;
  depth.depthBiasSlopeScale = kShadowSlopeBias;
  WGPURenderPipelineDescriptor desc = WGPU_RENDER_PIPELINE_DESCRIPTOR_INIT;
  desc.label = {"sun casters", WGPU_STRLEN};
  desc.layout = castLayout_.pipelineLayout();
  desc.vertex.module = castModule_;
  desc.vertex.entryPoint = {"castVertex", WGPU_STRLEN};
  desc.vertex.bufferCount = 1;
  desc.vertex.buffers = &buffer;
  desc.primitive.topology = WGPUPrimitiveTopology_TriangleList;
  desc.primitive.frontFace = WGPUFrontFace_CCW;
  desc.primitive.cullMode = WGPUCullMode_None; /* open meshes cast too */
  desc.depthStencil = &depth;
  sunCastPipeline_ = pipelines_.addRender(desc);

  /* The cubes' (stage 4b): the tuning's slope bias only (B7). */
  depth.depthBias = tuning.cubeDepthBias;
  depth.depthBiasSlopeScale = tuning.cubeSlopeBias;
  desc.label = {"cube casters", WGPU_STRLEN};
  cubeCastPipeline_ = pipelines_.addRender(desc);
}

Status Renderer::pipelinesReady(double seconds)
{
  Status s = pipelines_.waitAll(seconds);
  if (!s.ok()) {
    return s;
  }
  for (int i : {prepassPipeline_, prepassFacesPipeline_, mainPipeline_, skyPipeline_, mainMsaaPipeline_, skyMsaaPipeline_,
                postPipeline_, backFacePipeline_, postMarkedPipeline_, aoPipeline_, aoBlurPipeline_, linesPipeline_,
                postLinesPipeline_, sharpenPipeline_, sunCastPipeline_, cubeCastPipeline_, skySeparatePipeline_,
                averageTwoPipelines_[0], averageTwoPipelines_[1], combinePipeline_, scatterBlurPipeline_}) {
    if (pipelines_.state(i) != gpu::PipelineState::Ready) {
      return Status::error(StatusCode::Internal, string("a pipeline failed: ") + pipelines_.error(i));
    }
  }
  return Status();
}

} // namespace forgedcc::render
