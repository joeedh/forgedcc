#pragma once

/* Image-based lighting's GPU tests (C2 step 6, docs/plans/2026-12-01-c2-offscreen-pbr.md), run by
 * forgedcc_render_tests. */

#include "forgedcc/render/renderer.h"

namespace rtest {

/** The cases, for the usage line. */
constexpr const char *kIblCases = "ibl_constant|ibl_image|ibl_bright";

/** Runs case @p which; false if it isn't one of these. */
bool runIblCase(const char *which, forgedcc::render::Renderer &r);

} // namespace rtest
