#pragma once

/** \file
 * S2's numeric and picture checks (probe steps 3 and 4).
 */

#include "forgedcc/gpu/device.h"
#include "forgedcc/gpu/shader_compiler.h"

namespace s2 {

/**
 * Step 3: brdf_eval's terms on 1,024 inputs in two strata (uniform, and near the specular peak),
 * against a C++ float implementation in the same operation order: relative error under 1e-5
 * (or absolute under 1e-7). The differences of float against double (and of the old unstable
 * GGX form against double) are printed, not checked.
 */
coredcc::Status numericCheck(forgedcc::gpu::Device &device, const forgedcc::gpu::CompiledProgram &brdfEval);

} // namespace s2
