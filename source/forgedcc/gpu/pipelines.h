#pragma once

/** \file
 * Shader modules and pipelines on a gpu::Device.
 *
 * - Shader modules are made inside error scopes and checked with GetCompilationInfo, so Tint's
 *   errors are a Status, never uncaptured errors.
 * - The synchronous pipeline helpers (from S2) run inside error scopes too.
 * - PipelineSet makes pipelines with CreateRender/ComputePipelineAsync and keeps each one's
 *   state: pending, ready or failed (C2, docs/plans/2026-12-01-c2-offscreen-pbr.md, "Pipelines").
 *   A failure arrives as a status in the callback, not as an error-scope error.
 */

#include "forgedcc/gpu/device.h"
#include "forgedcc/gpu/layouts.h"
#include "forgedcc/gpu/shader_compiler.h"

namespace forgedcc::gpu {

/**
 * The WGSL as a shader module labelled @p label. Errors from GetCompilationInfo or the error
 * scopes fail it; warnings are appended to @p warnings when it isn't null.
 */
coredcc::Result<WGPUShaderModule> createModule(Device &device, const litestl::util::string &wgsl,
                                               litestl::util::string *warnings, const char *label = nullptr);

coredcc::Result<WGPUComputePipeline> createComputePipeline(Device &device, WGPUShaderModule module,
                                                           WGPUPipelineLayout layout, const char *entryPoint);

/**
 * A full-screen render pipeline (no vertex buffers, triangle list). @p colorFormat may be
 * Undefined for a depth-only pass, and @p depthFormat Undefined for no depth.
 */
coredcc::Result<WGPURenderPipeline> createRenderPipeline(Device &device, WGPUShaderModule module,
                                                         WGPUPipelineLayout layout, const char *vertex,
                                                         const char *fragment, WGPUTextureFormat colorFormat,
                                                         WGPUTextureFormat depthFormat);

/**
 * Checks @p program's reflected bindings against the `@group`/`@binding` declarations in its
 * WGSL: the same (group, binding) pairs, of the same kinds.
 */
coredcc::Status checkBindingsAgainstWgsl(const CompiledProgram &program);

/**
 * Compiles @p module's @p entryPoints in @p compiler's current session, checks the program's bindings
 * against @p layout and against its WGSL, and makes the shader module. Errors name the module and carry
 * Slang's diagnostics.
 */
coredcc::Status compileForLayout(Device &device, ShaderCompiler &compiler, const char *module,
                                 const litestl::util::Vector<const char *> &entryPoints, const FixedLayout &layout,
                                 WGPUShaderModule *out);

/**
 * The same for a module given as @p source, named @p module, compiled in @p compiler's session @p kind. Slang's
 * and Tint's errors come back as the Status. When @p wgsl isn't null, the WGSL is copied there.
 */
coredcc::Status compileSourceForLayout(Device &device, ShaderCompiler &compiler, const char *module, const char *source,
                                       const litestl::util::Vector<const char *> &entryPoints,
                                       const FixedLayout &layout, SessionKind kind, WGPUShaderModule *out,
                                       litestl::util::string *wgsl = nullptr);

/** Released: given back with PipelineSet::release; its index is never handed out again. */
enum class PipelineState { Pending, Ready, Failed, Released };

/** Pipelines made asynchronously, each with its state, released together. */
class PipelineSet {
public:
  explicit PipelineSet(Device &device) : device_(device) {}
  /** Waits for pending pipelines first (their callbacks hold this set's slots). */
  ~PipelineSet();
  PipelineSet(const PipelineSet &) = delete;
  PipelineSet &operator=(const PipelineSet &) = delete;

  /** Starts making a render pipeline; its label is the descriptor's. Returns its index. */
  int addRender(const WGPURenderPipelineDescriptor &desc);
  /** The same for a compute pipeline. */
  int addCompute(const WGPUComputePipelineDescriptor &desc);

  /** The pipeline's state, after delivering the callbacks that are due. */
  PipelineState state(int i);
  /** The pipeline when it's ready, else null. */
  WGPURenderPipeline render(int i) const;
  WGPUComputePipeline compute(int i) const;
  /**
   * Releases pipeline @p i, after waiting for it if it is pending. A render bundle that uses it keeps it
   * alive; the index stays released, so a bundle keyed by it is never taken for another pipeline's.
   */
  void release(int i);
  /** Why it failed ("" unless it failed). */
  const litestl::util::string &error(int i) const;

  int count() const
  {
    return int(slots_.size());
  }
  int pendingCount() const;

  /**
   * Waits until no pipeline is pending, at most @p seconds for each. Fails if the time runs out;
   * a pipeline that failed doesn't fail the wait (see state()).
   */
  coredcc::Status waitAll(double seconds = 30.0);

private:
  struct Slot {
    PipelineState state = PipelineState::Pending;
    WGPURenderPipeline render = nullptr;
    WGPUComputePipeline compute = nullptr;
    WGPUFuture future = {};
    litestl::util::string error;
  };

  Device &device_;
  litestl::util::Vector<Slot *> slots_;
};

} // namespace forgedcc::gpu
