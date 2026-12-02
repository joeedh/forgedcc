#pragma once

/** \file
 * S2's timing (probe step 5). Every compile's source carries a nonce, so no cache answers it;
 * module creation and pipeline creation are timed apart, since Dawn compiles HLSL (DXC) at
 * pipeline creation; the first run is reported apart from the median of the next ten.
 */

#include "forgedcc/gpu/device.h"
#include "forgedcc/gpu/shader_compiler.h"

namespace s2 {

/** Seconds since some fixed point, for timing. */
double now();

struct SlangTimes {
  double dllLoad = 0;               /* loadLibraries(), once per process */
  double globalSessionFirst = 0, globalSessionMedian = 0;
  double pbrFirst = 0, pbrMedian = 0;     /* pbr_main in a new session */
  double networkFirst = 0, networkMedian = 0; /* a new network, `nodes` and `pbr` loaded */
};

/** Slang's times. @p slang is left with a session whose modules are loaded. */
coredcc::Status timeSlang(forgedcc::gpu::ShaderCompiler &slang, const litestl::util::string &shaderDir,
                          SlangTimes *out);

/**
 * Dawn's times on @p device for new networks (fresh WGSL each run): module creation, then
 * pipeline creation, then the whole edit (Slang, module, pipeline). Printed.
 */
coredcc::Status timeDawn(forgedcc::gpu::Device &device, forgedcc::gpu::ShaderCompiler &slang, const char *adapter,
                         const SlangTimes &slangTimes);

void printSlangTimes(const SlangTimes &t);

} // namespace s2
