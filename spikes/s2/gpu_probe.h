#pragma once

/** \file
 * S2 inside forgedcc.node (probe step 6, docs/plans/2026-12-01-s2-slang-wgsl-dawn.md): a facade
 * that scripts call to check that Dawn and Slang work in the image, under plain Node.
 */

#include "litestl/util/string.h"

namespace litestl::binding {
struct BindingManager;
}

namespace forgedcc {

/**
 * Runs S2's probe steps 1 to 3 on WARP: Slang compiles brdf_eval, pbr_main and the coverage
 * network from @p shaderDir; their bindings agree with the WGSL; Dawn accepts every pipeline;
 * the BRDF numbers match C++. Returns a report, one line per step; its last line is "passed" or
 * "FAILED".
 */
litestl::util::string gpuProbe(const litestl::util::string &shaderDir);

/** Binds `forgedcc::gpuProbe` (spike code, until C2's renderer). */
void addGpuBindings(litestl::binding::BindingManager *mgr);

} // namespace forgedcc
