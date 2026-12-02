#include "pipelines.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace s2 {

using coredcc::Result;
using coredcc::Status;
using coredcc::StatusCode;
using forgedcc::gpu::BindingKind;
using forgedcc::gpu::CompiledProgram;
using forgedcc::gpu::Device;
using forgedcc::gpu::ShaderBinding;
using litestl::util::string;
using litestl::util::Vector;

Result<WGPUShaderModule> createModule(Device &device, const string &wgsl, string *warnings)
{
  device.pushErrorScopes();
  WGPUShaderSourceWGSL src = WGPU_SHADER_SOURCE_WGSL_INIT;
  src.code = {wgsl.c_str(), WGPU_STRLEN};
  WGPUShaderModuleDescriptor desc = WGPU_SHADER_MODULE_DESCRIPTOR_INIT;
  desc.nextInChain = &src.chain;
  WGPUShaderModule module = wgpuDeviceCreateShaderModule(device.device(), &desc);

  struct Got {
    string errors, warnings;
  } got;
  WGPUCompilationInfoCallbackInfo cb = WGPU_COMPILATION_INFO_CALLBACK_INFO_INIT;
  cb.mode = WGPUCallbackMode_WaitAnyOnly;
  cb.callback = [](WGPUCompilationInfoRequestStatus, WGPUCompilationInfo const *info, void *u1, void *) {
    Got &g = *static_cast<Got *>(u1);
    for (size_t i = 0; info != nullptr && i < info->messageCount; i++) {
      const WGPUCompilationMessage &m = info->messages[i];
      char where[48];
      snprintf(where, sizeof(where), "line %llu: ", (unsigned long long)m.lineNum);
      string &to = m.type == WGPUCompilationMessageType_Error ? g.errors : g.warnings;
      to += string(where) + forgedcc::gpu::toString(m.message).c_str() + "\n";
    }
  };
  cb.userdata1 = &got;
  Status s = device.wait(wgpuShaderModuleGetCompilationInfo(module, cb), "compilation info");
  Status scopes = device.popErrorScopes("the shader module");
  if (warnings != nullptr) {
    *warnings += got.warnings;
  }
  if (s.ok() && got.errors.size() > 0) {
    s = Status::error(StatusCode::InvalidArgument, string("WGSL errors:\n") + got.errors.c_str());
  }
  if (s.ok()) {
    s = std::move(scopes);
  }
  if (!s.ok()) {
    wgpuShaderModuleRelease(module);
    return s;
  }
  return module;
}

Result<WGPUComputePipeline> createComputePipeline(Device &device, WGPUShaderModule module, WGPUPipelineLayout layout,
                                                  const char *entryPoint)
{
  device.pushErrorScopes();
  WGPUComputePipelineDescriptor desc = WGPU_COMPUTE_PIPELINE_DESCRIPTOR_INIT;
  desc.layout = layout;
  desc.compute.module = module;
  desc.compute.entryPoint = {entryPoint, WGPU_STRLEN};
  WGPUComputePipeline pipeline = wgpuDeviceCreateComputePipeline(device.device(), &desc);
  Status s = device.popErrorScopes(entryPoint);
  if (!s.ok()) {
    wgpuComputePipelineRelease(pipeline);
    return s;
  }
  return pipeline;
}

Result<WGPURenderPipeline> createRenderPipeline(Device &device, WGPUShaderModule module, WGPUPipelineLayout layout,
                                                const char *vertex, const char *fragment, WGPUTextureFormat colorFormat,
                                                WGPUTextureFormat depthFormat)
{
  device.pushErrorScopes();
  WGPURenderPipelineDescriptor desc = WGPU_RENDER_PIPELINE_DESCRIPTOR_INIT;
  desc.layout = layout;
  desc.vertex.module = module;
  desc.vertex.entryPoint = {vertex, WGPU_STRLEN};
  WGPUColorTargetState target = WGPU_COLOR_TARGET_STATE_INIT;
  target.format = colorFormat;
  WGPUFragmentState frag = WGPU_FRAGMENT_STATE_INIT;
  frag.module = module;
  frag.entryPoint = {fragment, WGPU_STRLEN};
  frag.targetCount = colorFormat == WGPUTextureFormat_Undefined ? 0 : 1;
  frag.targets = frag.targetCount ? &target : nullptr;
  desc.fragment = &frag;
  WGPUDepthStencilState depth = WGPU_DEPTH_STENCIL_STATE_INIT;
  if (depthFormat != WGPUTextureFormat_Undefined) {
    depth.format = depthFormat;
    depth.depthWriteEnabled = WGPUOptionalBool_True;
    depth.depthCompare = WGPUCompareFunction_Always;
    desc.depthStencil = &depth;
  }
  WGPURenderPipeline pipeline = wgpuDeviceCreateRenderPipeline(device.device(), &desc);
  Status s = device.popErrorScopes(fragment);
  if (!s.ok()) {
    wgpuRenderPipelineRelease(pipeline);
    return s;
  }
  return pipeline;
}

namespace {

/** The number after `key` in [begin, end), or -1. */
long numberAfter(const char *begin, const char *end, const char *key)
{
  const size_t n = strlen(key);
  for (const char *p = begin; p + n < end; p++) {
    if (strncmp(p, key, n) == 0) {
      return strtol(p + n, nullptr, 10);
    }
  }
  return -1;
}

/** Whether the WGSL declaration in [begin, end) declares a binding of @p kind. */
bool kindMatches(const char *begin, const char *end, BindingKind kind)
{
  string decl;
  for (const char *p = begin; p < end; p++) {
    decl += *p;
  }
  const char *d = decl.c_str();
  switch (kind) {
    case BindingKind::UniformBuffer:
      return strstr(d, "var<uniform>") != nullptr;
    case BindingKind::StorageBuffer:
      return strstr(d, "var<storage, read_write>") != nullptr;
    case BindingKind::ReadOnlyStorageBuffer:
      return strstr(d, "var<storage, read>") != nullptr || strstr(d, "var<storage>") != nullptr;
    case BindingKind::Texture:
      return strstr(d, "texture_2d<") != nullptr || strstr(d, "texture_cube<") != nullptr;
    case BindingKind::DepthTexture:
      return strstr(d, "texture_depth_") != nullptr;
    case BindingKind::Sampler:
      return strstr(d, "sampler") != nullptr && strstr(d, "sampler_comparison") == nullptr;
    case BindingKind::ComparisonSampler:
      return strstr(d, "sampler_comparison") != nullptr;
  }
  return false;
}

} // namespace

Status checkBindingsAgainstWgsl(const CompiledProgram &program)
{
  string problems;
  char buf[200];
  const int count = int(program.bindings.size());
  Vector<int> seen;
  for (int i = 0; i < count; i++) {
    seen.append(0);
  }
  for (const char *line = program.wgsl.c_str(); *line;) {
    const char *eol = strchr(line, '\n');
    const char *end = eol ? eol : line + strlen(line);
    const long binding = numberAfter(line, end, "@binding(");
    const long group = numberAfter(line, end, "@group(");
    if (binding >= 0 && group >= 0) {
      int found = -1;
      for (int i = 0; i < count; i++) {
        if (long(program.bindings[i].group) == group && long(program.bindings[i].binding) == binding) {
          found = i;
        }
      }
      if (found < 0) {
        snprintf(buf, sizeof(buf), "  (%ld,%ld) is in the WGSL, not in the reflection\n", group, binding);
        problems += buf;
      } else {
        seen[found] = 1;
        const ShaderBinding &b = program.bindings[found];
        if (!kindMatches(line, end, b.kind)) {
          snprintf(buf, sizeof(buf), "  (%ld,%ld) %s: the reflection says %s, the WGSL doesn't\n", group, binding,
                   b.name.c_str(), forgedcc::gpu::bindingKindName(b.kind));
          problems += buf;
        }
        if (b.visibility == WGPUShaderStage_None) {
          snprintf(buf, sizeof(buf), "  (%ld,%ld) %s is declared, but the reflection says no stage uses it\n", group,
                   binding, b.name.c_str());
          problems += buf;
        }
      }
    }
    line = eol ? eol + 1 : end;
  }
  for (int i = 0; i < count; i++) {
    const ShaderBinding &b = program.bindings[i];
    if (!seen[i] && b.visibility != WGPUShaderStage_None) {
      snprintf(buf, sizeof(buf), "  (%u,%u) %s is used, but the WGSL doesn't declare it\n", b.group, b.binding,
               b.name.c_str());
      problems += buf;
    }
  }
  if (problems.size() == 0) {
    return Status();
  }
  return Status::error(StatusCode::Internal, string("reflection and WGSL disagree:\n") + problems.c_str());
}

} // namespace s2
