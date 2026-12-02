#pragma once

/** \file
 * S2's helpers for shader modules and pipelines on a gpu::Device. Each creation runs inside
 * error scopes, so a binding or layout error that Dawn only finds at pipeline creation is a
 * Status, not an uncaptured error.
 */

#include "forgedcc/gpu/device.h"
#include "forgedcc/gpu/layouts.h"
#include "forgedcc/gpu/shader_compiler.h"

namespace s2 {

/**
 * The WGSL as a shader module. Errors from GetCompilationInfo fail it; warnings are appended to
 * @p warnings.
 */
coredcc::Result<WGPUShaderModule> createModule(forgedcc::gpu::Device &device, const litestl::util::string &wgsl,
                                               litestl::util::string *warnings);

coredcc::Result<WGPUComputePipeline> createComputePipeline(forgedcc::gpu::Device &device, WGPUShaderModule module,
                                                           WGPUPipelineLayout layout, const char *entryPoint);

/**
 * A full-screen render pipeline (no vertex buffers, triangle list). @p colorFormat may be
 * Undefined for a depth-only pass, and @p depthFormat Undefined for no depth.
 */
coredcc::Result<WGPURenderPipeline> createRenderPipeline(forgedcc::gpu::Device &device, WGPUShaderModule module,
                                                         WGPUPipelineLayout layout, const char *vertex,
                                                         const char *fragment, WGPUTextureFormat colorFormat,
                                                         WGPUTextureFormat depthFormat);

/**
 * Checks @p program's reflected bindings against the `@group`/`@binding` declarations in its
 * WGSL: the same set of (group, binding) pairs.
 */
coredcc::Status checkBindingsAgainstWgsl(const forgedcc::gpu::CompiledProgram &program);

} // namespace s2
