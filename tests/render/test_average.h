#pragma once

/* Accumulated frames on the GPU (docs/renderer/frame.md), run by
 * forgedcc_render_tests (test_average.cc). */

#include "forgedcc/render/renderer.h"

namespace rtest {

/** The cases, for the usage line. average_hash is average_again's other process. */
constexpr const char *kAverageCases =
    "average_exact|average_one|average_rules|average_data|average_edge|average_wide|average_again|average_hash";

/** Runs case @p which on the adapter of @p hardware; false if it isn't one of these. */
bool runAverageCase(const char *which, forgedcc::render::Renderer &r, bool hardware);

} // namespace rtest
