#pragma once

/** \file
 * S2's helpers for shader modules and pipelines, now in forgedcc's gpu/ (gpu/pipelines.h, C2
 * step 1). The spike's code calls them by their old names.
 */

#include "forgedcc/gpu/device.h"
#include "forgedcc/gpu/layouts.h"
#include "forgedcc/gpu/pipelines.h"
#include "forgedcc/gpu/shader_compiler.h"

namespace s2 {

using forgedcc::gpu::checkBindingsAgainstWgsl;
using forgedcc::gpu::createComputePipeline;
using forgedcc::gpu::createModule;
using forgedcc::gpu::createRenderPipeline;

} // namespace s2
