#pragma once

/** \file
 * S2's picture check (probe step 4): a shadow pass from the sun into `depth32float`, then the
 * analytic scene (pbr_main.slang) shaded at 256x256 into `rgba16float` and read back. Five
 * pixels, two of them in the plane's shadow, must equal C++'s own shading of the same points
 * (in double, with the shadow decided analytically) to 2e-3 after the tone map. The image is
 * written as a PFM.
 */

#include "forgedcc/gpu/device.h"
#include "forgedcc/gpu/shader_compiler.h"

namespace s2 {

coredcc::Status pictureCheck(forgedcc::gpu::Device &device, const forgedcc::gpu::CompiledProgram &pbrMain,
                             const char *pfmPath);

} // namespace s2
