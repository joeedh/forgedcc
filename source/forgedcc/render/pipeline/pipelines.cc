/* The renderer's pipelines (renderer.h): the fixed ones, made at init, and a material program's main pass. */
#include "forgedcc/render/formats.h"
#include "forgedcc/render/renderer.h"

namespace forgedcc::render {

using coredcc::Status;
using coredcc::StatusCode;
using litestl::util::string;

namespace {

/* The shadow pass's bias, away from the sun (reversed depth, so negative): the 3×3 filter with
 * bilinear taps compares a point with the map up to 2 texels away, so a surface needs 2 texels of
 * its own slope, and some to spare. */
constexpr int32_t kShadowDepthBias = -16;
constexpr float kShadowSlopeBias = -3.0f;

} // namespace

int Renderer::addMainPipeline(WGPUShaderModule fragment, uint32_t samples, const char *label)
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
  desc.label = {label, WGPU_STRLEN};
  desc.layout = mainLayout_.pipelineLayout();
  desc.vertex.module = meshModule_;
  desc.vertex.entryPoint = {"meshVertex", WGPU_STRLEN};
  desc.vertex.bufferCount = 2;
  desc.vertex.buffers = buffers;
  desc.primitive.topology = WGPUPrimitiveTopology_TriangleList;
  desc.primitive.frontFace = WGPUFrontFace_CCW;
  desc.primitive.cullMode = WGPUCullMode_Back;
  desc.multisample.count = samples;
  WGPUDepthStencilState depth = WGPU_DEPTH_STENCIL_STATE_INIT;
  depth.format = kDepthFormat;
  depth.depthWriteEnabled = WGPUOptionalBool_True;
  depth.depthCompare = WGPUCompareFunction_Greater;
  desc.depthStencil = &depth;
  WGPUColorTargetState color = WGPU_COLOR_TARGET_STATE_INIT;
  color.format = kHdrFormat;
  WGPUFragmentState frag = WGPU_FRAGMENT_STATE_INIT;
  frag.module = fragment;
  frag.entryPoint = {"mainFragment", WGPU_STRLEN};
  frag.targetCount = 1;
  frag.targets = &color;
  desc.fragment = &frag;
  return pipelines_.addRender(desc);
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
  WGPUDepthStencilState shadowDepth = depth;
  shadowDepth.depthBias = kShadowDepthBias;
  shadowDepth.depthBiasSlopeScale = kShadowSlopeBias;
  desc.label = {"shadow", WGPU_STRLEN};
  desc.depthStencil = &shadowDepth;
  desc.primitive.cullMode = WGPUCullMode_None; /* open meshes cast too */
  desc.fragment = nullptr;
  shadowPipeline_ = pipelines_.addRender(desc);

  desc.label = {"prepass", WGPU_STRLEN};
  desc.depthStencil = &depth;
  desc.primitive.cullMode = WGPUCullMode_Back;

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

  mainPipeline_ = addMainPipeline(meshModule_, 1, "main");
  mainMsaaPipeline_ = addMainPipeline(meshModule_, 4, "main, 4 samples");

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
}

Status Renderer::pipelinesReady(double seconds)
{
  Status s = pipelines_.waitAll(seconds);
  if (!s.ok()) {
    return s;
  }
  for (int i : {shadowPipeline_, prepassPipeline_, mainPipeline_, skyPipeline_, mainMsaaPipeline_, skyMsaaPipeline_,
                postPipeline_, backFacePipeline_, postMarkedPipeline_}) {
    if (pipelines_.state(i) != gpu::PipelineState::Ready) {
      return Status::error(StatusCode::Internal, string("a pipeline failed: ") + pipelines_.error(i));
    }
  }
  return Status();
}

} // namespace forgedcc::render
