#pragma once

/* Subsurface scattering's passes (test_scatter.cc, stage 2 of docs/plans/2026-12-21-subsurface-scattering.md), run by
 * forgedcc_render_tests. */

#include "forgedcc/render/renderer.h"

namespace rtest {

/** The cases, for the usage line. */
constexpr const char *kScatterCases = "scatter_off|scatter_even|scatter_edge|scatter_thin|scatter_touching|"
                                      "scatter_folded|scatter_rim|scatter_data|scatter_again|scatter_small";

/** Runs case @p which; false if it isn't one of these. */
bool runScatterCase(const char *which, forgedcc::render::Renderer &r, bool hardware);

} // namespace rtest
