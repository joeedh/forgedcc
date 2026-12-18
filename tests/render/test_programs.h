#pragma once

/* The renderer's material programs (C4 N2, docs/plans/2026-12-13-c4-shading-networks.md §6), run by
 * forgedcc_render_tests: Slang from the world's shaders, the document's values buffer, sharing and release. */

#include "forgedcc/render/renderer.h"

namespace rtest {

/** The cases, for the usage line. */
constexpr const char *kProgramCases =
    "programs_equal|programs_share|programs_values|programs_release|programs_sessions|programs_own_constant";

/** Runs case @p which; false if it isn't one of these. */
bool runProgramCase(const char *which, forgedcc::render::Renderer &r);

} // namespace rtest
