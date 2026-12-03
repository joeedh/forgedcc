#pragma once

/* MSAA and the tone maps' GPU tests (C2 step 7, docs/plans/2026-12-01-c2-offscreen-pbr.md), run by
 * forgedcc_render_tests. */

#include "forgedcc/render/renderer.h"

namespace rtest {

/** The cases, for the usage line. */
constexpr const char *kPostCases = "msaa|aces";

/** Runs case @p which; false if it isn't one of these. */
bool runPostCase(const char *which, forgedcc::render::Renderer &r);

} // namespace rtest
