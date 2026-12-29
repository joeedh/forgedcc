#include "forgedcc/gpu/pipelines.h"

#include "forgedcc/gpu/compile_times.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace forgedcc::gpu {

using coredcc::Result;
using coredcc::Status;
using coredcc::StatusCode;
using litestl::util::string;
using litestl::util::Vector;

Result<WGPUShaderModule> createModule(Device &device, const string &wgsl, string *warnings, const char *label)
{
  const CompileTimer timer("module");
  device.pushErrorScopes();
  WGPUShaderSourceWGSL src = WGPU_SHADER_SOURCE_WGSL_INIT;
  src.code = {wgsl.c_str(), WGPU_STRLEN};
  WGPUShaderModuleDescriptor desc = WGPU_SHADER_MODULE_DESCRIPTOR_INIT;
  desc.nextInChain = &src.chain;
  if (label != nullptr) {
    desc.label = {label, WGPU_STRLEN};
  }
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
      to += string(where) + gpu::toString(m.message).c_str() + "\n";
    }
  };
  cb.userdata1 = &got;
  Status s = device.wait(wgpuShaderModuleGetCompilationInfo(module, cb), "compilation info");
  Status scopes = device.popErrorScopes(label ? label : "the shader module");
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
  const CompileTimer timer("pipeline");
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
  const CompileTimer timer("pipeline");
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
      return strstr(d, "texture_1d<") || strstr(d, "texture_2d<") || strstr(d, "texture_2d_array<") ||
             strstr(d, "texture_3d<") || strstr(d, "texture_cube<") || strstr(d, "texture_cube_array<");
    case BindingKind::DepthTexture:
      return strstr(d, "texture_depth_") != nullptr;
    case BindingKind::StorageTexture:
      return strstr(d, "texture_storage_") != nullptr;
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
                   b.name.c_str(), bindingKindName(b.kind));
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

PipelineSet::~PipelineSet()
{
  /* A slot whose callback never came is left allocated: the callback may still write to it. */
  const bool settled = waitAll().ok();
  for (Slot *s : slots_) {
    if (s->render) {
      wgpuRenderPipelineRelease(s->render);
    }
    if (s->compute) {
      wgpuComputePipelineRelease(s->compute);
    }
    if (settled) {
      delete s;
    }
  }
}

Status compileForLayout(Device &device, ShaderCompiler &compiler, const char *module,
                        const Vector<const char *> &entryPoints, const FixedLayout &layout, WGPUShaderModule *out)
{
  string diagnostics;
  Result<CompiledProgram> program = [&]() {
    const CompileTimer timer("slang");
    return compiler.compileModule(module, entryPoints, &diagnostics);
  }();
  if (!program.ok()) {
    return Status::error(program.status().code(),
                         string("compiling ") + module + ": " + program.status().message() + "\n" + diagnostics);
  }
  Status s = layout.check(program.value());
  if (s.ok()) {
    s = checkBindingsAgainstWgsl(program.value());
  }
  if (!s.ok()) {
    return Status::error(s.code(), string(module) + ": " + s.message());
  }
  Result<WGPUShaderModule> m = createModule(device, program.value().wgsl, nullptr, module);
  if (!m.ok()) {
    return m.status();
  }
  *out = m.value();
  return Status();
}

Status compileSourceForLayout(Device &device, ShaderCompiler &compiler, const char *module, const char *source,
                              const Vector<const char *> &entryPoints, const FixedLayout &layout, SessionKind kind,
                              WGPUShaderModule *out, string *wgsl)
{
  string diagnostics;
  Result<CompiledProgram> program = [&]() {
    const CompileTimer timer("slang");
    return compiler.compileSource(module, source, entryPoints, &diagnostics, kind);
  }();
  if (!program.ok()) {
    return Status::error(program.status().code(), string(program.status().message()) + "\n" + diagnostics);
  }
  Status s = layout.check(program.value());
  if (s.ok()) {
    s = checkBindingsAgainstWgsl(program.value());
  }
  if (!s.ok()) {
    return s;
  }
  Result<WGPUShaderModule> m = createModule(device, program.value().wgsl, nullptr, module);
  if (!m.ok()) {
    return m.status();
  }
  *out = m.value();
  if (wgsl != nullptr) {
    *wgsl = program.value().wgsl;
  }
  return Status();
}

namespace {

void settle(void *slotState, WGPUCreatePipelineAsyncStatus status, WGPUStringView message, string *error)
{
  PipelineState &state = *static_cast<PipelineState *>(slotState);
  if (status == WGPUCreatePipelineAsyncStatus_Success) {
    state = PipelineState::Ready;
    return;
  }
  state = PipelineState::Failed;
  const char *why = status == WGPUCreatePipelineAsyncStatus_ValidationError ? "validation error: "
                    : status == WGPUCreatePipelineAsyncStatus_CallbackCancelled ? "cancelled: "
                                                                                 : "internal error: ";
  *error = string(why) + gpu::toString(message).c_str();
}

} // namespace

int PipelineSet::addRender(const WGPURenderPipelineDescriptor &desc)
{
  Slot *slot = new Slot();
  WGPUCreateRenderPipelineAsyncCallbackInfo cb = WGPU_CREATE_RENDER_PIPELINE_ASYNC_CALLBACK_INFO_INIT;
  cb.mode = WGPUCallbackMode_AllowProcessEvents;
  cb.callback = [](WGPUCreatePipelineAsyncStatus status, WGPURenderPipeline pipeline, WGPUStringView message,
                   void *u1, void *) {
    Slot &s = *static_cast<Slot *>(u1);
    s.render = pipeline;
    settle(&s.state, status, message, &s.error);
  };
  cb.userdata1 = slot;
  slot->future = wgpuDeviceCreateRenderPipelineAsync(device_.device(), &desc, cb);
  slots_.append(slot);
  return int(slots_.size()) - 1;
}

int PipelineSet::addCompute(const WGPUComputePipelineDescriptor &desc)
{
  Slot *slot = new Slot();
  WGPUCreateComputePipelineAsyncCallbackInfo cb = WGPU_CREATE_COMPUTE_PIPELINE_ASYNC_CALLBACK_INFO_INIT;
  cb.mode = WGPUCallbackMode_AllowProcessEvents;
  cb.callback = [](WGPUCreatePipelineAsyncStatus status, WGPUComputePipeline pipeline, WGPUStringView message,
                   void *u1, void *) {
    Slot &s = *static_cast<Slot *>(u1);
    s.compute = pipeline;
    settle(&s.state, status, message, &s.error);
  };
  cb.userdata1 = slot;
  slot->future = wgpuDeviceCreateComputePipelineAsync(device_.device(), &desc, cb);
  slots_.append(slot);
  return int(slots_.size()) - 1;
}

PipelineState PipelineSet::state(int i)
{
  if (slots_[i]->state == PipelineState::Pending) {
    wgpuInstanceProcessEvents(device_.instance());
  }
  return slots_[i]->state;
}

WGPURenderPipeline PipelineSet::render(int i) const
{
  return slots_[i]->state == PipelineState::Ready ? slots_[i]->render : nullptr;
}

WGPUComputePipeline PipelineSet::compute(int i) const
{
  return slots_[i]->state == PipelineState::Ready ? slots_[i]->compute : nullptr;
}

void PipelineSet::release(int i)
{
  Slot &s = *slots_[i];
  if (s.state == PipelineState::Pending && !device_.wait(s.future, "a pipeline", 30.0).ok()) {
    return; /* its callback may still come: leave it */
  }
  if (s.render) {
    wgpuRenderPipelineRelease(s.render);
    s.render = nullptr;
  }
  if (s.compute) {
    wgpuComputePipelineRelease(s.compute);
    s.compute = nullptr;
  }
  s.state = PipelineState::Released;
}

const string &PipelineSet::error(int i) const
{
  return slots_[i]->error;
}

int PipelineSet::pendingCount() const
{
  int n = 0;
  for (const Slot *s : slots_) {
    n += s->state == PipelineState::Pending ? 1 : 0;
  }
  return n;
}

Status PipelineSet::waitAll(double seconds)
{
  if (pendingCount() == 0) {
    return Status();
  }
  const CompileTimer timer("pipeline");
  for (Slot *s : slots_) {
    if (s->state != PipelineState::Pending) {
      continue;
    }
    Status w = device_.wait(s->future, "a pipeline", seconds);
    if (!w.ok()) {
      return w;
    }
  }
  return Status();
}

} // namespace forgedcc::gpu
